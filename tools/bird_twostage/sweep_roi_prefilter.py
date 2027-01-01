# SPDX-License-Identifier: MIT
"""Fixed-weight AB sweep for Bird two-stage Stage 1 prefilter and ROI proposal.

Uses the deployed C weight headers directly via diagnose_attribution.py and
evaluates:
  1) s1_prefilter_q9 sweep: positive recall kept vs negative Stage 2 skip rate.
  2) propose_roi (scale_q9, pad, min_side) sweep: end-to-end EYE recall,
     ROI coverage, <=3px/<=5px accuracy, cross-domain FPR at fixed gate (-463),
     and iso-5%-FPR recalibrated recall/accuracy.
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


# (label, mul_q9, pad_px, min_side, max_side)
# Baseline in bird_twostage_infer.h: mul_q9=820 (~1.60x), pad=12, min=24, max=72.
ROI_CONFIGS = [
    ("base_1.60x+12", 820, 12, 24, 72),
    ("tight_1.60x+4", 820, 4, 20, 72),
    ("tight_1.60x+0", 820, 0, 20, 72),
    ("tight_1.40x+8", 717, 8, 20, 72),
    ("tight_1.40x+4", 717, 4, 20, 72),
    ("tight_1.25x+8", 640, 8, 20, 72),
    ("tight_1.25x+4", 640, 4, 20, 72),
    ("tight_1.20x+4", 614, 4, 18, 72),
    ("tight_1.20x+0", 614, 0, 18, 72),
    ("tight_1.10x+4", 563, 4, 16, 72),
]

PREFILTER_GATES = [-1280, -1100, -1000, -900, -800, -700, -600, -500, -400, -300]


def propose_roi_param(s1: dict, mul_q9: int, pad: int, min_s: int, max_s: int) -> tuple[int, int, int]:
    gate = da.GATES["s1_head_roi_q9"]
    bs, hs, bhs = s1["body_score"], s1["head_score"], s1["bhead_score"]
    bw, bh = s1["body_w_i"], s1["body_h_i"]
    if bhs >= gate and bhs >= hs - 256:
        cx = (s1["bhead_x_q4"] + 8) >> 4
        cy = (s1["bhead_y_q4"] + 8) >> 4
        side = da._clamp(((s1["bhead_side_i"] * mul_q9 + 256) >> 9) + pad, min_s, max_s)
        return cx, cy, side
    if hs > -32000 and (bs <= -32000 or (hs >= gate and hs >= bs - 256)):
        cx = (s1["head_x_q4"] + 8) >> 4
        cy = (s1["head_y_q4"] + 8) >> 4
        side = da._clamp(((s1["head_side_i"] * mul_q9 + 256) >> 9) + pad, min_s, max_s)
        return cx, cy, side
    bmax = max(bw, bh)
    bx, by = (s1["body_x_q4"] + 8) >> 4, (s1["body_y_q4"] + 8) >> 4
    if bhs > -2560 and bmax > 80:
        bhx, bhy = (s1["bhead_x_q4"] + 8) >> 4, (s1["bhead_y_q4"] + 8) >> 4
        cx = (bhx * 166 + bx * 90 + 128) >> 8
        cy = (bhy * 166 + by * 90 + 128) >> 8
        side = da._clamp((bmax * 148 + 128) >> 8, 36, 88)
    else:
        cx = bx
        cy = by - ((bh * 31 + 128) >> 8)
        side = da._clamp((bmax * 166 + 128) >> 8, 32, 88)
    return da._clamp(cx, 0, da.FRAME_W - 1), da._clamp(cy, 0, da.FRAME_H - 1), side


def eval_roi_config(
    label: str,
    cfg: tuple[int, int, int, int],
    r2: da.HeaderStage2Runner,
    pos_arr: np.ndarray,
    pos_lb: np.ndarray,
    s1_pos_dec: list[dict],
    neg_arr: np.ndarray,
    s1_neg_dec: list[dict],
) -> dict:
    mul_q9, pad, min_s, max_s = cfg
    n_pos = len(pos_arr)
    n_neg = len(neg_arr)
    g = da.GATES

    # Positive Stage 2
    p_rois, p_meta, p_idx = [], [], []
    for i, d in enumerate(s1_pos_dec):
        if max(d["body_score"], d["head_score"]) >= g["s1_prefilter_q9"]:
            cx, cy, side = propose_roi_param(d, mul_q9, pad, min_s, max_s)
            roi, left, top, s = da.crop_roi_48_bilinear_fw(pos_arr[i], cx, cy, side)
            p_rois.append(roi)
            p_meta.append((left, top, s))
            p_idx.append(i)
    p_s2 = {}
    if p_rois:
        p_out = r2.infer_rois(np.stack(p_rois, axis=0), batch_size=256)
        for k, i in enumerate(p_idx):
            l, t, s = p_meta[k]
            p_s2[i] = (da.decode_stage2_fw(p_out[k], l, t, s), l, t, s)

    # Negative Stage 2
    n_rois, n_meta, n_idx = [], [], []
    for i, d in enumerate(s1_neg_dec):
        if max(d["body_score"], d["head_score"]) >= g["s1_prefilter_q9"]:
            cx, cy, side = propose_roi_param(d, mul_q9, pad, min_s, max_s)
            roi, left, top, s = da.crop_roi_48_bilinear_fw(neg_arr[i], cx, cy, side)
            n_rois.append(roi)
            n_meta.append((left, top, s))
            n_idx.append(i)
    n_s2 = {}
    if n_rois:
        n_out = r2.infer_rois(np.stack(n_rois, axis=0), batch_size=256)
        for k, i in enumerate(n_idx):
            l, t, s = n_meta[k]
            n_s2[i] = da.decode_stage2_fw(n_out[k], l, t, s)

    # Negative joint scores for iso-5%-FPR calibration
    neg_joints = np.full(n_neg, -32768, dtype=np.int32)
    neg_joint_fp = 0
    neg_eye_fp = 0
    for i in range(n_neg):
        d1 = s1_neg_dec[i]
        d2 = n_s2.get(i)
        if d2 is None:
            continue
        s1_best = max(d1["body_score"], d1["head_score"])
        s2_best = max(d2["head_score"], d2["eye_score"])
        js = (g["joint_w1_q8"] * s1_best + g["joint_w2_q8"] * s2_best + 128) >> 8
        neg_joints[i] = js
        res = da.fuse_fw(d1, d2)
        if res["main_acc"]:
            neg_joint_fp += 1
        if res["target"] == "EYE":
            neg_eye_fp += 1
    p95_joint = int(np.quantile(neg_joints, 0.95))

    # Positive metrics at fixed gate (-463) and iso-5%-FPR (p95_joint)
    n_vis = 0
    n_cov = 0
    n_eye = 0
    n_s2_head = 0
    n_miss = 0
    errs_em = []
    n_hit3 = 0
    n_hit5 = 0
    n_iso_eye = 0
    n_iso_hit3 = 0
    n_iso_hit5 = 0
    for i in range(n_pos):
        _, _, _, _, _, _, _, ex, ey, ev = pos_lb[i]
        has_eye = ev > 0.5
        if has_eye:
            n_vis += 1
        entry = p_s2.get(i)
        d1 = s1_pos_dec[i]
        d2 = entry[0] if entry else None
        res = da.fuse_fw(d1, d2)
        if res["target"] == "EYE":
            n_eye += 1
        elif res["target"] == "S2_HEAD":
            n_s2_head += 1
        elif res["target"] == "MISS":
            n_miss += 1
        if entry is None:
            continue
        _, l, t, s = entry
        if has_eye and (l <= ex < l + s) and (t <= ey < t + s):
            n_cov += 1
        px, py = res["eye_px"]
        err = math.hypot(px - ex, py - ey) if has_eye else 999.0
        if res["target"] == "EYE" and has_eye:
            errs_em.append(err)
            if err <= 3.0:
                n_hit3 += 1
            if err <= 5.0:
                n_hit5 += 1
        # Iso-5%-FPR check
        s1_best = max(d1["body_score"], d1["head_score"])
        s2_best = max(d2["head_score"], d2["eye_score"])
        js = (g["joint_w1_q8"] * s1_best + g["joint_w2_q8"] * s2_best + 128) >> 8
        if js >= p95_joint and res["eye_ok"]:
            n_iso_eye += 1
            if has_eye and err <= 3.0:
                n_iso_hit3 += 1
            if has_eye and err <= 5.0:
                n_iso_hit5 += 1

    ea = np.asarray(errs_em, dtype=np.float32) if errs_em else np.array([], dtype=np.float32)
    return {
        "label": label,
        "mul_q9": mul_q9,
        "pad": pad,
        "min_side": min_s,
        "max_side": max_s,
        "roi_covers_eye_pct": round(100.0 * n_cov / max(1, n_vis), 2),
        "eye_cnt": n_eye,
        "s2_head_cnt": n_s2_head,
        "miss_cnt": n_miss,
        "emitted_eye_le_3px_pct": round(100.0 * float((ea <= 3.0).mean()), 2) if len(ea) else 0.0,
        "emitted_eye_le_5px_pct": round(100.0 * float((ea <= 5.0).mean()), 2) if len(ea) else 0.0,
        "emitted_eye_median_px": round(float(np.median(ea)), 2) if len(ea) else -1.0,
        "e2e_hit3_pct": round(100.0 * n_hit3 / max(1, n_vis), 2),
        "e2e_hit5_pct": round(100.0 * n_hit5 / max(1, n_vis), 2),
        "neg_joint_fp_pct": round(100.0 * neg_joint_fp / max(1, n_neg), 2),
        "neg_eye_fp_pct": round(100.0 * neg_eye_fp / max(1, n_neg), 2),
        "neg_joint_p95": p95_joint,
        "iso5_eye_cnt": n_iso_eye,
        "iso5_hit3_pct": round(100.0 * n_iso_hit3 / max(1, n_vis), 2),
        "iso5_hit5_pct": round(100.0 * n_iso_hit5 / max(1, n_vis), 2),
    }


def main() -> None:
    ap = argparse.ArgumentParser(description="Fixed-weight AB sweep for Bird two-stage ROI & prefilter.")
    ap.add_argument("--data-dir", type=Path, required=True)
    ap.add_argument("--s1-header", type=Path, default=REPO_ROOT / "extensions/plugins/bird_af/bird_twostage_stage1_weights.h")
    ap.add_argument("--s2-header", type=Path, default=REPO_ROOT / "extensions/plugins/bird_af/bird_twostage_stage2_weights.h")
    ap.add_argument("--max-pos", type=int, default=0)
    ap.add_argument("--max-neg", type=int, default=0)
    ap.add_argument("--out-json", type=Path, default=REPO_ROOT / "artifacts/bird-twostage/sweep_roi_prefilter.json")
    args = ap.parse_args()

    device = torch.device("cuda" if torch.cuda.is_available() else "cpu")
    r1 = da.HeaderStage1Runner(args.s1_header, device)
    r2 = da.HeaderStage2Runner(args.s2_header, device)

    pos_fr = np.load(args.data_dir / "cub_cal-frames.npy", mmap_mode="r")
    pos_lb = np.load(args.data_dir / "cub_cal-labels.npy")
    neg_fr = np.load(args.data_dir / "cross_cal_neg-frames.npy", mmap_mode="r")
    n_pos = min(len(pos_fr), args.max_pos) if args.max_pos > 0 else len(pos_fr)
    n_neg = min(len(neg_fr), args.max_neg) if args.max_neg > 0 else len(neg_fr)
    pos_arr = np.asarray(pos_fr[:n_pos], dtype=np.uint8)
    pos_lb = np.asarray(pos_lb[:n_pos], dtype=np.float32)
    neg_arr = np.asarray(neg_fr[:n_neg], dtype=np.uint8)

    # Single Stage 1 pass shared across all sweeps
    s1_pos_out = r1.infer_frames(pos_arr, batch_size=128)
    s1_pos_dec = [da.decode_stage1_fw(s1_pos_out[i]) for i in range(n_pos)]
    s1_neg_out = r1.infer_frames(neg_arr, batch_size=128)
    s1_neg_dec = [da.decode_stage1_fw(s1_neg_out[i]) for i in range(n_neg)]

    # 1) Prefilter sweep
    pos_s1_best = np.array([max(d["body_score"], d["head_score"]) for d in s1_pos_dec], dtype=np.int32)
    neg_s1_best = np.array([max(d["body_score"], d["head_score"]) for d in s1_neg_dec], dtype=np.int32)
    prefilter_rows = []
    for gt in PREFILTER_GATES:
        prefilter_rows.append({
            "s1_prefilter_q9": gt,
            "pos_pass_pct": round(100.0 * float((pos_s1_best >= gt).mean()), 2),
            "pos_dropped": int((pos_s1_best < gt).sum()),
            "neg_skip_pct": round(100.0 * float((neg_s1_best < gt).mean()), 2),
        })

    # 2) ROI proposal sweep
    roi_rows = []
    for label, mul_q9, pad, min_s, max_s in ROI_CONFIGS:
        row = eval_roi_config(
            label, (mul_q9, pad, min_s, max_s), r2,
            pos_arr, pos_lb, s1_pos_dec, neg_arr, s1_neg_dec,
        )
        roi_rows.append(row)
        print(
            f"{label:14s} | cov={row['roi_covers_eye_pct']:5.2f}% | "
            f"EYE={row['eye_cnt']:3d} med={row['emitted_eye_median_px']:4.2f}px | "
            f"hit3={row['e2e_hit3_pct']:5.2f}% hit5={row['e2e_hit5_pct']:5.2f}% | "
            f"negFP={row['neg_joint_fp_pct']:4.2f}% eyeFP={row['neg_eye_fp_pct']:4.2f}% | "
            f"iso5_hit3={row['iso5_hit3_pct']:5.2f}% iso5_hit5={row['iso5_hit5_pct']:5.2f}%"
        )

    out = {
        "n_pos": n_pos,
        "n_neg": n_neg,
        "device": str(device),
        "pos_s1_best_quantiles": {
            f"p{q:02d}": int(np.quantile(pos_s1_best, q / 100.0)) for q in (0, 1, 2, 5, 10, 50)
        },
        "neg_s1_best_quantiles": {
            f"p{q:02d}": int(np.quantile(neg_s1_best, q / 100.0)) for q in (10, 25, 50, 75, 90, 95, 99)
        },
        "prefilter_sweep": prefilter_rows,
        "roi_sweep": roi_rows,
    }
    args.out_json.parent.mkdir(parents=True, exist_ok=True)
    args.out_json.write_text(json.dumps(out, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    print(f"Saved -> {args.out_json}")


if __name__ == "__main__":
    main()
