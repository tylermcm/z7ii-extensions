# SPDX-License-Identifier: MIT
"""Offline attribution benchmark for the deployed two-stage Bird AF model.

Loads either the deployed C weight headers
(extensions/plugins/bird_af/bird_twostage_stage{1,2}_weights.h) directly or
PyTorch checkpoints (.pt), runs firmware-aligned integer inference (including
bilinear 48x48 ROI cropping matching bird_twostage_infer.h), and attributes
misses / false positives across:
  1) Stage 1 prefilter misses
  2) Stage 1 -> Stage 2 ROI coverage / offset
  3) Stage 2 joint gate rejections
  4) Stage 2 eye gate / vis gate / head-dist rejections
  5) Stage 2 oracle-ROI multi-scale sweep (1.2x .. 3.2x head_side)
  6) Intra-bird wing/body hard-negative probe (inspired by a7r3a-bird-eye C1)
  7) Cross-domain negative FPR breakdown
"""

from __future__ import annotations

import argparse
import json
import math
from pathlib import Path
import re
import sys

import numpy as np
import torch
import torch.nn.functional as F

SCRIPT_DIR = Path(__file__).resolve().parent
REPO_ROOT = SCRIPT_DIR.parents[1]
if str(SCRIPT_DIR) not in sys.path:
    sys.path.insert(0, str(SCRIPT_DIR))

from model import BirdStage1, BirdStage2, FixedBirdStage1Runner, FixedBirdStage2Runner  # noqa: E402
from q9_ops import S8_H, S8_W, add_sat_i64, extract_s8_features_int, up2_i64  # noqa: E402

FRAME_W, FRAME_H = 384, 256

# Exact firmware bird_ts_gates from extensions/plugins/bird_af/bird_twostage_infer.h
GATES = {
    "s1_prefilter_q9": -1000,
    "s1_head_roi_q9": -690,
    "s1_small_gate_q9": 150,
    "joint_w1_q8": 128,
    "joint_w2_q8": 128,
    "joint_gate_q9": -447,
    "s2_head_gate_q9": -1245,
    "s2_eye_gate_q9": -418,
    "s2_eye_vis_q9": -256,
    "s2_eye_head_dist_q8": 243,
}

SIGMOID_LUT = np.array(
    [
        5, 5, 6, 7, 8, 8, 10, 11, 12, 14, 15, 17, 19, 22, 24, 27,
        31, 34, 38, 42, 47, 52, 57, 63, 69, 75, 82, 89, 97, 104, 112, 120,
        128, 136, 144, 152, 159, 167, 174, 181, 187, 193, 199, 204, 209, 214, 218, 222,
        225, 229, 232, 234, 237, 239, 241, 242, 244, 245, 246, 248, 248, 249, 250, 251,
        251,
    ],
    dtype=np.int32,
)
EXP_Q4_LUT = np.array(
    [
        2, 2, 3, 3, 4, 4, 5, 5, 6, 7, 8, 9, 10, 11, 12, 14,
        16, 18, 21, 23, 26, 30, 34, 38, 43, 49, 56, 63, 72, 81, 92, 104,
        118, 134, 152, 172, 195, 221, 250, 284, 321, 364, 413, 468, 530, 600, 680, 771,
        874,
    ],
    dtype=np.int32,
)
EXTENT_LUT = np.array(
    [1, 1, 2, 2, 3, 4, 5, 6, 8, 10, 13, 17, 22, 28, 36, 46, 59, 76, 97, 125, 161, 206, 265, 340, 437],
    dtype=np.int32,
)


def _clamp(v: int, lo: int, hi: int) -> int:
    return lo if v < lo else (hi if v > hi else v)


def _sigmoid_q8(x_q9: int) -> int:
    xc = _clamp(int(x_q9), -2048, 2048) + 2048
    idx = xc >> 6
    rem = xc & 63
    v0 = int(SIGMOID_LUT[idx])
    if rem == 0:
        return v0
    v1 = int(SIGMOID_LUT[idx + 1])
    return (v0 * (64 - rem) + v1 * rem + 32) >> 6


def _exp_q4(log_s_q9: int) -> int:
    xc = _clamp(int(log_s_q9), -1024, 2048) + 1024
    idx = xc >> 6
    rem = xc & 63
    v0 = int(EXP_Q4_LUT[idx])
    if rem == 0:
        return v0
    v1 = int(EXP_Q4_LUT[idx + 1])
    return (v0 * (64 - rem) + v1 * rem + 32) >> 6


def _extent(log_s_q9: int) -> int:
    at = _clamp(int(log_s_q9) + 1024, 0, 3072)
    idx = at >> 7
    rem = at & 127
    v0 = int(EXTENT_LUT[idx])
    if rem == 0:
        return v0
    v1 = int(EXTENT_LUT[idx + 1])
    return (v0 * (128 - rem) + v1 * rem + 64) >> 7


def _roi_to_img_q4(origin: int, side: int, cell: int, off_q9: int, max_px: int) -> int:
    pos_q8 = (cell << 8) + _sigmoid_q8(off_q9)
    delta_q4 = ((((pos_q8 * side + 8) >> 4) * 2731) + (1 << 15)) >> 16
    return _clamp((origin << 4) + delta_q4, 0, (max_px - 1) << 4)


def crop_roi_48_bilinear_fw(frame: np.ndarray, cx: int, cy: int, side: int) -> tuple[np.ndarray, int, int, int]:
    """Exact port of bird_ts_crop_roi_48() from bird_twostage_infer.h."""
    s = _clamp(int(side), 16, 256)
    left = _clamp(int(cx) - (s >> 1), 0, FRAME_W - s)
    top = _clamp(int(cy) - (s >> 1), 0, FRAME_H - s)
    max_q8 = (s - 1) << 8
    idx_i = np.arange(48, dtype=np.int32)
    pos = np.clip((((2 * idx_i + 1) * s * 683) >> 8) - 128, 0, max_q8)
    ip = pos >> 8
    fp = pos & 255
    p0 = ip
    p1 = np.minimum(ip + 1, s - 1)
    y0 = top + p0[:, None]
    y1 = top + p1[:, None]
    x0 = left + p0[None, :]
    x1 = left + p1[None, :]
    fx = fp[None, :]
    fy = fp[:, None]
    p00 = frame[y0, x0].astype(np.int32)
    p01 = frame[y0, x1].astype(np.int32)
    p10 = frame[y1, x0].astype(np.int32)
    p11 = frame[y1, x1].astype(np.int32)
    tv = (p00 << 8) + (p01 - p00) * fx
    bv = (p10 << 8) + (p11 - p10) * fx
    roi = ((((tv << 8) + (bv - tv) * fy) + (1 << 15)) >> 16).astype(np.uint8)
    return roi, left, top, s


def _parse_c_header_layers(path: Path, prefix: str, device: torch.device) -> dict[str, tuple]:
    text = path.read_text(encoding="ascii")
    arr_re = re.compile(
        rf"const\s+(int16_t|int32_t)\s+({prefix}_[wb]_\d+)\[\d+\]\s*=\s*\{{([^}}]+)\}};",
        re.MULTILINE,
    )
    arrays: dict[str, np.ndarray] = {}
    for ctype, name, body in arr_re.findall(text):
        dt = np.int16 if ctype == "int16_t" else np.int32
        cleaned = ",".join(t for t in body.replace("\n", " ").split(",") if t.strip())
        vals = np.fromstring(cleaned, sep=",", dtype=dt)
        arrays[name] = vals

    table_re = re.compile(
        rf"\{{\s*({prefix}_w_\d+)\s*,\s*({prefix}_b_\d+)\s*,\s*(\d+)u\s*,\s*(\d+)u\s*,\s*(\d+)u\s*,\s*(\d+)u\s*,\s*(\d+)u\s*,\s*(\d+)u\s*\}}\s*,\s*/\*\s*\d+:\s*([^\*\s]+)\s*\*/"
    )
    layers: dict[str, tuple] = {}
    for w_name, b_name, in_c, out_c, k, stride, dw, shift, lname in table_re.findall(text):
        in_c, out_c, k, stride, dw, shift = map(int, (in_c, out_c, k, stride, dw, shift))
        w_raw = arrays[w_name]
        b_raw = arrays[b_name].astype(np.int64)
        if dw:
            w = w_raw.reshape(3, 3, in_c).transpose(2, 0, 1).reshape(in_c, 1, 3, 3).astype(np.int64)
        else:
            w = w_raw.reshape(out_c // 4, in_c // 2, 4, 2).transpose(0, 2, 1, 3).reshape(out_c, in_c, 1, 1).astype(np.int64)
        is_linear = lname == "head"
        layers[lname] = (
            torch.from_numpy(np.ascontiguousarray(w)).to(device),
            torch.from_numpy(np.ascontiguousarray(b_raw)).to(device),
            stride,
            dw,
            shift,
            not is_linear,
        )
    if not layers:
        raise RuntimeError(f"Failed to parse any layers from {path} with prefix={prefix}")
    return layers


def _apply_layer(x: torch.Tensor, spec: tuple) -> torch.Tensor:
    w, b, stride, dw, shift, relu = spec
    if dw:
        acc = F.conv2d(x.double(), w.double(), b.double(), stride=stride, padding=1, groups=x.shape[1]).to(torch.int64)
    else:
        acc = F.conv2d(x.double(), w.double(), b.double(), stride=stride, padding=0).to(torch.int64)
    rnd = 1 << (shift - 1)
    y = (acc + rnd) >> shift
    return y.clamp(0, 8191) if relu else y.clamp(-8192, 8191)


class HeaderStage1Runner:
    def __init__(self, header_path: Path, device: torch.device):
        self.device = device
        self.layers = _parse_c_header_layers(header_path, "bird_ts_s1", device)

    @torch.no_grad()
    def infer_frames(self, frames_u8: np.ndarray, batch_size: int = 128) -> np.ndarray:
        n = len(frames_u8)
        out = np.empty((n, 12, S8_H, S8_W), dtype=np.int32)
        L = self.layers
        for i in range(0, n, batch_size):
            batch = np.asarray(frames_u8[i : i + batch_size], dtype=np.uint8)
            x = torch.from_numpy(extract_s8_features_int(batch).astype(np.int64)).to(self.device)
            s = _apply_layer(x, L["stem"])
            p3 = _apply_layer(_apply_layer(s, L["p3.0"]), L["p3.1"])
            p4 = _apply_layer(_apply_layer(p3, L["p4.0"]), L["p4.1"])
            p5_d = _apply_layer(_apply_layer(p4, L["p5_down.0"]), L["p5_down.1"])
            p5 = add_sat_i64(
                p5_d,
                _apply_layer(_apply_layer(_apply_layer(p5_d, L["p5_ctx.depth"]), L["p5_ctx.expand"]), L["p5_ctx.project"]),
            )
            p6 = _apply_layer(_apply_layer(_apply_layer(_apply_layer(p5, L["p6_dw"]), L["p6_exp"]), L["p6_mid"]), L["p6_prj"])
            p5_f = add_sat_i64(p5, up2_i64(p6))
            p4_f = _apply_layer(add_sat_i64(p4, up2_i64(_apply_layer(p5_f, L["fpn_p5_to_p4"]))), L["fpn_p4_smooth"])
            p3_f = _apply_layer(add_sat_i64(p3, up2_i64(_apply_layer(p4_f, L["fpn_p4_to_p3"]))), L["fpn_p3_smooth"])
            out[i : i + len(batch)] = _apply_layer(p3_f, L["head"]).to(torch.int32).cpu().numpy()
        return out


class HeaderStage2Runner:
    def __init__(self, header_path: Path, device: torch.device):
        self.device = device
        self.layers = _parse_c_header_layers(header_path, "bird_ts_s2", device)

    @torch.no_grad()
    def infer_rois(self, rois_u8: np.ndarray, batch_size: int = 256) -> np.ndarray:
        n = len(rois_u8)
        out = np.empty((n, 8, 24, 24), dtype=np.int32)
        L = self.layers
        for i in range(0, n, batch_size):
            r = np.asarray(rois_u8[i : i + batch_size], dtype=np.int32)
            q = 4 * (r - 128)
            u = np.stack([q[:, 0::2, 0::2], q[:, 0::2, 1::2], q[:, 1::2, 0::2], q[:, 1::2, 1::2]], axis=1)
            x = torch.from_numpy(u.astype(np.int64)).to(self.device)
            p1 = _apply_layer(_apply_layer(_apply_layer(x, L["stem"]), L["p1.0"]), L["p1.1"])
            p2 = _apply_layer(_apply_layer(p1, L["p2.0"]), L["p2.1"])
            p3_d = _apply_layer(_apply_layer(p2, L["p3_down.0"]), L["p3_down.1"])
            p3 = add_sat_i64(
                p3_d,
                _apply_layer(_apply_layer(_apply_layer(p3_d, L["p3_ctx.depth"]), L["p3_ctx.expand"]), L["p3_ctx.project"]),
            )
            p2_f = _apply_layer(add_sat_i64(p2, up2_i64(_apply_layer(p3, L["fpn_p3_to_p2"]))), L["fpn_p2_smooth"])
            p1_f = _apply_layer(add_sat_i64(p1, up2_i64(_apply_layer(p2_f, L["fpn_p2_to_p1"]))), L["fpn_p1_smooth"])
            out[i : i + len(r)] = _apply_layer(p1_f, L["head"]).to(torch.int32).cpu().numpy()
        return out


def decode_stage1_fw(m12_chw: np.ndarray) -> dict:
    bs = m12_chw[0]
    hs = m12_chw[5]
    ss = m12_chw[9]
    bi = int(np.argmax(bs))
    by, bx = divmod(bi, 48)
    bx_q4 = _clamp((bx << 7) + ((_sigmoid_q8(int(m12_chw[1, by, bx])) + 1) >> 1), 0, 383 << 4)
    by_q4 = _clamp((by << 7) + ((_sigmoid_q8(int(m12_chw[2, by, bx])) + 1) >> 1), 0, 255 << 4)
    bw_i = _extent(int(m12_chw[3, by, bx]))
    bh_i = _extent(int(m12_chw[4, by, bx]))
    b_score = int(bs[by, bx])

    hi = int(np.argmax(hs))
    hy, hx = divmod(hi, 48)
    hx_q4 = _clamp((hx << 7) + ((_sigmoid_q8(int(m12_chw[6, hy, hx])) + 1) >> 1), 0, 383 << 4)
    hy_q4 = _clamp((hy << 7) + ((_sigmoid_q8(int(m12_chw[7, hy, hx])) + 1) >> 1), 0, 255 << 4)
    hs_i = _clamp(_extent(int(m12_chw[8, hy, hx])), 6, 96)
    h_score = int(hs[hy, hx])

    si = int(np.argmax(ss))
    sy, sx = divmod(si, 48)
    sx_q4 = _clamp((sx << 7) + ((_sigmoid_q8(int(m12_chw[10, sy, sx])) + 1) >> 1), 0, 383 << 4)
    sy_q4 = _clamp((sy << 7) + ((_sigmoid_q8(int(m12_chw[11, sy, sx])) + 1) >> 1), 0, 255 << 4)
    s_score = int(ss[sy, sx])

    rx = ((bw_i * 5) >> 3) + 6
    ry = ((bh_i * 5) >> 3) + 6
    bx_i, by_i = (bx_q4 + 8) >> 4, (by_q4 + 8) >> 4
    bh_best, bhx_q4, bhy_q4, bhs_i = -32768, 0, 0, 0
    for y in range(32):
        cy_c = (y << 3) + 4
        if cy_c < by_i - ry or cy_c > by_i + ry:
            continue
        for x in range(48):
            cx_c = (x << 3) + 4
            if cx_c < bx_i - rx or cx_c > bx_i + rx:
                continue
            sc = int(hs[y, x])
            if sc > bh_best:
                bh_best = sc
                bhx_q4 = _clamp((x << 7) + ((_sigmoid_q8(int(m12_chw[6, y, x])) + 1) >> 1), 0, 383 << 4)
                bhy_q4 = _clamp((y << 7) + ((_sigmoid_q8(int(m12_chw[7, y, x])) + 1) >> 1), 0, 255 << 4)
                bhs_i = _clamp(_extent(int(m12_chw[8, y, x])), 6, 96)

    return {
        "body_score": b_score, "body_x_q4": bx_q4, "body_y_q4": by_q4, "body_w_i": bw_i, "body_h_i": bh_i,
        "head_score": h_score, "head_x_q4": hx_q4, "head_y_q4": hy_q4, "head_side_i": hs_i,
        "bhead_score": bh_best, "bhead_x_q4": bhx_q4, "bhead_y_q4": bhy_q4, "bhead_side_i": bhs_i,
        "small_score": s_score, "small_x_q4": sx_q4, "small_y_q4": sy_q4,
    }


def propose_roi_fw(s1: dict) -> tuple[int, int, int]:
    gate = GATES["s1_head_roi_q9"]
    bs, hs, bhs = s1["body_score"], s1["head_score"], s1["bhead_score"]
    bw, bh = s1["body_w_i"], s1["body_h_i"]
    if bhs >= gate and bhs >= hs - 256:
        return (s1["bhead_x_q4"] + 8) >> 4, (s1["bhead_y_q4"] + 8) >> 4, _clamp(((s1["bhead_side_i"] * 820 + 256) >> 9) + 12, 24, 72)
    if hs > -32000 and (bs <= -32000 or (hs >= gate and hs >= bs - 256)):
        return (s1["head_x_q4"] + 8) >> 4, (s1["head_y_q4"] + 8) >> 4, _clamp(((s1["head_side_i"] * 820 + 256) >> 9) + 12, 24, 72)
    bmax = max(bw, bh)
    bx, by = (s1["body_x_q4"] + 8) >> 4, (s1["body_y_q4"] + 8) >> 4
    if bhs > -2560 and bmax > 80:
        bhx, bhy = (s1["bhead_x_q4"] + 8) >> 4, (s1["bhead_y_q4"] + 8) >> 4
        cx = (bhx * 166 + bx * 90 + 128) >> 8
        cy = (bhy * 166 + by * 90 + 128) >> 8
        side = _clamp((bmax * 148 + 128) >> 8, 36, 88)
    else:
        cx = bx
        cy = by - ((bh * 31 + 128) >> 8)
        side = _clamp((bmax * 166 + 128) >> 8, 32, 88)
    return _clamp(cx, 0, FRAME_W - 1), _clamp(cy, 0, FRAME_H - 1), side


def decode_stage2_fw(m8_chw: np.ndarray, left: int, top: int, side: int) -> dict:
    hi = int(np.argmax(m8_chw[0]))
    hy, hx = divmod(hi, 24)
    hx_q4 = _roi_to_img_q4(left, side, hx, int(m8_chw[1, hy, hx]), FRAME_W)
    hy_q4 = _roi_to_img_q4(top, side, hy, int(m8_chw[2, hy, hx]), FRAME_H)
    hs_q4 = _clamp((_exp_q4(int(m8_chw[3, hy, hx])) * side * 2731 + (1 << 15)) >> 16, 6 << 4, 96 << 4)
    h_score = int(m8_chw[0, hy, hx])

    ei = int(np.argmax(m8_chw[4]))
    ey, ex = divmod(ei, 24)
    ex_q4 = _roi_to_img_q4(left, side, ex, int(m8_chw[5, ey, ex]), FRAME_W)
    ey_q4 = _roi_to_img_q4(top, side, ey, int(m8_chw[6, ey, ex]), FRAME_H)
    e_vis = int(m8_chw[7, ey, ex])
    e_score = int(m8_chw[4, ey, ex])
    return {
        "head_score": h_score, "head_x_q4": hx_q4, "head_y_q4": hy_q4, "head_side_q4": hs_q4,
        "eye_score": e_score, "eye_x_q4": ex_q4, "eye_y_q4": ey_q4, "eye_vis": e_vis,
    }


def fuse_fw(s1: dict, s2: dict | None) -> dict:
    g = GATES
    s1_best = max(s1["body_score"], s1["head_score"])
    if s2 is None:
        if s1["small_score"] >= g["s1_small_gate_q9"]:
            return {"target": "SMALL", "main_acc": False, "joint_sc": -32768, "eye_ok": False, "eye_fail": "prefilter"}
        return {"target": "MISS", "main_acc": False, "joint_sc": -32768, "eye_ok": False, "eye_fail": "prefilter"}

    use_bh = (s1["bhead_score"] >= s1["head_score"] - 256) and (s1["bhead_score"] > -32000)
    c_hscore = s1["bhead_score"] if use_bh else s1["head_score"]
    s2_best = max(s2["head_score"], s2["eye_score"])
    joint_sc = (g["joint_w1_q8"] * s1_best + g["joint_w2_q8"] * s2_best + 128) >> 8
    main_acc = (s1_best >= g["s1_prefilter_q9"]) and (joint_sc >= g["joint_gate_q9"])

    s2_head_ok = s2["head_score"] >= g["s2_head_gate_q9"]
    dx_q4 = s2["eye_x_q4"] - s2["head_x_q4"]
    dy_q4 = s2["eye_y_q4"] - s2["head_y_q4"]
    lim_q4 = max(12 << 4, (s2["head_side_q4"] * g["s2_eye_head_dist_q8"] + 128) >> 8)
    e_near = (not s2_head_ok) or ((dx_q4 * dx_q4 + dy_q4 * dy_q4) <= (lim_q4 * lim_q4))
    eye_score_ok = s2["eye_score"] >= g["s2_eye_gate_q9"]
    eye_vis_ok = s2["eye_vis"] >= g["s2_eye_vis_q9"]
    s2_eye_ok = eye_score_ok and eye_vis_ok and e_near

    if not eye_score_ok:
        eye_fail = "eye_score"
    elif not eye_vis_ok:
        eye_fail = "eye_vis"
    elif not e_near:
        eye_fail = "eye_head_dist"
    else:
        eye_fail = "none"

    if main_acc and s2_eye_ok:
        target = "EYE"
    elif main_acc and s2_head_ok:
        target = "S2_HEAD"
    elif main_acc and c_hscore >= g["s1_head_roi_q9"]:
        target = "S1_HEAD"
    elif main_acc:
        target = "BODY"
    elif s1["small_score"] >= g["s1_small_gate_q9"]:
        target = "SMALL"
    else:
        target = "MISS"

    return {
        "target": target, "main_acc": main_acc, "joint_sc": joint_sc,
        "s2_head_ok": s2_head_ok, "eye_ok": s2_eye_ok, "eye_fail": eye_fail,
        "eye_px": ((s2["eye_x_q4"] + 8) >> 4, (s2["eye_y_q4"] + 8) >> 4),
    }


def _load_runners(args, device: torch.device):
    if args.s1_pt:
        ck1 = torch.load(args.s1_pt, map_location="cpu", weights_only=False)
        sd1 = ck1["model"] if isinstance(ck1, dict) and "model" in ck1 else ck1
        m1 = BirdStage1(deploy=not any("rbr_3x3" in k for k in sd1)).eval()
        m1.load_state_dict(sd1, strict=True)
        r1 = FixedBirdStage1Runner(m1, device)
        s1_src = "pt"
    else:
        r1 = HeaderStage1Runner(args.s1_header, device)
        s1_src = "c_header"
    if args.s2_pt:
        ck2 = torch.load(args.s2_pt, map_location="cpu", weights_only=False)
        sd2 = ck2["model"] if isinstance(ck2, dict) and "model" in ck2 else ck2
        m2 = BirdStage2().eval()
        m2.load_state_dict(sd2, strict=True)
        r2 = FixedBirdStage2Runner(m2, device)
        s2_src = "pt"
    else:
        r2 = HeaderStage2Runner(args.s2_header, device)
        s2_src = "c_header"
    return r1, r2, f"s1:{s1_src}+s2:{s2_src}"


def main() -> None:
    ap = argparse.ArgumentParser(description="Offline attribution benchmark for two-stage Bird AF.")
    ap.add_argument("--data-dir", type=Path, required=True, help="Prepared dataset directory from prepare.py")
    ap.add_argument("--s1-header", type=Path, default=REPO_ROOT / "extensions/plugins/bird_af/bird_twostage_stage1_weights.h")
    ap.add_argument("--s2-header", type=Path, default=REPO_ROOT / "extensions/plugins/bird_af/bird_twostage_stage2_weights.h")
    ap.add_argument("--s1-pt", type=Path, default=None, help="Optional Stage 1 .pt checkpoint override")
    ap.add_argument("--s2-pt", type=Path, default=None, help="Optional Stage 2 .pt checkpoint override")
    ap.add_argument("--max-pos", type=int, default=0, help="Limit positive frames (0 = all)")
    ap.add_argument("--max-neg", type=int, default=0, help="Limit negative frames (0 = all)")
    ap.add_argument("--out-json", type=Path, default=None, help="Optional path to save full JSON summary")
    args = ap.parse_args()

    device = torch.device("cuda" if torch.cuda.is_available() else "cpu")
    r1, r2, src = _load_runners(args, device)

    pos_fr = np.load(args.data_dir / "cub_cal-frames.npy", mmap_mode="r")
    pos_lb = np.load(args.data_dir / "cub_cal-labels.npy")
    neg_fr = np.load(args.data_dir / "cross_cal_neg-frames.npy", mmap_mode="r")
    n_pos = min(len(pos_fr), args.max_pos) if args.max_pos > 0 else len(pos_fr)
    n_neg = min(len(neg_fr), args.max_neg) if args.max_neg > 0 else len(neg_fr)
    pos_arr = np.asarray(pos_fr[:n_pos], dtype=np.uint8)
    pos_lb = np.asarray(pos_lb[:n_pos], dtype=np.float32)
    neg_arr = np.asarray(neg_fr[:n_neg], dtype=np.uint8)

    # --- Positive full two-stage attribution ---
    s1_pos_out = r1.infer_frames(pos_arr, batch_size=128)
    s1_pos_dec = [decode_stage1_fw(s1_pos_out[i]) for i in range(n_pos)]

    roi_meta = []
    roi_imgs = []
    roi_idx = []
    for i, d in enumerate(s1_pos_dec):
        if max(d["body_score"], d["head_score"]) >= GATES["s1_prefilter_q9"]:
            cx, cy, side = propose_roi_fw(d)
            roi, left, top, s = crop_roi_48_bilinear_fw(pos_arr[i], cx, cy, side)
            roi_imgs.append(roi)
            roi_meta.append((left, top, s))
            roi_idx.append(i)

    s2_map = {}
    if roi_imgs:
        s2_out = r2.infer_rois(np.stack(roi_imgs, axis=0), batch_size=256)
        for k, i in enumerate(roi_idx):
            left, top, s = roi_meta[k]
            s2_map[i] = (decode_stage2_fw(s2_out[k], left, top, s), left, top, s)

    targets = {"EYE": 0, "S2_HEAD": 0, "S1_HEAD": 0, "BODY": 0, "SMALL": 0, "MISS": 0}
    eye_fail_reasons = {"prefilter": 0, "eye_score": 0, "eye_vis": 0, "eye_head_dist": 0, "none": 0}
    n_vis_eye = 0
    n_roi_covers_eye = 0
    n_joint_reject_when_eye_in_roi = 0
    eye_errs_emitted = []
    eye_errs_all_s2 = []

    for i in range(n_pos):
        x0, y0, x1, y1, hx, hy, hs, ex, ey, ev = pos_lb[i]
        has_eye = ev > 0.5
        s2_entry = s2_map.get(i)
        s2_dec = s2_entry[0] if s2_entry else None
        res = fuse_fw(s1_pos_dec[i], s2_dec)
        targets[res["target"]] += 1
        eye_fail_reasons[res["eye_fail"]] += 1
        if has_eye:
            n_vis_eye += 1
            if s2_entry:
                _, left, top, s = s2_entry
                in_roi = (left <= ex < left + s) and (top <= ey < top + s)
                if in_roi:
                    n_roi_covers_eye += 1
                    if not res["main_acc"]:
                        n_joint_reject_when_eye_in_roi += 1
                px, py = res["eye_px"]
                err = math.hypot(px - ex, py - ey)
                eye_errs_all_s2.append(err)
                if res["target"] == "EYE":
                    eye_errs_emitted.append(err)

    # --- Oracle ROI scale sweep (Sony c1_live_frame_scan style) ---
    oracle_scales = [1.2, 1.6, 2.0, 2.4, 2.8, 3.2]
    oracle_report = {}
    for sc in oracle_scales:
        o_rois, o_meta, o_eyes = [], [], []
        for i in range(n_pos):
            _, _, _, _, hx, hy, hs, ex, ey, ev = pos_lb[i]
            if ev > 0.5 and hs > 0:
                roi, left, top, s = crop_roi_48_bilinear_fw(pos_arr[i], round(hx), round(hy), round(hs * sc))
                o_rois.append(roi)
                o_meta.append((left, top, s))
                o_eyes.append((ex, ey))
        if not o_rois:
            continue
        o_out = r2.infer_rois(np.stack(o_rois, axis=0), batch_size=256)
        errs, e_pass, v_pass = [], 0, 0
        for k in range(len(o_rois)):
            left, top, s = o_meta[k]
            d2 = decode_stage2_fw(o_out[k], left, top, s)
            ex, ey = o_eyes[k]
            px, py = (d2["eye_x_q4"] + 8) >> 4, (d2["eye_y_q4"] + 8) >> 4
            errs.append(math.hypot(px - ex, py - ey))
            if d2["eye_score"] >= GATES["s2_eye_gate_q9"]:
                e_pass += 1
            if d2["eye_vis"] >= GATES["s2_eye_vis_q9"]:
                v_pass += 1
        ea = np.asarray(errs, dtype=np.float32)
        oracle_report[f"{sc:.1f}x"] = {
            "n": len(errs),
            "eye_gate_pass_pct": round(100.0 * e_pass / len(errs), 2),
            "vis_gate_pass_pct": round(100.0 * v_pass / len(errs), 2),
            "err_le_3px_pct": round(100.0 * float((ea <= 3.0).mean()), 2),
            "err_le_5px_pct": round(100.0 * float((ea <= 5.0).mean()), 2),
            "median_err_px": round(float(np.median(ea)), 2),
        }

    # --- Intra-bird wing/body hard-negative probe ---
    wing_rois = []
    for i in range(n_pos):
        x0, y0, x1, y1, hx, hy, hs, ex, ey, ev = pos_lb[i]
        if hs <= 0:
            continue
        bw, bh = x1 - x0, y1 - y0
        cx, cy = 0.5 * (x0 + x1), 0.5 * (y0 + y1) + 0.15 * bh
        dist = math.hypot(cx - hx, cy - hy)
        if dist >= max(16.0, 1.4 * hs):
            side = int(np.clip(0.45 * max(bw, bh), 24, 96))
            roi, _, _, _ = crop_roi_48_bilinear_fw(pos_arr[i], round(cx), round(cy), side)
            wing_rois.append(roi)
    wing_report = {"n": len(wing_rois)}
    if wing_rois:
        w_out = r2.infer_rois(np.stack(wing_rois, axis=0), batch_size=256)
        wh_max = w_out[:, 0].max(axis=(1, 2))
        we_max = w_out[:, 4].max(axis=(1, 2))
        wing_report.update({
            "head_ge_gate_pct": round(100.0 * float((wh_max >= GATES["s2_head_gate_q9"]).mean()), 2),
            "eye_ge_gate_pct": round(100.0 * float((we_max >= GATES["s2_eye_gate_q9"]).mean()), 2),
            "eye_score_p95": int(np.quantile(we_max, 0.95)),
            "eye_score_max": int(we_max.max()),
        })

    # --- Cross-domain negative split ---
    s1_neg_out = r1.infer_frames(neg_arr, batch_size=128)
    neg_targets = {"EYE": 0, "S2_HEAD": 0, "S1_HEAD": 0, "BODY": 0, "SMALL": 0, "MISS": 0}
    n_neg_prefilter = 0
    neg_joint = []
    n_roi_neg, n_meta_neg, n_idx_neg, s1_neg_dec = [], [], [], []
    for i in range(n_neg):
        d = decode_stage1_fw(s1_neg_out[i])
        s1_neg_dec.append(d)
        if max(d["body_score"], d["head_score"]) >= GATES["s1_prefilter_q9"]:
            n_neg_prefilter += 1
            cx, cy, side = propose_roi_fw(d)
            roi, left, top, s = crop_roi_48_bilinear_fw(neg_arr[i], cx, cy, side)
            n_roi_neg.append(roi)
            n_meta_neg.append((left, top, s))
            n_idx_neg.append(i)
    s2_neg_map = {}
    if n_roi_neg:
        s2_neg_out = r2.infer_rois(np.stack(n_roi_neg, axis=0), batch_size=256)
        for k, i in enumerate(n_idx_neg):
            left, top, s = n_meta_neg[k]
            s2_neg_map[i] = decode_stage2_fw(s2_neg_out[k], left, top, s)
    for i in range(n_neg):
        res = fuse_fw(s1_neg_dec[i], s2_neg_map.get(i))
        neg_targets[res["target"]] += 1
        if res["joint_sc"] > -32000:
            neg_joint.append(res["joint_sc"])

    e_em = np.asarray(eye_errs_emitted, dtype=np.float32) if eye_errs_emitted else np.array([], dtype=np.float32)
    e_all = np.asarray(eye_errs_all_s2, dtype=np.float32) if eye_errs_all_s2 else np.array([], dtype=np.float32)

    # Iso-5%-FPR recalibration on cross_cal_neg joint_score p95
    iso_thr = int(np.quantile(neg_joint, 0.95)) if neg_joint else GATES["joint_gate_q9"]
    iso_eye = 0
    iso_s2_head = 0
    iso_miss = 0
    iso_errs = []
    iso_hit3 = 0
    iso_hit5 = 0
    for i in range(n_pos):
        s2_entry = s2_map.get(i)
        res = fuse_fw(s1_pos_dec[i], s2_entry[0] if s2_entry else None)
        if res["joint_sc"] >= iso_thr and res["eye_ok"]:
            iso_eye += 1
            _, _, _, _, _, _, _, ex, ey, ev = pos_lb[i]
            if ev > 0.5:
                px, py = res["eye_px"]
                err = math.hypot(px - ex, py - ey)
                iso_errs.append(err)
                if err <= 3.0:
                    iso_hit3 += 1
                if err <= 5.0:
                    iso_hit5 += 1
        elif res["joint_sc"] >= iso_thr and res.get("s2_head_ok", False):
            iso_s2_head += 1
        else:
            iso_miss += 1
    e_iso = np.asarray(iso_errs, dtype=np.float32) if iso_errs else np.array([], dtype=np.float32)

    summary = {
        "source": src,
        "gates": GATES,
        "positive": {
            "n_frames": n_pos,
            "n_visible_eye": n_vis_eye,
            "targets": targets,
            "roi_covers_eye_pct": round(100.0 * n_roi_covers_eye / max(1, n_vis_eye), 2),
            "joint_reject_when_eye_in_roi": n_joint_reject_when_eye_in_roi,
            "eye_fail_reasons": eye_fail_reasons,
            "emitted_eye_err_le_3px_pct": round(100.0 * float((e_em <= 3.0).mean()), 2) if len(e_em) else 0.0,
            "emitted_eye_err_le_5px_pct": round(100.0 * float((e_em <= 5.0).mean()), 2) if len(e_em) else 0.0,
            "emitted_eye_median_px": round(float(np.median(e_em)), 2) if len(e_em) else -1.0,
            "all_s2_eye_err_le_3px_pct": round(100.0 * float((e_all <= 3.0).mean()), 2) if len(e_all) else 0.0,
        },
        "iso5_calibrated": {
            "joint_gate_q9_p95": iso_thr,
            "eye_cnt": iso_eye,
            "s2_head_cnt": iso_s2_head,
            "miss_cnt": iso_miss,
            "emitted_eye_err_le_3px_pct": round(100.0 * float((e_iso <= 3.0).mean()), 2) if len(e_iso) else 0.0,
            "emitted_eye_err_le_5px_pct": round(100.0 * float((e_iso <= 5.0).mean()), 2) if len(e_iso) else 0.0,
            "emitted_eye_median_px": round(float(np.median(e_iso)), 2) if len(e_iso) else -1.0,
            "e2e_hit3_pct": round(100.0 * iso_hit3 / max(1, n_vis_eye), 2),
            "e2e_hit5_pct": round(100.0 * iso_hit5 / max(1, n_vis_eye), 2),
        },
        "oracle_roi_scale_sweep": oracle_report,
        "intra_bird_wing_probe": wing_report,
        "cross_domain_negatives": {
            "n_frames": n_neg,
            "prefilter_pass_pct": round(100.0 * n_neg_prefilter / max(1, n_neg), 2),
            "targets": neg_targets,
            "joint_fp_pct": round(100.0 * (n_neg - neg_targets["MISS"] - neg_targets["SMALL"]) / max(1, n_neg), 2),
            "eye_fp_pct": round(100.0 * neg_targets["EYE"] / max(1, n_neg), 2),
            "joint_score_p95": int(np.quantile(neg_joint, 0.95)) if neg_joint else -32768,
            "joint_score_max": int(max(neg_joint)) if neg_joint else -32768,
        },
    }

    print(json.dumps(summary, indent=2, ensure_ascii=False))
    if args.out_json:
        args.out_json.parent.mkdir(parents=True, exist_ok=True)
        args.out_json.write_text(json.dumps(summary, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
