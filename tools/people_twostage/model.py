# SPDX-License-Identifier: MIT
"""Two-stage pure-integer Q9 People AF models.

Stage 1: 23-layer full-frame S4 (96x64x4) dual-scale wide-P4 detector with P4 residual context.
Stage 2: 18-layer single-branch ConvNorm (16/24/48, NO RepDW) 48x48 refiner with P2 residual
         context and decoupled depthwise box/objectness and eye/visibility task heads.
"""

from __future__ import annotations

import copy
import math

import numpy as np
import torch
from torch import nn

from q9_ops import (
    IMAGE_H,
    IMAGE_W,
    ConvNorm,
    DSBlock,
    ExpandedResidualBlock,
    add_sat_i64,
    apply_folded,
    audit_model_fixed_point,
    ensure_deployed_copy,
    extract_s4_unshuffle_int,
    fold_cn,
    fold_linear_conv,
    pw,
    q9_add,
    quantized_conv,
    rep_dw,
    up2,
    up2_i64,
)

ROI_SIZE = 48
S2_GRID = 24
EXTENT_BASE_P3 = 18.0
EXTENT_BASE_P4 = 48.0
_ROI_LUT_IDX = np.arange(ROI_SIZE, dtype=np.int64)


def box_to_side_int(w: int, h: int, is_head: bool) -> int:
    """Firmware people_ts_box_to_side() matching people_twostage_infer.h."""
    mx = max(int(w), int(h))
    mult = 140 if is_head else 132
    return int(np.clip((mx * mult + 50) // 100, 20, 256))


def decode_s1_cell_box(cell_q9: np.ndarray, gx: int, gy: int, stride: int, ext_base: float):
    """Decode (cx, cy, w, h) from a 5-channel Q9 cell [sc, dx, dy, log_w, log_h]."""
    dx = 1.0 / (1.0 + math.exp(-max(-12.0, min(12.0, float(cell_q9[1]) / 512.0))))
    dy = 1.0 / (1.0 + math.exp(-max(-12.0, min(12.0, float(cell_q9[2]) / 512.0))))
    cx = float(np.clip((gx + 2.0 * dx - 0.5) * stride, 0.0, IMAGE_W - 1))
    cy = float(np.clip((gy + 2.0 * dy - 0.5) * stride, 0.0, IMAGE_H - 1))
    lw = max(-3.0, min(3.0, float(cell_q9[3]) / 512.0))
    lh = max(-3.0, min(3.0, float(cell_q9[4]) / 512.0))
    w = int(np.clip(round(ext_base * math.exp(lw)), 4, 256))
    h = int(np.clip(round(ext_base * math.exp(lh)), 4, 256))
    return cx, cy, w, h


def apply_portrait_gain_u8(frame_u8: np.ndarray) -> np.ndarray:
    """Bit-exact firmware two-tier low-light gain matching people.c portrait_input()."""
    mean = int(frame_u8[8:256:16, 8:384:16].sum(dtype=np.int32) // 384)
    if mean <= 0 or mean >= 80:
        return frame_u8
    gain = min(1280, (96 * 256) // mean) if mean <= 29 else min(768, (80 * 256) // mean)
    if gain == 256:
        return frame_u8
    knee = (192 * 256) // gain
    slope = (63 * 65536) // max(1, 255 - knee)
    x = frame_u8.astype(np.int32)
    lin = (x * gain + 128) >> 8
    comp = 192 + (((x - knee) * slope + 32768) >> 16)
    return np.clip(np.where(x <= knee, lin, comp), 0, 255).astype(np.uint8)


def apply_portrait_gain_gpu(frames_u8: torch.Tensor) -> torch.Tensor:
    """Batched GPU version of apply_portrait_gain_u8 on (B, 256, 384) uint8 tensor."""
    x = frames_u8.to(torch.int32)
    mean = x[:, 8:256:16, 8:384:16].sum(dim=(1, 2)) // 384
    need = (mean > 0) & (mean < 80)
    if not need.any():
        return frames_u8
    out = x.clone()
    for b in torch.nonzero(need, as_tuple=False).squeeze(1).tolist():
        m = int(mean[b].item())
        gain = min(1280, (96 * 256) // m) if m <= 29 else min(768, (80 * 256) // m)
        if gain == 256:
            continue
        knee = (192 * 256) // gain
        slope = (63 * 65536) // max(1, 255 - knee)
        xb = x[b]
        lin = (xb * gain + 128) >> 8
        comp = 192 + (((xb - knee) * slope + 32768) >> 16)
        out[b] = torch.where(xb <= knee, lin, comp).clamp(0, 255)
    return out.to(torch.uint8)


def crop_roi_48_int(frame_u8: np.ndarray, center_x: float, center_y: float, side: int):
    """Zero-division integer 48x48 grayscale ROI crop matching people_twostage_infer.h."""
    s = int(np.clip(int(round(side)), 16, min(IMAGE_W, IMAGE_H)))
    left = int(np.clip(int(round(center_x)) - s // 2, 0, IMAGE_W - s))
    top = int(np.clip(int(round(center_y)) - s // 2, 0, IMAGE_H - s))
    off = ((2 * _ROI_LUT_IDX + 1) * s * 683) >> 16
    return frame_u8[np.ix_(top + off, left + off)], left, top, s


def lin3x3_shift_q4_int(num: int, den: int) -> int:
    """Bit-exact firmware people_ts_lin3x3_shift_q4() without hardware division."""
    if den <= 0 or num == 0:
        return 0
    neg = num < 0
    a = -num if neg else num
    rem = (a << 5) + (den >> 1)
    q = 0
    for bit in (5, 4, 3, 2, 1, 0):
        sh = den << bit
        if rem >= sh:
            rem -= sh
            q |= 1 << bit
    return -q if neg else q


def _dw_single(ch: int, stride: int = 1) -> ConvNorm:
    return ConvNorm(ch, ch, kernel=3, stride=stride, groups=ch)


def _ds_single(cin: int, cout: int, stride: int = 1) -> nn.Sequential:
    return nn.Sequential(_dw_single(cin, stride), pw(cin, cout))


class DSResBlock(nn.Module):
    """RepDW(ch, s=1) -> PW(ch -> ch) + saturating residual."""

    def __init__(self, ch: int, deploy: bool = False):
        super().__init__()
        self.qat = False
        self.depth = rep_dw(ch, stride=1, deploy=deploy)
        self.proj = pw(ch, ch)

    def forward(self, x: torch.Tensor) -> torch.Tensor:
        return q9_add(x, self.proj(self.depth(x)), self.qat)


class SingleDSResBlock(nn.Module):
    """Single-branch DW(ch, s=1) -> PW(ch -> ch) + saturating residual (NO RepDW)."""

    def __init__(self, ch: int):
        super().__init__()
        self.qat = False
        self.depth = _dw_single(ch, stride=1)
        self.proj = pw(ch, ch)

    def forward(self, x: torch.Tensor) -> torch.Tensor:
        return q9_add(x, self.proj(self.depth(x)), self.qat)


class PeopleStage1S4(nn.Module):
    """23-layer full-frame S4 (96x64x4) dual-scale wide-P4 head+face detector with P4 context."""

    def __init__(
        self,
        s4_ch: int = 16,
        p3_ch: int = 28,
        p4_ch: int = 36,
        p6_ch: int = 96,
        use_p4_ctx: bool = True,
        use_s4_dw: bool = True,
        use_p3_smooth: bool = True,
        dual_head: bool = True,
        deploy: bool = False,
    ):
        super().__init__()
        assert s4_ch % 4 == 0 and p3_ch % 4 == 0 and p4_ch % 4 == 0 and p6_ch % 4 == 0
        assert p4_ch <= 48
        self.s4_ch = s4_ch
        self.p3_ch = p3_ch
        self.p4_ch = p4_ch
        self.p6_ch = p6_ch
        self.use_p4_ctx = use_p4_ctx
        self.use_s4_dw = use_s4_dw
        self.use_p3_smooth = use_p3_smooth
        self.dual_head = dual_head
        self.qat = False

        self.stem = pw(4, s4_ch)
        self.s4_dw = rep_dw(s4_ch, stride=1, deploy=deploy) if use_s4_dw else None
        self.p3 = DSBlock(s4_ch, p3_ch, stride=2, deploy=deploy)
        self.p4 = DSBlock(p3_ch, p4_ch, stride=2, deploy=deploy)
        self.p4_ctx = DSResBlock(p4_ch, deploy=deploy) if use_p4_ctx else None
        self.p5_down = DSBlock(p4_ch, 48, stride=2, deploy=deploy)
        self.p5_ctx = ExpandedResidualBlock(48, 64, deploy=deploy)
        self.p6_dw = rep_dw(48, stride=2, deploy=deploy)
        self.p6_exp = pw(48, p6_ch)
        self.p6_mid = pw(p6_ch, p6_ch)
        self.p6_prj = pw(p6_ch, 48)

        self.fpn_p5_to_p4 = pw(48, p4_ch)
        self.fpn_p4_smooth = rep_dw(p4_ch, stride=1, deploy=deploy)
        self.fpn_p4_to_p3 = pw(p4_ch, p3_ch)
        self.fpn_p3_smooth = rep_dw(p3_ch, stride=1, deploy=deploy) if use_p3_smooth else None

        self.head = nn.Conv2d(p3_ch, 12, kernel_size=1, bias=True)
        nn.init.constant_(self.head.bias, 0.0)
        nn.init.constant_(self.head.bias[0], -4.6)
        nn.init.constant_(self.head.bias[5], -4.6)

        if dual_head:
            self.head_p4 = nn.Conv2d(p4_ch, 12, kernel_size=1, bias=True)
            nn.init.constant_(self.head_p4.bias, 0.0)
            nn.init.constant_(self.head_p4.bias[0], -4.6)
            nn.init.constant_(self.head_p4.bias[5], -4.6)
        else:
            self.head_p4 = None

    def enable_qat(self, enabled: bool = True) -> None:
        self.qat = enabled
        for m in self.modules():
            if hasattr(m, "qat") and m is not self:
                m.qat = enabled

    def forward(self, x: torch.Tensor):
        s = self.stem(x)
        if self.s4_dw is not None:
            s = self.s4_dw(s)
        p3 = self.p3(s)
        p4 = self.p4(p3)
        if self.p4_ctx is not None:
            p4 = self.p4_ctx(p4)
        p5 = self.p5_ctx(self.p5_down(p4))
        p6 = self.p6_prj(self.p6_mid(self.p6_exp(self.p6_dw(p5))))
        p5_f = q9_add(p5, up2(p6), self.qat)
        p4_f = self.fpn_p4_smooth(q9_add(p4, up2(self.fpn_p5_to_p4(p5_f)), self.qat))
        p3_f = q9_add(p3, up2(self.fpn_p4_to_p3(p4_f)), self.qat)
        if self.fpn_p3_smooth is not None:
            p3_f = self.fpn_p3_smooth(p3_f)
        if self.qat:
            o3 = quantized_conv(p3_f, self.head, None)
            o4 = quantized_conv(p4_f, self.head_p4, None) if self.head_p4 is not None else None
        else:
            o3 = self.head(p3_f)
            o4 = self.head_p4(p4_f) if self.head_p4 is not None else None
        return (o3, o4) if self.dual_head else o3


class PeopleStage2Rect(nn.Module):
    """18-layer single-branch ConvNorm 48x48 refiner with decoupled box/obj and eye/vis heads (NO RepDW).

    Input (B, 4, 24, 24) pixel-unshuffled Q9 ROI (4 * (p - 128) / 512).
    Output (B, 13, 24, 24) concatenated from two decoupled task heads:
      head_box [0..4] (padded to 8ch on C export): obj, dx, dy, log_w, log_h
      head_eye [5..12] (exact 8ch on C export):    el_hm, el_dx, el_dy, er_hm, er_dx, er_dy, el_vis, er_vis
    """

    def __init__(self, p1_ch: int = 16, p2_ch: int = 24, p3_ch: int = 48, use_p2_ctx: bool = True):
        super().__init__()
        assert p1_ch % 4 == 0 and p2_ch % 4 == 0 and p3_ch % 4 == 0
        assert max(p1_ch, p2_ch, p3_ch) <= 48
        self.p1_ch = p1_ch
        self.p2_ch = p2_ch
        self.p3_ch = p3_ch
        self.use_p2_ctx = use_p2_ctx
        self.qat = False

        self.stem = pw(4, p1_ch)
        self.p1 = _ds_single(p1_ch, p1_ch, stride=1)
        self.p2 = _ds_single(p1_ch, p2_ch, stride=2)
        self.p2_ctx = SingleDSResBlock(p2_ch) if use_p2_ctx else None
        self.p3 = _ds_single(p2_ch, p3_ch, stride=2)
        self.p3_ctx = _ds_single(p3_ch, p3_ch, stride=1)
        self.fpn_32 = pw(p3_ch, p2_ch)
        self.fpn_2_dw = _dw_single(p2_ch, stride=1)
        self.fpn_21 = pw(p2_ch, p1_ch)

        self.fpn_1_box_dw = _dw_single(p1_ch, stride=1)
        self.head_box = nn.Conv2d(p1_ch, 5, kernel_size=1, bias=True)
        nn.init.constant_(self.head_box.bias, 0.0)
        nn.init.constant_(self.head_box.bias[0], -3.5)

        self.fpn_1_eye_dw = _dw_single(p1_ch, stride=1)
        self.head_eye = nn.Conv2d(p1_ch, 8, kernel_size=1, bias=True)
        nn.init.constant_(self.head_eye.bias, 0.0)
        nn.init.constant_(self.head_eye.bias[0], -4.0)
        nn.init.constant_(self.head_eye.bias[3], -4.0)

    def enable_qat(self, enabled: bool = True) -> None:
        self.qat = enabled
        for m in self.modules():
            if hasattr(m, "qat") and m is not self:
                m.qat = enabled

    def forward(self, x: torch.Tensor) -> torch.Tensor:
        p1 = self.p1(self.stem(x))
        p2 = self.p2(p1)
        if self.p2_ctx is not None:
            p2 = self.p2_ctx(p2)
        p3 = self.p3_ctx(self.p3(p2))
        p2_f = self.fpn_2_dw(q9_add(p2, up2(self.fpn_32(p3)), self.qat))
        p1_in = q9_add(p1, up2(self.fpn_21(p2_f)), self.qat)
        fb = self.fpn_1_box_dw(p1_in)
        fe = self.fpn_1_eye_dw(p1_in)
        if self.qat:
            ob = quantized_conv(fb, self.head_box, None)
            oe = quantized_conv(fe, self.head_eye, None)
        else:
            ob = self.head_box(fb)
            oe = self.head_eye(fe)
        return torch.cat([ob, oe], dim=1)


def deploy_people_stage1(model: PeopleStage1S4) -> PeopleStage1S4:
    src_copy = copy.deepcopy(model).cpu().eval()
    src_copy.enable_qat(False)
    dep = PeopleStage1S4(
        s4_ch=model.s4_ch,
        p3_ch=model.p3_ch,
        p4_ch=model.p4_ch,
        p6_ch=model.p6_ch,
        use_p4_ctx=model.use_p4_ctx,
        use_s4_dw=model.use_s4_dw,
        use_p3_smooth=model.use_p3_smooth,
        dual_head=model.dual_head,
        deploy=True,
    ).cpu().eval()
    src = ensure_deployed_copy(src_copy).cpu().eval()
    dep.load_state_dict(src.state_dict(), strict=True)
    x64 = torch.randn(2, 4, 64, 96, dtype=torch.float64)
    with torch.no_grad():
        y_ref = src_copy.double()(x64)
        y_dep = dep.double()(x64)
        max_err = (
            max(float((y_ref[0] - y_dep[0]).abs().max().item()), float((y_ref[1] - y_dep[1]).abs().max().item()))
            if model.dual_head
            else float((y_ref - y_dep).abs().max().item())
        )
        assert max_err < 1e-4, f"CPU float64 RepDW fusion mismatch: {max_err}"
    dep.float()
    return dep


class FixedPeopleStage1Runner:
    """Bit-exact folded integer runner for 23-layer PeopleStage1S4."""

    def __init__(self, model: PeopleStage1S4, device: torch.device):
        self.device = device
        self.use_p4_ctx = model.use_p4_ctx
        m = deploy_people_stage1(model)
        self.deployed = m
        self.audit = audit_model_fixed_point(m)
        assert self.audit["all_safe"], f"Stage 1 overflow audit failed: {self.audit}"
        L = {
            "stem": fold_cn("stem", m.stem, device),
            "s4_dw": fold_cn("s4_dw", m.s4_dw, device),
            "p3.0": fold_cn("p3.0", m.p3[0], device),
            "p3.1": fold_cn("p3.1", m.p3[1], device),
            "p4.0": fold_cn("p4.0", m.p4[0], device),
            "p4.1": fold_cn("p4.1", m.p4[1], device),
            "p5_down.0": fold_cn("p5_down.0", m.p5_down[0], device),
            "p5_down.1": fold_cn("p5_down.1", m.p5_down[1], device),
            "p5_ctx.depth": fold_cn("p5_ctx.depth", m.p5_ctx.depth, device),
            "p5_ctx.expand": fold_cn("p5_ctx.expand", m.p5_ctx.expand, device),
            "p5_ctx.project": fold_cn("p5_ctx.project", m.p5_ctx.project, device),
            "p6_dw": fold_cn("p6_dw", m.p6_dw, device),
            "p6_exp": fold_cn("p6_exp", m.p6_exp, device),
            "p6_mid": fold_cn("p6_mid", m.p6_mid, device),
            "p6_prj": fold_cn("p6_prj", m.p6_prj, device),
            "fpn_p5_to_p4": fold_cn("fpn_p5_to_p4", m.fpn_p5_to_p4, device),
            "fpn_p4_smooth": fold_cn("fpn_p4_smooth", m.fpn_p4_smooth, device),
            "fpn_p4_to_p3": fold_cn("fpn_p4_to_p3", m.fpn_p4_to_p3, device),
            "fpn_p3_smooth": fold_cn("fpn_p3_smooth", m.fpn_p3_smooth, device),
            "head_p4": fold_linear_conv("head_p4", m.head_p4, device),
            "head": fold_linear_conv("head", m.head, device),
        }
        if self.use_p4_ctx:
            L["p4_ctx.depth"] = fold_cn("p4_ctx.depth", m.p4_ctx.depth, device)
            L["p4_ctx.proj"] = fold_cn("p4_ctx.proj", m.p4_ctx.proj, device)
        self.layers = L

    @torch.no_grad()
    def infer_frames(self, frames_u8: np.ndarray, batch_size: int = 128):
        n = len(frames_u8)
        o3 = np.empty((n, 12, 32, 48), dtype=np.int32)
        o4 = np.empty((n, 12, 16, 24), dtype=np.int32)
        L = self.layers
        for i in range(0, n, batch_size):
            batch = np.asarray(frames_u8[i : i + batch_size], dtype=np.uint8)
            x = torch.from_numpy(extract_s4_unshuffle_int(batch).astype(np.int64)).to(self.device)
            s = apply_folded(apply_folded(x, L["stem"]), L["s4_dw"])
            p3 = apply_folded(apply_folded(s, L["p3.0"]), L["p3.1"])
            p4 = apply_folded(apply_folded(p3, L["p4.0"]), L["p4.1"])
            if self.use_p4_ctx:
                p4 = add_sat_i64(p4, apply_folded(apply_folded(p4, L["p4_ctx.depth"]), L["p4_ctx.proj"]))
            p5_d = apply_folded(apply_folded(p4, L["p5_down.0"]), L["p5_down.1"])
            p5 = add_sat_i64(p5_d, apply_folded(apply_folded(apply_folded(p5_d, L["p5_ctx.depth"]), L["p5_ctx.expand"]), L["p5_ctx.project"]))
            p6 = apply_folded(apply_folded(apply_folded(apply_folded(p5, L["p6_dw"]), L["p6_exp"]), L["p6_mid"]), L["p6_prj"])
            p5_f = add_sat_i64(p5, up2_i64(p6))
            p4_f = apply_folded(add_sat_i64(p4, up2_i64(apply_folded(p5_f, L["fpn_p5_to_p4"]))), L["fpn_p4_smooth"])
            p3_f = apply_folded(add_sat_i64(p3, up2_i64(apply_folded(p4_f, L["fpn_p4_to_p3"]))), L["fpn_p3_smooth"])
            o3[i : i + len(batch)] = apply_folded(p3_f, L["head"]).to(torch.int32).cpu().numpy()
            o4[i : i + len(batch)] = apply_folded(p4_f, L["head_p4"]).to(torch.int32).cpu().numpy()
        return o3, o4


class FixedPeopleStage2Runner:
    """Bit-exact folded integer runner for 18-layer PeopleStage2Rect."""

    def __init__(self, model: PeopleStage2Rect, device: torch.device):
        self.device = device
        self.use_p2_ctx = model.use_p2_ctx
        m = copy.deepcopy(model).cpu().eval()
        m.enable_qat(False)
        self.deployed = m
        self.audit = audit_model_fixed_point(m)
        assert self.audit["all_safe"], f"Stage 2 overflow audit failed: {self.audit}"
        L = {
            "stem": fold_cn("stem", m.stem, device),
            "p1.0": fold_cn("p1.0", m.p1[0], device),
            "p1.1": fold_cn("p1.1", m.p1[1], device),
            "p2.0": fold_cn("p2.0", m.p2[0], device),
            "p2.1": fold_cn("p2.1", m.p2[1], device),
            "p3.0": fold_cn("p3.0", m.p3[0], device),
            "p3.1": fold_cn("p3.1", m.p3[1], device),
            "p3_ctx.0": fold_cn("p3_ctx.0", m.p3_ctx[0], device),
            "p3_ctx.1": fold_cn("p3_ctx.1", m.p3_ctx[1], device),
            "fpn_32": fold_cn("fpn_32", m.fpn_32, device),
            "fpn_2_dw": fold_cn("fpn_2_dw", m.fpn_2_dw, device),
            "fpn_21": fold_cn("fpn_21", m.fpn_21, device),
            "fpn_1_box_dw": fold_cn("fpn_1_box_dw", m.fpn_1_box_dw, device),
            "head_box": fold_linear_conv("head_box", m.head_box, device),
            "fpn_1_eye_dw": fold_cn("fpn_1_eye_dw", m.fpn_1_eye_dw, device),
            "head_eye": fold_linear_conv("head_eye", m.head_eye, device),
        }
        if self.use_p2_ctx:
            L["p2_ctx.depth"] = fold_cn("p2_ctx.depth", m.p2_ctx.depth, device)
            L["p2_ctx.proj"] = fold_cn("p2_ctx.proj", m.p2_ctx.proj, device)
        self.layers = L

    @torch.no_grad()
    def infer_rois(self, rois_u8: np.ndarray, batch_size: int = 256) -> np.ndarray:
        n = len(rois_u8)
        out = np.empty((n, 13, S2_GRID, S2_GRID), dtype=np.int32)
        L = self.layers
        for i in range(0, n, batch_size):
            r = np.asarray(rois_u8[i : i + batch_size], dtype=np.int32)
            q = 4 * (r - 128)
            u = np.stack([q[:, 0::2, 0::2], q[:, 0::2, 1::2], q[:, 1::2, 0::2], q[:, 1::2, 1::2]], axis=1)
            x = torch.from_numpy(u.astype(np.int64)).to(self.device)
            p1 = apply_folded(apply_folded(apply_folded(x, L["stem"]), L["p1.0"]), L["p1.1"])
            p2 = apply_folded(apply_folded(p1, L["p2.0"]), L["p2.1"])
            if self.use_p2_ctx:
                p2 = add_sat_i64(p2, apply_folded(apply_folded(p2, L["p2_ctx.depth"]), L["p2_ctx.proj"]))
            p3 = apply_folded(apply_folded(apply_folded(apply_folded(p2, L["p3.0"]), L["p3.1"]), L["p3_ctx.0"]), L["p3_ctx.1"])
            p2_f = apply_folded(add_sat_i64(p2, up2_i64(apply_folded(p3, L["fpn_32"]))), L["fpn_2_dw"])
            p1_in = add_sat_i64(p1, up2_i64(apply_folded(p2_f, L["fpn_21"])))
            ob = apply_folded(apply_folded(p1_in, L["fpn_1_box_dw"]), L["head_box"])
            oe = apply_folded(apply_folded(p1_in, L["fpn_1_eye_dw"]), L["head_eye"])
            out[i : i + len(r), 0:5] = ob.to(torch.int32).cpu().numpy()
            out[i : i + len(r), 5:13] = oe.to(torch.int32).cpu().numpy()
        return out
