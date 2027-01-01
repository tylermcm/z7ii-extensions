# SPDX-License-Identifier: MIT
"""Leak-free gate calibration (cross_cal_neg) + held-out blind test (cub_test).

Compares deployed v0.45.0 Stage 2 C header against a fine-tuned Stage 2 .pt
checkpoint under the same deployed Stage 1 C header:
  - Calibrates joint_gate_q9 on cross_cal_neg to target joint_fp <= 5.0%.
  - Calibrates s2_eye_gate_q9 on cross_cal_neg to target eye_fp <= 2.0%.
  - Evaluates both models blind on cub_test (never used for training or selection).
  - Probes intra-bird wing/body false positives on cub_test off-head crops.
"""

from __future__ import annotations

import argparse
import json
import math
from pathlib import Path
import sys

import numpy as np
import torch

SCRIPT_DIR = Path(__file__).resolve().parent
REPO_ROOT = SCRIPT_DIR.parents[1]
if str(SCRIPT_DIR) not in sys.path:
    sys.path.insert(0, str(SCRIPT_DIR))

import diagnose_attribution as da  # noqa: E402
from model import BirdStage2, FixedBirdStage2Runner  # noqa: E402


def _run_s2_batch(r2, frames: np.ndarray, s1_dec: list[dict], prefilter_q9: int):
    rois, meta, idx = [], [], []
    for i, d in enumerate(s1_dec):
        if max(d["body_score"], d["head_score"]) >= prefilter_q9:
            cx, cy, side = da.propose_roi_fw(d)
            roi, l, t, s = da.crop_roi_48_bilinear_fw(frames[i], cx, cy, side)
            rois.append(roi)
            meta.append((l, t, s))
            idx.append(i)
    out_map = {}
    if rois:
        raw = r2.infer_rois(np.stack(rois, axis=0), batch_size=256)
        for k, i in enumerate(idx):
            l, t, s = meta[k]
            out_map[i] = da.decode_stage2_fw(raw[k], l, t, s)
    return out_map


def _joint_and_near(d1: dict, d2: dict | None):
    g = da.GATES
    if d2 is None:
        return -32768, False
    s1_best = max(d1["body_score"], d1["head_score"])
    s2_best = max(d2["head_score"], d2["eye_score"])
    joint_sc = (g["joint_w1_q8"] * s1_best + g["joint_w2_q8"] * s2_best + 128) >> 8
    s2_head_ok = d2["head_score"] >= g["s2_head_gate_q9"]
    dx_q4 = d2["eye_x_q4"] - d2["head_x_q4"]
    dy_q4 = d2["eye_y_q4"] - d2["head_y_q4"]
    lim_q4 = max(12 << 4, (d2["head_side_q4"] * g["s2_eye_head_dist_q8"] + 128) >> 8)
    e_near = (not s2_head_ok) or ((dx_q4 * dx_q4 + dy_q4 * dy_q4) <= (lim_q4 * lim_q4))
    return joint_sc, e_near


def _eval_model(
    name: str,
    r2,
    s1_neg_dec: list[dict],
    neg_arr: np.ndarray,
    s1_cal_dec: list[dict],
    cal_arr: np.ndarray,
    cal_lb: np.ndarray,
    s1_te_dec: list[dict],
    te_arr: np.ndarray,
    te_lb: np.ndarray,
    wing_rois: np.ndarray,
    prefilter_q9: int,
    target_joint_fp: float,
    target_eye_fp: float,
) -> dict:
    g = da.GATES
    n_neg = len(neg_arr)
    n_cal = len(cal_arr)
    n_te = len(te_arr)

    # 1) Calibrate joint_gate_q9 strictly on cross_cal_neg
    neg_s2 = _run_s2_batch(r2, neg_arr, s1_neg_dec, prefilter_q9)
    neg_joints = np.full(n_neg, -32768, dtype=np.int32)
    neg_eye_scores = np.full(n_neg, -32768, dtype=np.int32)
    neg_eye_vis = np.full(n_neg, -32768, dtype=np.int32)
    neg_near = np.zeros(n_neg, dtype=np.bool_)
    for i in range(n_neg):
        d2 = neg_s2.get(i)
        js, en = _joint_and_near(s1_neg_dec[i], d2)
        neg_joints[i] = js
        neg_near[i] = en
        if d2 is not None:
            neg_eye_scores[i] = d2["eye_score"]
            neg_eye_vis[i] = d2["eye_vis"]

    cand_j = np.sort(neg_joints[neg_joints > -32000])
    max_j_fp = int(math.floor(n_neg * target_joint_fp))
    joint_gate = int(cand_j[-max_j_fp]) if (0 < max_j_fp < len(cand_j)) else int(np.quantile(neg_joints, 1.0 - target_joint_fp))
    while (neg_joints >= joint_gate).sum() > max_j_fp:
        joint_gate += 1

    # 2) Joint 2D calibration of (s2_eye_gate_q9, s2_eye_vis_q9) on (cross_cal_neg, cub_cal) -- ZERO cub_test leakage
    cal_s2 = _run_s2_batch(r2, cal_arr, s1_cal_dec, prefilter_q9)
    cal_j = np.full(n_cal, -32768, dtype=np.int32)
    cal_es = np.full(n_cal, -32768, dtype=np.int32)
    cal_ev = np.full(n_cal, -32768, dtype=np.int32)
    cal_near = np.zeros(n_cal, dtype=np.bool_)
    cal_err = np.full(n_cal, 999.0, dtype=np.float32)
    cal_has_eye = np.zeros(n_cal, dtype=np.bool_)
    for i in range(n_cal):
        d2 = cal_s2.get(i)
        js, en = _joint_and_near(s1_cal_dec[i], d2)
        cal_j[i] = js
        cal_near[i] = en
        _, _, _, _, _, _, _, ex, ey, ev = cal_lb[i]
        if ev > 0.5:
            cal_has_eye[i] = True
        if d2 is not None:
            cal_es[i] = d2["eye_score"]
            cal_ev[i] = d2["eye_vis"]
            if ev > 0.5:
                px, py = (d2["eye_x_q4"] + 8) >> 4, (d2["eye_y_q4"] + 8) >> 4
                cal_err[i] = math.hypot(px - ex, py - ey)

    max_e_fp = int(math.floor(n_neg * target_eye_fp))
    vis_candidates = sorted({-512, -256, -124, 0, 128, 256, 384, 512, 640, 768, 896, 1024, 1280})
    best_pair = None
    best_key = (-1, -1, -1)
    for vg in vis_candidates:
        el = neg_eye_scores[(neg_joints >= joint_gate) & (neg_eye_vis >= vg) & neg_near]
        if len(el) <= max_e_fp:
            eg = int(el.min()) if len(el) else -32768
        else:
            s_el = np.sort(el)
            eg = int(s_el[-max_e_fp])
            while ((neg_joints >= joint_gate) & (neg_eye_vis >= vg) & neg_near & (neg_eye_scores >= eg)).sum() > max_e_fp:
                eg += 1
        acc = (cal_j >= joint_gate) & (cal_ev >= vg) & cal_near & (cal_es >= eg) & cal_has_eye
        h3 = int((acc & (cal_err <= 3.0)).sum())
        h5 = int((acc & (cal_err <= 5.0)).sum())
        ey = int(acc.sum())
        if (h3, h5, ey) > best_key:
            best_key = (h3, h5, ey)
            best_pair = (eg, vg)

    eye_gate, vis_gate = best_pair if best_pair is not None else (g["s2_eye_gate_q9"], g["s2_eye_vis_q9"])
    cal_j_fp = 100.0 * float((neg_joints >= joint_gate).sum()) / max(1, n_neg)
    cal_e_fp = 100.0 * float(((neg_joints >= joint_gate) & (neg_eye_vis >= vis_gate) & neg_near & (neg_eye_scores >= eye_gate)).sum()) / max(1, n_neg)

    # 3) Blind evaluation on cub_test using ONLY calibrated gates
    te_s2 = _run_s2_batch(r2, te_arr, s1_te_dec, prefilter_q9)
    n_vis = 0
    cnt = {"EYE": 0, "S2_HEAD": 0, "S1_HEAD": 0, "BODY": 0, "SMALL": 0, "MISS": 0}
    errs = []
    hit3 = 0
    hit5 = 0
    for i in range(n_te):
        _, _, _, _, _, _, _, ex, ey, ev = te_lb[i]
        has_eye = ev > 0.5
        if has_eye:
            n_vis += 1
        d1 = s1_te_dec[i]
        d2 = te_s2.get(i)
        js, en = _joint_and_near(d1, d2)
        use_bh = (d1["bhead_score"] >= d1["head_score"] - 256) and (d1["bhead_score"] > -32000)
        c_hscore = d1["bhead_score"] if use_bh else d1["head_score"]
        main_acc = (d2 is not None) and (js >= joint_gate)
        s2_head_ok = (d2 is not None) and (d2["head_score"] >= g["s2_head_gate_q9"])
        s2_eye_ok = (d2 is not None) and (d2["eye_score"] >= eye_gate) and (d2["eye_vis"] >= vis_gate) and en

        if main_acc and s2_eye_ok:
            cnt["EYE"] += 1
            if has_eye:
                px, py = (d2["eye_x_q4"] + 8) >> 4, (d2["eye_y_q4"] + 8) >> 4
                err = math.hypot(px - ex, py - ey)
                errs.append(err)
                if err <= 3.0:
                    hit3 += 1
                if err <= 5.0:
                    hit5 += 1
        elif main_acc and s2_head_ok:
            cnt["S2_HEAD"] += 1
        elif main_acc and c_hscore >= g["s1_head_roi_q9"]:
            cnt["S1_HEAD"] += 1
        elif main_acc:
            cnt["BODY"] += 1
        elif d1["small_score"] >= g["s1_small_gate_q9"]:
            cnt["SMALL"] += 1
        else:
            cnt["MISS"] += 1

    # 3) Intra-bird wing probe on cub_test off-head crops
    wing_report = {"n": len(wing_rois)}
    if len(wing_rois):
        w_out = r2.infer_rois(wing_rois, batch_size=256)
        wh = w_out[:, 0].max(axis=(1, 2))
        we = w_out[:, 4].max(axis=(1, 2))
        wing_report.update({
            "head_ge_gate_pct": round(100.0 * float((wh >= g["s2_head_gate_q9"]).mean()), 2),
            "eye_ge_cal_gate_pct": round(100.0 * float((we >= eye_gate).mean()), 2),
            "eye_p95": int(np.quantile(we, 0.95)),
        })

    ea = np.asarray(errs, dtype=np.float32) if errs else np.array([], dtype=np.float32)
    return {
        "name": name,
        "recommended_gates": {
            "s1_prefilter_q9": prefilter_q9,
            "joint_gate_q9": joint_gate,
            "s2_eye_gate_q9": eye_gate,
            "s2_eye_vis_q9": vis_gate,
            "s2_head_gate_q9": g["s2_head_gate_q9"],
        },
        "calibration_cross_cal_neg": {
            "n_neg": n_neg,
            "joint_fp_pct": round(cal_j_fp, 3),
            "eye_fp_pct": round(cal_e_fp, 3),
        },
        "cub_test_blind": {
            "n_frames": n_te,
            "n_visible_eye": n_vis,
            "targets": cnt,
            "emitted_eye_err_le_3px_pct": round(100.0 * float((ea <= 3.0).mean()), 2) if len(ea) else 0.0,
            "emitted_eye_err_le_5px_pct": round(100.0 * float((ea <= 5.0).mean()), 2) if len(ea) else 0.0,
            "emitted_eye_median_px": round(float(np.median(ea)), 2) if len(ea) else -1.0,
            "e2e_hit3_pct": round(100.0 * hit3 / max(1, n_vis), 2),
            "e2e_hit5_pct": round(100.0 * hit5 / max(1, n_vis), 2),
        },
        "cub_test_wing_probe": wing_report,
    }


def _collect_wing_rois(frames: np.ndarray, labels: np.ndarray) -> np.ndarray:
    rois = []
    for i in range(len(frames)):
        x0, y0, x1, y1, hx, hy, hs, _ex, _ey, _ev = labels[i]
        if hs <= 0:
            continue
        bw, bh = x1 - x0, y1 - y0
        cx, cy = 0.5 * (x0 + x1), 0.5 * (y0 + y1) + 0.15 * bh
        if math.hypot(cx - hx, cy - hy) >= max(16.0, 1.4 * hs):
            side = int(np.clip(0.45 * max(bw, bh), 24, 96))
            roi, _, _, _ = da.crop_roi_48_bilinear_fw(frames[i], round(cx), round(cy), side)
            rois.append(roi)
    return np.stack(rois, axis=0) if rois else np.zeros((0, 48, 48), dtype=np.uint8)


def main() -> None:
    ap = argparse.ArgumentParser(description="Leak-free gate calibration + cub_test blind comparison.")
    ap.add_argument("--data-dir", type=Path, required=True)
    ap.add_argument("--s1-header", type=Path, default=REPO_ROOT / "extensions/plugins/bird_af/bird_twostage_stage1_weights.h")
    ap.add_argument("--base-s2-header", type=Path, default=REPO_ROOT / "extensions/plugins/bird_af/bird_twostage_stage2_weights.h")
    ap.add_argument("--cand-s2-pt", type=Path, required=True)
    ap.add_argument("--prefilter-q9", type=int, default=-1280)
    ap.add_argument("--target-joint-fp", type=float, default=0.05)
    ap.add_argument("--target-eye-fp", type=float, default=0.02)
    ap.add_argument("--out-json", type=Path, default=REPO_ROOT / "artifacts/bird-twostage/blind_test_compare.json")
    args = ap.parse_args()

    device = torch.device("cuda" if torch.cuda.is_available() else "cpu")
    r1 = da.HeaderStage1Runner(args.s1_header, device)
    r2_base = da.HeaderStage2Runner(args.base_s2_header, device)
    ck = torch.load(args.cand_s2_pt, map_location="cpu", weights_only=False)
    sd = ck["model"] if isinstance(ck, dict) and "model" in ck else ck
    m_cand = BirdStage2().eval()
    m_cand.load_state_dict(sd, strict=True)
    r2_cand = FixedBirdStage2Runner(m_cand, device)

    neg_arr = np.asarray(np.load(args.data_dir / "cross_cal_neg-frames.npy", mmap_mode="r"), dtype=np.uint8)
    cal_arr = np.asarray(np.load(args.data_dir / "cub_cal-frames.npy", mmap_mode="r"), dtype=np.uint8)
    cal_lb = np.asarray(np.load(args.data_dir / "cub_cal-labels.npy"), dtype=np.float32)
    te_arr = np.asarray(np.load(args.data_dir / "cub_test-frames.npy", mmap_mode="r"), dtype=np.uint8)
    te_lb = np.asarray(np.load(args.data_dir / "cub_test-labels.npy"), dtype=np.float32)
    wing_rois = _collect_wing_rois(te_arr, te_lb)

    print(f"Running Stage 1 on cross_cal_neg={len(neg_arr)}, cub_cal={len(cal_arr)}, cub_test={len(te_arr)} (wing_rois={len(wing_rois)})...", flush=True)
    s1_neg_out = r1.infer_frames(neg_arr, batch_size=128)
    s1_neg_dec = [da.decode_stage1_fw(s1_neg_out[i]) for i in range(len(neg_arr))]
    s1_cal_out = r1.infer_frames(cal_arr, batch_size=128)
    s1_cal_dec = [da.decode_stage1_fw(s1_cal_out[i]) for i in range(len(cal_arr))]
    s1_te_out = r1.infer_frames(te_arr, batch_size=128)
    s1_te_dec = [da.decode_stage1_fw(s1_te_out[i]) for i in range(len(te_arr))]

    res_base = _eval_model(
        "v0.45.0_baseline", r2_base, s1_neg_dec, neg_arr, s1_cal_dec, cal_arr, cal_lb, s1_te_dec, te_arr, te_lb,
        wing_rois, args.prefilter_q9, args.target_joint_fp, args.target_eye_fp,
    )
    res_cand = _eval_model(
        args.cand_s2_pt.parent.name, r2_cand, s1_neg_dec, neg_arr, s1_cal_dec, cal_arr, cal_lb, s1_te_dec, te_arr, te_lb,
        wing_rois, args.prefilter_q9, args.target_joint_fp, args.target_eye_fp,
    )

    out = {"device": str(device), "baseline": res_base, "candidate": res_cand}
    args.out_json.parent.mkdir(parents=True, exist_ok=True)
    args.out_json.write_text(json.dumps(out, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    print(json.dumps(out, indent=2, ensure_ascii=False))
    print(f"Saved -> {args.out_json}")


if __name__ == "__main__":
    main()
