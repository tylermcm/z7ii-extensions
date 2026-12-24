# Advanced pixel shift for the Nikon Z 7II: benchmark and evaluation results

All inputs model the Nikon Z 7II (45.7 MP, raw 8288 x 5520, image 8256 x 5504 at left 16 /
top 8, RGGB, 14-bit, black 1008, white 16383): synthetic frames in real Z 7II NEF containers
and the two CC0 Z 7II samples from raw.pixls.us (`Z72_0027.NEF`, lossless; `Z72_0031.NEF`,
packed). Everything was measured with the desktop tool `tools/z7ii_pixelshift`; the
machine-readable files are in [`results/`](results/). The design is in [DESIGN.md](DESIGN.md).
**Nothing here ran on a camera.**

## Current state

The core in this tree has these changes over the first version of `ps_core`, all measured
below:

| change | where | default | effect (synthetic data) |
|---|---|---|---|
| G1 same-site motion veto | `ps_merge.c` | on (robust modes) | motion part of `adaptive` +5.0 to +6.4 dB on the chart and +2.2 to +4.0 dB on the image scenes at ISO 100 (pixel-shift pattern, held-out means) |
| G2 noise model and kernels (consensus noise line, D_tr noise floor, flat-area kernel size) | `ps_align.c`, `ps_merge.c` | on | ISO 1600 +5.6 to +10 dB static on the image scenes; the "high ISO MTF50 collapse" was a metric artefact |
| G3 band-limited truth (PSNR-BL) | `src/synth.c`, `src/metrics.c` (tool only) | n/a | explains the PSNR drop at 16/32 frames, scale 1 |
| Dark-block noise constant β | `ps_align.c` | on | model correct in dark areas; PSNR −0.19 to +0.24 dB |
| Alignment noise cap (Z 7II noise profile from published measurements) | `ps_align.c` | on | none on the synthetic matrix (360 runs identical); the K-3 III real-data cases go from 0/3 to 3/3 aligned |
| Merge noise cap (slope α of the merge model ≤ 4 × the profile) | `ps_align.c` | on | none on the synthetic matrix (360 runs identical); on the K-3 III frames α 14.5–18.3 → 14.0, mask in static areas unchanged (≥ 254.9) |
| Clip handling (measured clip level 16383, exact white where every sample clipped, clipped samples out of the motion tests) | `ps_merge.c` | on | unclipped scenes bit-identical; 2 stops over-exposed, 4 frames: fully clipped output 65533–65534 → 65535, `adaptive` 31.47 → 38.52 dB |
| Frame brightness equalisation (per-frame, per-channel gain from block means; applied in both passes) | `ps_align.c`, `ps_merge.c` | on | without drift 31 of 68 eval runs bit-identical, the rest −0.01 to +0.03 dB; 3 % drift, 4 frames: `adaptive` 48.14 → 50.35 dB (50.37 without drift), coverage 176 → 246 of 255 |
| Affine fit precision (demeaned on the weighted node centroid, slopes Q24 inside `ps_align`) | `ps_align.c` | on | `fast` bit-identical; `adaptive`/`handheld` grid error 0.0578 → 0.0572 px (mean of 39 runs), worst grid point 0.2663 → 0.2621 px; solver corner error against a double oracle at most 0.072 → 0.003 px |
| DistortionCorrection Off (NikonNEFInfo DistortionInfo byte 4 = 2) writes no WarpRectilinear2 | `ps_lens.c` | on | none on the CC0 NEFs (byte 4 = 1); tested on synthetic blocks |
| Local motion search (tile offsets) | `ps_merge.c` | **off** (`ps_params.local_motion = 0`; desktop `--local-motion`) | +1.4 dB on the chart at 8 frames, but not at 16 frames and −0.1 to −0.4 dB on the image scenes; the camera glue never enables it |

**How to read the tables.** Sections 2–5 show `adaptive` and `handheld` after G1–G3 and
*before* the β fit, with the pre-G1/G2 `adaptive` value next to it where it explains a
decision. The β fit moves those values by −0.19 to +0.24 dB; the per-run values of the
current default are the `*_after` columns of `results/betafix_matrix.csv`. With the local
search off, the current default is bit-identical to the "before" values of
`results/motion_local_matrix.csv`. The [held-out validation](#held-out-validation) tables
(seeds 1–6, two image scenes) were measured with the current code and give both the default
and the `--local-motion` values.

## Read this first

- **The ground truth is synthetic.** Every quality number below (PSNR, SSIM, false colour,
  ghosting, MTF50, alignment error) compares a merge with a scene rendered by `src/synth.c`:
  known sub-pixel shifts, a Gaussian PSF, a 1 px box aperture, RGGB sampling and an
  approximate Poisson–Gaussian noise model. It is not a measured Z 7II calibration, and
  there is no real Z 7II pixel-shift series in these tests.
- **Desktop timings are not camera timings.** They come from an Apple M1 at `-O3`, with
  large caches and fast RAM. The camera runs the same core sources built for Cortex-A9
  soft-float, without NEON, on one worker, with synchronous card I/O. Nothing here predicts
  camera seconds; use the numbers only to compare modes and stages with each other.
- **The 4 min JPEG / 8 min DNG figures are the upstream project's.** They come from its own
  16-shot camera test of 2026-12-01 with the legacy merge (`docs/pixel-shift.md:88`,
  `Version.md:166`). They are not reproduced here.
- `reference` is multithreaded on macOS (`dispatch_apply_f` in `src/reference.c:92`, all
  8 cores). `legacy` and the core modes (`fast`, `adaptive`, `handheld`) run on one thread.
  Comparing `reference` wall time with the others is therefore not like for like.
- Sections 2–5 use one seed (the default, 1). The seed sets the noise, the IBIS jitter or
  handheld offsets, the chart's random patches and the motion objects. The spread over
  seeds 2–6, and a second image scene, are in [Held-out validation](#held-out-validation):
  on the image scene the standard deviation over seeds is a few hundredths of a dB, on the
  chart up to 0.8 dB (pixel shift) and 2.6 dB (handheld pattern).
- The thresholds of G1, G2, the β fit and the local search were tuned on the same synthetic
  scenes and seed they are evaluated on in sections 2–5. The held-out check is still
  synthetic data.

## Setup

| item | value |
|---|---|
| machine | Apple M1 (8 cores), 16 GB RAM, macOS 15.7.3 (24G419) |
| compiler | Apple clang 17.0.0 (clang-1700.0.13.5), CMake 4.2.0, Ninja |
| LibRaw | 0.22.3 (Homebrew), used for the `--scene image` decode only |
| tool flags | `-O3 -DNDEBUG -std=gnu11 -arch arm64 -Wall -Wextra -mcpu=apple-m1` |
| core flags | the same plus `-ffreestanding -fno-builtin -Wconversion -Wno-sign-conversion` |
| build | Release, out of tree, 0 warnings on a clean rebuild |
| source | upstream commit `3fa532f` (v0.33.0) plus the `advanced-pixel-shift` tree. Source fingerprint, from the repository root: `shasum -a 256 extensions/plugins/pixel_merge/core/*.[ch] tools/z7ii_pixelshift/src/*.[ch] tools/z7ii_pixelshift/CMakeLists.txt \| sort -k2 \| shasum -a 256`. Gap fixes `5da22508…038a40`; β fit `2870dca5…c80b9c`; local search `8c0ef5b6…dff8e7` and `b2133b4b…19a7f7` (held-out runs and bench); local search opt-in `817da7e2…bab7fe`. Later lens-metadata work changed `ps_dng.c`, `ps_lens.c` and the tool, not the merge |
| tests | `ctest` passing and `scripts/check_core.sh` (Homebrew LLVM + lld) `check_core: OK` at every step; core text 39,935 bytes (first version), 43,717 (gap fixes), 44,025 (β fit), 46,407 (local search), 46,443 (opt-in) |
| load | Section 1: no other jobs (1-minute load average 2.2 at the start, 3.9–4.5 during the runs, the bench itself). Sections 2–5, the gap-fix, β and local-search runs: other jobs on the machine (load average 7 to 60), so their merge times are rough |

## 1. Bench: 4 × Z72_0031.NEF, all modes, 10 stages

Measured with the gap fixes, the β fit and the local motion search compiled in and enabled.
The four frames are identical, so the search moves no tile and the output equals the current
default; the time includes only its gate test. The machine was close to idle: no other jobs, load average 2.2
at the start of the first run and 3.9–4.5 during the runs (1-minute value, from `uptime`; the
load is the bench itself, mostly the 8 `reference` threads; the 15-minute value was still
19–20 from earlier jobs that had finished). The log is `results/bench_real4_load.txt`. An earlier
run of the first core version on a loaded machine (load 7 to 13) is kept as
`results/bench_real4_*_firstround.*`; its medians are in the last row of the first table.

Command (run three times without storing the DNG, then once with `--output-dir`; the tool
deletes each DNG right after timing it):

```sh
z7ii-pixelshift bench --files Z72_0031.NEF Z72_0031.NEF Z72_0031.NEF Z72_0031.NEF \
    --algorithms legacy,fast,adaptive,handheld,reference --json F --csv F [--output-dir DIR]
```

Input: the CC0 raw.pixls.us `Z72_0031.NEF` (8256×5504 active, 14-bit uncompressed,
85 MB), given four times. The four frames are **identical**, so the true displacement is
zero. That exercises every stage at full size, but it is not a real pixel-shift series:
the robustness, local search and fallback paths see no disagreement (no tile is searched
with a moved offset). Scale is 1 for every mode (the default for 4 frames), output
8256×5504 = 45.4 MP, DNG 272.6 MB. NEFs are preloaded: stage 1 is the `fread` of 341 MB from
a warm page cache, stage 2 the decode.

Median of 3 runs without storage, in seconds (min–max in brackets):

| stage | legacy | fast | adaptive | handheld | reference |
|---|---|---|---|---|---|
| 1 NEF read | 0.024 (0.024–0.027) | same | same | same | same |
| 2 RAW decompression | 0.094 (0.094–0.099) | 0.105 (0.104–0.110) | 0.110 (0.109–0.114) | 0.111 (0.110–0.115) | 0.109 (0.108–0.114) |
| 3 sample normalisation | 0.000 | 0.065 (0.065–0.065) | 0.285 (0.285–0.288) | 0.382 (0.382–0.383) | 0.372 (0.372–0.377) |
| 4 displacement estimation | 0.000 | 0.002 | 0.005 | 0.078 (0.078–0.078) | 1.181 (1.176–1.182) |
| 5 alignment | n/a (in 4) | 0.095 (0.094–0.095) | 0.284 (0.284–0.286) | 0.285 (0.284–0.285) | n/a (in 6) |
| 6 reconstruction | 0.095 (0.095–0.096) | 1.385 (1.384–1.386) | 3.516 (3.515–3.544) | 3.522 (3.521–3.532) | 5.035 (5.028–5.105) |
| 7 demosaicing | n/a (joint with 6) | n/a | n/a | n/a | n/a |
| 8 colour processing | n/a (DNG keeps camera RGB) | n/a | n/a | n/a | n/a |
| 9 DNG generation | 0.000 | 0.000 | 0.000 | 0.000 | 0.000 |
| 10 storage write | n/a (not stored) | n/a | n/a | n/a | n/a |
| **total** | **0.214** (0.214–0.223) | **1.676** (1.675–1.684) | **4.224** (4.222–4.266) | **4.419** (4.409–4.422) | **6.759** (6.754–6.836) |
| MP/s (median) | 212.4 | 27.1 | 10.8 | 10.3 | 6.7 |
| arena reserved | – | 22.9 MB | 33.1 MB | 47.3 MB | – |
| arena / heap peak | 1.2 MB (heap) | 19.9 MB | 28.2 MB | 28.3 MB | 2022.1 MB (heap) |
| allocations | 5 | 55 | 68 | 76 | 423 |
| first core version, loaded machine: total median | 0.425 | 4.399 | 9.348 | 10.565 | 16.166 |

With `--output-dir` (one run, DNG really written with `F_FULLFSYNC` to the internal SSD,
then deleted):

| stage | legacy | fast | adaptive | handheld | reference |
|---|---|---|---|---|---|
| 9 DNG generation | 0.005 | 0.008 | 0.021 | 0.008 | 0.009 |
| 10 storage write (272.6 MB) | 0.107 | 0.175 | 0.087 | 0.109 | 0.087 |
| total | 0.345 | 1.874 | 4.333 | 4.528 | 6.951 |

Process peak RSS over a whole bench run: 2.42 GB (`/usr/bin/time -l`, maximum resident set),
set by `reference`; before `reference` it was 0.45 GB, most of it the four decoded frames.
The noise model the core estimated on the reference frame: α 0.420, β 16.75 DN² (all runs).

Notes on the bench:

- **The spread is small**: at most 1 % between runs of the same mode for stages 3–6 and
  the totals (stages 1–2 up to 13 %, a few ms). The spread of up to 3× in the earlier loaded
  run was the other jobs on the machine, not the code: on the idle machine every mode is 2.0
  to 2.6 times faster than those medians, although `adaptive` and `handheld` now do more work
  (the same-site test, the β fit, the local search gate). The like-for-like cost of the
  changes is the emulator instruction count (tool README: `adaptive` merge 119.6 → 120.6 M
  instructions at 4 frames).
- `reference` runs on 8 threads (`dispatch_apply_f`), the other modes on one, so its wall
  time is not comparable with theirs.
- **Stage 9 without storage is 0.000 s** for a reason, not a bug: on a little-endian host
  `ps_dng_rows` passes the rows straight to the writer (`core/ps_dng.c:385-386`), and with
  no file there is no copy. With a file it is the copy into the 8 MB output buffer
  (`OUT_BUFFER_BYTES`, `src/main.c:50`), 5–21 ms.
- **Stage 10** (0.09–0.18 s for 272.6 MB) is the internal SSD with a full fsync, one run
  each. It says nothing about an SD or CFexpress card in the camera.
- **Stages 7 and 8 do not exist as separate steps**: the core reconstructs from the CFA
  directly (kernel regression), and the DNG keeps linear camera RGB, so there is no colour
  pass.
- Reconstruction (stage 6) is 80–83 % of every core mode's time (`fast` 83 %, `adaptive`
  83 %, `handheld` 80 %). `reference` spends 2 GB of heap at scale 1 with 4 frames.
- These are M1 desktop timings at `-O3`; they say nothing about camera seconds (see "Read
  this first").

## 2. Eval: small synthetic chart

Command, for every combination below (`legacy` is skipped on small bursts because it
needs the full Z 7II geometry):

```sh
z7ii-pixelshift eval --small --frames N --scale S --iso I [--motion] \
    --algorithms fast,adaptive,handheld,reference --json F --csv F
```

Burst: 1024×704 active chart, pixel-shift pattern with 0.03 px IBIS jitter, PSF σ 0.35 px,
seed 1. Scale 2 is run only for 16 and 32 frames, the series that sample a half-pixel
lattice. 24 runs in all. The full table is `results/eval_small_chart.csv` (after the gap
fixes, before the β fit); `results/eval_small_chart_oldcore.csv` has the core before them, measured with the
same, current tool.

PSNR (all channels, dB) after the gap fixes G1–G3, with `adaptive` before them in its own
column. `fast` and `reference` did not change. With `--motion`, the static part (outside
the motion mask) and the motion part are shown as static / motion.

| frames, scale, ISO | fast | adaptive before | **adaptive** | handheld | reference |
|---|---|---|---|---|---|
| 4, s1, 100 | 51.72 | 48.51 | **50.37** | 50.37 | 33.62 |
| 8, s1, 100 | 54.62 | 49.25 | **51.64** | 51.64 | 33.86 |
| 16, s1, 100 | 42.77 | 42.21 | **42.42** | 42.42 | 34.25 |
| 32, s1, 100 | 42.75 | 42.21 | **42.41** | 42.41 | 34.30 |
| 16, s2, 100 | 50.77 | 49.12 | **50.31** | 50.31 | 34.53 |
| 32, s2, 100 | 52.76 | 50.05 | **51.53** | 51.54 | 34.63 |
| 4, s1, 100, motion | 51.09 / 32.63 | 47.75 / 34.03 | **49.56 / 42.21** | 49.56 / 42.21 | 32.69 / 42.68 |
| 8, s1, 100, motion | 53.90 / 33.32 | 48.42 / 36.92 | **50.70 / 43.04** | 50.70 / 43.04 | 32.90 / 43.93 |
| 16, s1, 100, motion | 41.71 / 33.49 | 41.20 / 37.57 | **41.38 / 42.46** | 41.38 / 42.46 | 33.23 / 44.96 |
| 32, s1, 100, motion | 41.63 / 31.84 | 41.16 / 37.26 | **41.31 / 43.73** | 41.31 / 43.73 | 33.22 / 45.27 |
| 16, s2, 100, motion | 50.10 / 30.11 | 48.34 / 34.33 | **49.54 / 40.13** | 49.54 / 40.13 | 33.58 / 44.61 |
| 32, s2, 100, motion | 52.11 / 30.34 | 49.16 / 35.59 | **50.40 / 42.11** | 50.41 / 42.11 | 33.61 / 44.85 |
| 4, s1, 1600 | 41.14 | 40.96 | **43.04** | 43.04 | 34.74 |
| 8, s1, 1600 | 44.13 | 43.57 | **45.58** | 45.58 | 34.40 |
| 16, s1, 1600 | 41.52 | 41.12 | **41.60** | 41.60 | 34.78 |
| 32, s1, 1600 | 42.08 | 41.63 | **41.91** | 41.91 | 34.81 |
| 16, s2, 1600 | 41.12 | 41.07 | **43.64** | 43.64 | 35.19 |
| 32, s2, 1600 | 44.01 | 43.73 | **46.04** | 46.04 | 35.23 |
| 4, s1, 1600, motion | 40.61 / 32.36 | 40.39 / 33.67 | **42.69 / 39.40** | 42.69 / 39.40 | 33.83 / 41.41 |
| 8, s1, 1600, motion | 43.58 / 33.15 | 42.95 / 36.44 | **45.15 / 40.83** | 45.15 / 40.83 | 33.44 / 42.03 |
| 16, s1, 1600, motion | 40.57 / 33.40 | 40.18 / 37.29 | **40.65 / 40.53** | 40.65 / 40.53 | 33.77 / 42.62 |
| 32, s1, 1600, motion | 41.07 / 31.81 | 40.63 / 37.12 | **40.89 / 42.20** | 40.89 / 42.20 | 33.75 / 42.14 |
| 16, s2, 1600, motion | 40.62 / 29.96 | 40.53 / 33.90 | **43.35 / 38.34** | 43.35 / 38.34 | 34.27 / 41.99 |
| 32, s2, 1600, motion | 43.47 / 30.23 | 43.13 / 35.16 | **45.58 / 40.86** | 45.58 / 40.86 | 34.26 / 41.70 |

Ghosting (lower is better) with motion, ISO 100: `fast` 0.0100–0.0145, `adaptive` and
`handheld` 0.0032–0.0048 (0.0068–0.0097 before the fixes), `reference` 0.0025–0.0035.

PSNR-BL (gap G3): PSNR against the truth band-limited by a 0.30 output px
Gaussian, next to the usual point-sampled truth, static runs (point / band-limited):

| frames, scale | ISO 100 fast | ISO 100 adaptive | ISO 1600 fast | ISO 1600 adaptive |
|---|---|---|---|---|
| 4, s1 | 51.72 / 42.73 | 50.37 / 43.00 | 41.14 / 39.08 | 43.04 / 40.49 |
| 8, s1 | 54.62 / 43.14 | 51.64 / 43.31 | 44.13 / 40.77 | 45.58 / 41.80 |
| 16, s1 | 42.77 / 57.38 | 42.42 / 54.84 | 41.52 / 47.09 | 41.60 / 48.49 |
| 32, s1 | 42.75 / 59.77 | 42.41 / 55.60 | 42.08 / 50.04 | 41.91 / 50.72 |
| 16, s2 | 50.77 / 50.14 | 50.31 / 50.08 | 41.12 / 41.05 | 43.64 / 43.65 |
| 32, s2 | 52.76 / 51.95 | 51.53 / 51.29 | 44.01 / 43.90 | 46.04 / 46.09 |

MTF50 on the slanted edge (cycles per output pixel; truth 0.394 at scale 1, 0.198 at scale
2), measured with the robust edge fit (see G2 below; the values with the old fit were 0.053–0.066 at scale 2 and ISO 1600 for `fast` and `adaptive`).
`adaptive` before the gap fixes, with the same fit, in brackets:

| frames, scale | truth | ISO 100: fast / adaptive (before) / reference | ISO 1600: fast / adaptive (before) / reference |
|---|---|---|---|
| 4, s1 | 0.394 | 0.390 / 0.389 (0.389) / 0.388 | 0.389 / 0.388 (0.388) / 0.395 |
| 8, s1 | 0.394 | 0.388 / 0.386 (0.387) / 0.386 | 0.389 / 0.387 (0.388) / 0.388 |
| 16, s1 | 0.394 | 0.336 / 0.334 (0.334) / 0.388 | 0.334 / 0.335 (0.333) / 0.390 |
| 32, s1 | 0.394 | 0.335 / 0.333 (0.333) / 0.387 | 0.335 / 0.336 (0.335) / 0.389 |
| 16, s2 | 0.198 | 0.195 / 0.196 (0.195) / 0.171 | 0.194 / 0.195 (0.194) / 0.178 |
| 32, s2 | 0.198 | 0.195 / 0.195 (0.195) / 0.171 | 0.194 / 0.194 (0.194) / 0.178 |

Alignment RMS against the truth: core modes 0.007–0.050 raw px in every chart run.
`reference` 0.074–0.088 px at ISO 100 and 0.56–0.61 px at ISO 1600 (measured only at the
image centre, see the tool README).

## 3. Eval: real CC0 NEF scene, 16 frames

```sh
z7ii-pixelshift eval --small --scene image --image Z72_0031.NEF --frames 16 --scale S \
    --iso I [--motion] --algorithms fast,adaptive,handheld,reference
```

The scene is `Z72_0031.NEF` decoded with LibRaw, a 2000×1312 active crop. It is still a
synthetic burst: the real image is only the scene that gets shifted, blurred, sampled
and noised. 8 runs; full table in `results/eval_image16.csv` (before the fixes:
`results/eval_image16_oldcore.csv`). MTF50 is not measured (no slanted edge in this scene).
After the gap fixes, `adaptive` before them in its own column:

| scale, ISO | fast | adaptive before | **adaptive** | handheld | reference |
|---|---|---|---|---|---|
| s1, 100 | 60.79 | 63.68 | **63.72** | 63.72 | 61.91 |
| s1, 1600 | 49.40 | 49.35 | **54.92** | 54.92 | 55.30 |
| s2, 100 | 55.58 | 60.05 | **62.46** | 62.46 | 61.87 |
| s2, 1600 | 43.57 | 43.74 | **53.79** | 53.79 | 55.26 |
| s1, 100, motion (static / motion) | 60.14 / 36.26 | 63.42 / 45.29 | **63.42 / 47.94** | 63.42 / 47.92 | 59.96 / 50.71 |
| s1, 1600, motion (static / motion) | 48.67 / 36.13 | 48.61 / 44.84 | **54.41 / 45.16** | 54.41 / 45.16 | 54.83 / 49.30 |
| s2, 100, motion (static / motion) | 54.89 / 32.39 | 59.80 / 42.18 | **62.55 / 44.90** | 62.55 / 44.89 | 59.81 / 49.74 |
| s2, 1600, motion (static / motion) | 42.95 / 32.30 | 43.45 / 41.58 | **53.20 / 42.89** | 53.20 / 42.89 | 54.81 / 48.64 |

Overall PSNR with motion (s1/s2): ISO 100 `fast` 43.57/39.99, `adaptive` 54.81/52.27
(52.39/49.55 before), `reference` 56.24/55.75; ISO 1600 `fast` 42.55/38.49, `adaptive`
50.69/48.97 (47.63/43.07 before), `reference` 53.16/52.96. False colour, static runs:
`adaptive` 0.0097/0.0129 at ISO 100 (s1/s2) and 0.028/0.032 at ISO 1600, `reference`
0.012/0.012 and 0.023/0.023, `fast` 0.014/0.028 and 0.056/0.110.

## 4. Handheld displacement pattern (extra)

The pixel-shift pattern never exercises the `handheld` mode's wide search: with it,
`handheld` and `adaptive` give identical numbers in every run above. So a few runs use
`--pattern handheld` (random offsets, default ±3 px; `--handheld-px 8` and `24` for larger
ones). Small chart, ISO 100; full table in `results/eval_handheld_pattern.csv`.

After the gap fixes (`results/eval_handheld_pattern.csv`; before:
`eval_handheld_pattern_oldcore.csv`), `adaptive` before them in its own column:

| run | fast | adaptive before | **adaptive** | handheld | reference |
|---|---|---|---|---|---|
| 8 f, s1, ±3 px | **39.31** | 39.10 | 39.16 | 39.16 | 33.67 |
| 16 f, s2, ±3 px | **39.78** | 39.44 | 39.51 | 39.51 | 34.21 |
| 8 f, s1, ±3 px, motion (static / motion) | 38.36 / 33.06 | 38.12 / 36.23 | 38.16 / 36.12 | 38.21 / 36.19 | 32.68 / **43.65** |
| 16 f, s2, ±3 px, motion | 39.03 / 30.82 | 38.49 / 34.88 | 38.56 / 35.10 | 38.58 / 34.89 | 33.26 / **44.51** |
| 16 f, s2, ±8 px | 32.27 (3/16 frames used) | 34.01 | 33.97 (14/16, align RMS 2.46 px) | **39.23** (16/16, 0.021 px) | 34.21 |
| 16 f, s2, ±24 px | 20.93 (4/16, 19.9 px) | 24.25 | 24.41 (11/16, 20.8 px) | **39.55** (16/16, 0.019 px) | 33.62 |
| image scene, 16 f, s2, ±3 px | 56.51 | 59.31 | 60.77 | 60.77 | **60.86** |

Random offsets almost never put two frames on the same green sites, so the motion test of
G1 does not apply here; the small changes come from G2. In the ±24 px failure case (11 of
16 frames used, 20.8 px alignment error) `adaptive` MTF50 went from 0.129 to 0.108.

## 5. Full-size eval, 16 frames

```sh
z7ii-pixelshift eval --full --frames 16 --iso 100 \
    --algorithms legacy,fast,adaptive,handheld,reference
```

Full Z 7II geometry (8288×5520 raw, 8256×5504 active), static chart, scale 2, output
16512×11008 = 181.8 MP. After the gap fixes: maximum RSS 6.74 GB, peak footprint 7.36 GB
(`/usr/bin/time -l`), wall time 453 s for the whole command, most of it rendering the burst
and the two truths (other jobs were running). With the first core version and without the
band-limited truth: 5.79 GB, 6.28 GB, 288 s.

After the gap fixes (`results/eval_full16.*`; the files of the first core version are
`eval_full16_oldcore.*`, with the old MTF fit and no PSNR-BL). Values of the first core
version in brackets where they changed. MTF50 uses the new edge fit for every mode, so the `legacy`
and `fast` MTF50 changes are the metric, not the merge; their pixels did not change.

| mode | PSNR | PSNR-BL | PSNR-Y | SSIM-Y | false colour | MTF50 (truth 0.198) | align RMS / max (px) | merge time |
|---|---|---|---|---|---|---|---|---|
| legacy | 46.65 | 47.04 | 47.05 | 0.9962 | 0.0283 | 0.192 (0.147) | 0.207 / 0.453 | 6.1 s (1.05 s) |
| fast | 51.92 | 51.24 | **53.73** | 0.9974 | 0.0234 | **0.196** (0.151) | 0.015 / 0.033 | 143.3 s (42.0 s) |
| adaptive | **52.16** (51.76) | **51.84** | 52.86 (52.46) | **0.9983** (0.9979) | **0.0131** (0.0162) | 0.195 (0.188) | 0.032 / 0.108 | 34.5 s (54.9 s) |
| handheld | 52.14 (51.73) | 51.82 | 52.84 (52.44) | **0.9983** (0.9978) | **0.0131** (0.0163) | 0.195 (0.189) | 0.079 / 0.163 | 34.6 s (33.0 s) |
| reference | 34.94 | 35.49 | 33.90 | 0.9559 | 0.0400 | 0.169 | 17.8 / 40.9 (centre) | 77.0 s (89.6 s) |

The merge times were taken under background load (both runs), so they swing by 3× between
runs (`fast` 42 s then 143 s with identical output) and say nothing about the modes. The `reference`
centre flow error repeats the known problem described in the tool README: the centre of
the full chart is flat background, where its tile flow is unconstrained.

## Gap fixes

The first version of the core left three gaps. This section says what was changed for each, how a
change was accepted, and what it costs. The design side is in [DESIGN.md](DESIGN.md)
(noise model, tensor, kernel and robustness steps).

**Acceptance rule.** The eval matrix of sections 2–4 (small chart at 4/8/16/32 frames,
ISO 100/1600, motion on/off, scale 1/2; image scene at 16 frames; handheld pattern) is run
after each change. A change is kept only if it improves its target and no configuration
loses more than 0.3 dB PSNR (all, static or motion part), and alignment error and MTF50 do
not get worse. Every step was compared with the step before it, with the same tool and
metrics. Per-step `adaptive` numbers are in `results/gapfix_steps.csv`.

### G3: 16 and 32 frames below 8 frames at scale 1 (evaluation)

- **Cause.** At scale 1 the output pixels sit exactly on the raw sites. A 4 or 8 frame
  series samples every channel at those sites and nowhere else, so it reproduces the
  point-sampled truth, aliasing included: the chart's zone plate and sub-2 px bars put
  energy above the raw Nyquist limit into both in the same way. A 16 or 32 frame series
  adds half-pixel samples between output pixels; the kernel regression blends them in, which
  band-limits the output. Against an aliased truth that reads as error.
- **Change (tool only, no core change).** `synth.c` also renders a band-limited truth
  (the fine scene through a 0.30 output px Gaussian before sampling) and `eval` reports
  PSNR-BL against it, in the table, the JSON (`psnr_bl_db`) and the CSV.
- **Result.** Against the band-limited truth the order flips: `fast` at scale 1, ISO 100
  scores 42.73 / 43.14 dB at 4 / 8 frames and 57.38 / 59.77 dB at 16 / 32 frames (`adaptive`
  43.00 / 43.31 against 54.84 / 55.60). The point-truth PSNR drop at scale 1 is therefore
  the metric, not lost detail.
- **What remains.** MTF50 at scale 1 is still lower with 16/32 frames (0.334 against
  0.386–0.390 at 4/8 frames, truth 0.394): the half-pixel samples do soften the edge at
  scale 1. That is the price of using them at that scale; scale 2, the tool's and the
  camera glue's default for 16+ frames, keeps MTF50 at 0.194–0.196 against 0.198.

### G2: high ISO (MTF50 collapse, scale 2 worse than scale 1)

The first analysis blamed the denoise blend at `core/ps_merge.c:272`. Taken apart, the gap had
three separate causes, one of them in the metric:

1. **Metric.** `mtf50_slanted_edge` fitted the edge line to the per-row derivative peak.
   At ISO 1600 the noise moved those peaks, the fitted slope came out wrong and the
   super-sampled edge profile was smeared. The fit now uses rows averaged over 5 rows and
   only the part of the derivative above 4 robust sigmas of its noise. With the new fit
   `fast` and `adaptive` read 0.194–0.195 at scale 2 and ISO 1600 (truth 0.198), not
   0.053–0.066. The MTF50 "collapse" was a measurement artefact; every MTF50 in this file
   uses the new fit.
2. **Noise model (F4).** The least-squares fit through all brightness bins followed the
   texture in textured bins: α 30.4 on the ISO 100 chart (truth 0.55), 38.9 at ISO 1600
   (truth 8.75), and on the image scene β 3,795 DN² with α 0.01. A consensus line search
   (the line through two bins that most bins agree with, then a least-squares refit on
   those) now gives α 0.54 / 9.7 on the chart and 0.53 / 8.3 on the image. β is still
   too high (170 to 2,300 DN² against about 3 to 16 in the simulation). The alignment
   weights keep the old fit, because the new one raised alignment error by up to 0.013 px.
3. **Tensor and kernel (F1, F2).** The fixed tensor threshold D_tr (60 s-units) lies below
   the edge strength of pure noise at ISO 1600 (about 100), so every pixel was treated as an
   edge and the denoise kernel never switched on. D_tr now has a floor of 12 · 8·√α. With
   16+ frames at scale 2 the automatic k_detail is halved (0.15 px), and that also halved the
   flat-area kernel; the flat-area kernel now stays 0.9 px.

Tried and dropped: a fixed 0.5 px fallback kernel for rejected samples (+0.4 dB in moving
areas at ISO 100, −0.6 dB at ISO 1600 on the image scene).

**Result (`adaptive`, static PSNR):** image scene ISO 1600 49.35 → 54.92 dB at scale 1 and
43.74 → 53.79 dB at scale 2, now within 0.4 and 1.5 dB of `reference`; image scale 2 ISO 100
60.05 → 62.46 dB (above `reference`, 61.87). Chart: +0.2 to +2.6 dB in every run.
Scale 2 is still 1.1 dB below scale 1 on the image at ISO 1600 (5.6 dB before).

**Order.** Applied alone, on the old core, G2 lost 0.4–1.0 dB in the motion part of 9
chart runs (it smooths moving content harder), so it failed the rule. It was accepted on top
of G1, where no run loses more than 0.3 dB.

### G1: motion

- **Cause.** The quad-mean robustness test cannot see a ripple or texture change that stays
  within the local variance, so most samples of the other frames were kept inside moving
  regions, and `adaptive` trailed `reference` by 4.5–10.3 dB there.
- **Change.** A same-site test in the merge: frames whose global displacements differ by
  an even-sum integer vector sample the same green sites, so their green difference is noise
  only, with no aliasing. Each frame is tested against the reference if it is same-site
  with it, otherwise against another frame of its own site class; a 3×3-quad window with a
  mean z² above 5 sets that quad's weight to 0 for both frames, and two independent hits
  against the reference set it to 0 for every frame. Full description in DESIGN.md.
- **Tried and dropped:** vetoing every frame on any hit (it failed the `test_core_merge`
  transient-ghost test: ghost 0.058 against 0.003 before); a one-quad dilation of the veto
  (−0.3 to −0.7 dB in static areas next to moving objects).
- **Measured alone** (old noise model) it gains only 0.06–0.36 dB in the motion part: with α
  overestimated 30–55× the z² threshold is almost never reached. It needs the noise model of
  G2. Static PSNR does not change by more than 0.07 dB.
- **Result with G2** (`adaptive`, motion part): chart 34.0–37.6 → 40.1–43.7 dB at ISO 100
  and 33.7–37.3 → 38.3–42.2 dB at ISO 1600; image scene 45.29 / 42.18 → 47.94 / 44.90 dB at
  ISO 100 (s1 / s2), 44.84 / 41.58 → 45.16 / 42.89 dB at ISO 1600. Ghosting on the chart at
  ISO 100: 0.0068–0.0097 → 0.0032–0.0048 (`reference` 0.0025–0.0035).
- **What remains.** `reference` still leads inside moving regions in all but one run: by
  up to 4.5 dB on the chart (level at 32 frames, scale 1, ISO 1600) and by 2.8–5.8 dB on the
  image scene. On the chart at 8 frames, ISO 100, `adaptive` is now 0.9 dB behind it (7.0
  before). The test only exists for the pixel-shift pattern;
  random handheld offsets give no same-site pairs.

### Whole matrix

Final against the old core with the same tool (`eval_*_oldcore.csv` against `eval_*.csv`):

- PSNR: no configuration of `adaptive` or `handheld` loses more than 0.3 dB in the whole
  image, the static part or the motion part, on the chart, the image scene or the handheld
  pattern. `fast` is bit-identical (its pixels and the `fast` emulator hashes did not change).
- Alignment RMS and max, centre and grid: unchanged in every run (largest increase 0.0000 px).
- MTF50: largest drop 0.002 (chart); 0.129 → 0.108 in the handheld ±24 px run, where
  `adaptive` alignment had already failed (20.8 px RMS, 11/16 frames).
- `adaptive` is now above `fast` on the static chart at ISO 1600 in 5 of 6 configurations
  (32 frames scale 1: 41.91 against 42.08 dB), and still 0.3–3.0 dB below it at ISO 100.

### Memory and emulator

- **Arena** (`ps_job_memory`, full Z 7II, 10^6 bytes): `adaptive` ×1 band 64 29.3 → 33.0 MB,
  band 8 9.3 → 11.5 MB; ×2 band 64 37.4 → 40.2 MB, band 8 10.7 → 12.8 MB. The test needs a
  second frame buffer for pairs that do not include the reference. `motion_pairs = 0`
  drops it (×1 band 8: 9.5 MB) and keeps only the tests against the reference: about the
  same result at 8 and 32 frames on the chart, weaker at 16 frames (chart 16 f s2 ISO 1600
  motion part 34.20 dB instead of 38.34; image s1 ISO 100 45.71 instead of 47.94). `fast`
  is unchanged. Full table in CAMERA_INTEGRATION.md.
- **Camera glue.** The arena ladder now runs twice: with pairs at bands 64/32/16/8, then
  without. Host harness: `adaptive` ×1 fits with pairs down to 13 MiB of free pool 0, without
  pairs at 12 MiB, and fails cleanly at 11 MiB (before the fixes it would still have fitted
  at 11 MiB). Camera and desktop output still identical on both NEFs.
- **Emulator** (`emu/run.sh`, QEMU cortex-a7): all hashes bit-identical to the host. Merge
  instructions `adaptive` 4 frames 119.6 → 120.2 M, 16 frames scale 2 797.2 → 872.4 M
  (+9 %, the motion test). `fast` 45.1 → 45.4 M and 506.2 → 509.1 M (its output hash is
  unchanged). Details in the tool README.
- **Core text** 39,935 → 43,717 bytes; still integer-only, no runtime division, no static
  mutable state (`check_core.sh` OK). `psa_noise_estimate` keeps two 64-entry int64 arrays
  on the stack: 1,176 B instead of 120 (`-fstack-usage`, Cortex-A9 flags), which makes the
  deepest camera call chain about 4.5 KB instead of 4.2 KB (CAMERA_INTEGRATION.md).

## Noise constant β

**Target.** After the gap fixes the noise model var(x) = α·x + β had a good α but a β 10–100
times too high (G2 above). β is the read-noise variance; it matters in dark areas, where it
is not small next to α·x.

**Optical black: not available.** The Z 7II raw is 8288 × 5520 with the active area at
left 16, top 8 (8256 × 5504), so there are 16 columns left and right and 8 rows top and
bottom outside it. On both CC0 NEFs (`Z72_0027.NEF`, lossless, and `Z72_0031.NEF`, packed,
ISO 100, MakerNote black 1008 on all four sites) these samples are illuminated image, not
optical black:

| margin (Z72_0027 / Z72_0031) | G1 mean (DN) | minimum (DN) | variance of the samples (DN²) |
|---|---|---|---|
| top 8 rows | 3801 / 5574 | 2545 / 3873 | 527,063 / 541,928 |
| left 16 columns | 2400 / 2427 | 1106 / 1103 | 1,642,404 / 1,745,352 |
| right 16 columns | 2191 / 2427 | 1100 / 1086 | 914,600 / 1,465,031 |
| bottom 8 rows | 1578 / 1576 | 1183 / 1184 | 16,610 / 14,631 |

Every margin sample is above the black level, the row and column means continue those of
the adjacent active rows and columns without a step, and the variance is scene variance, not
read noise. The NEF does not store masked pixels; the margin is just the part of the image
that the default crop drops. So read noise cannot be measured there, and the synthetic
generator was left as it is: it already renders the margin as scene (the chart's neutral
0.18 surround) with the same noise, which is what the real files show.

**Change (core, `psa_noise_dark_beta` in `ps_align.c`).** α stays the consensus value. β is
the 20th percentile (with the same bias correction, ×277/256, as the bins) of
var_k − α·mean_k over the darkest 1/256 of the usable 16×16-quad blocks of the reference
frame, at least 32 blocks, floor 0.25 DN². Texture only adds variance, so this is an upper
bound of β up to the estimator's noise; an error in α moves it so that the model stays right
at the darkest level the frame has. It replaces the intercept of the line. Integer only,
no division in the loop (one `ps_udiv32` for the quantile index), no new arena (it reuses the
block scratch of the noise pass), 8 more bytes of stack. The alignment weights keep their own
line (`align_noise`), so alignment is bit-identical.

Tried and dropped: the darkest 1/32 (at least 8 blocks), and capping β at the line's
intercept. On the synthetic scenes both gave about the same values, but on the real NEFs the
darkest 1/32 reaches 245 DN, where real shadows carry texture: β 89 and 116 DN² instead of
20 and 17 with 1/256. The cap kept the intercept where the line fell to its through-origin
fallback (β 0.25 on a dark-patch test with β = 100). Measured β against the truth of the
generator (truth: σ_r² + 1/12 of rounding; α 0.547 / 8.75 / 35):

| scene, ISO | β before (DN²) | β after (DN²) | truth (DN²) | model / truth at the darkest block, before → after |
|---|---|---|---|---|
| chart, 100 | 270.2 | 47.6 | 3.4 | 2.06 → 1.17 (x = 449 DN) |
| chart, 1600 | 1,407.6 | 0.25 (floor) | 16.3 | 1.46 → 1.10 |
| chart, 6400 | 5,878.6 | 0.25 (floor) | 36 | 1.54 → 1.16 (x = 439 DN) |
| image, 100 (static / motion) | 170.4 / 179.2 | 162.4 / 158.3 | 3.4 | 2.66 → 2.58 (x = 175 DN) |
| image, 1600 | 2,307 / 2,573 | 237 / 247 | 16.3 | 2.44 → 1.09 |
| image, 6400 | 7,148 / 11,073 | 392 / 541 | 36 | 2.10 → 1.02 |
| `test_core_align` dark patch (24 DN), α 0.5 | 126.8 | 5.5 | 9 | — |
| `test_core_align` dark patch (24 DN), α 8 | 0.25 (floor) | 100.4 | 100 | — |
| real `Z72_0027.NEF`, ISO 100 | 26.9 | 19.7 | unknown | — |
| real `Z72_0031.NEF`, ISO 100 | 108.3 | 16.8 | unknown | — |

The chart's darkest blocks are about 450 DN above black, where α·x is 250 times β at ISO 1600:
β is not resolvable there and falls to the floor, which is under 1 % of the variance at that
level. On the image scene at ISO 100 the darkest blocks hold the source NEF's own shadow
noise and texture, which the synthetic burst treats as static scene, so no single-frame
estimate can get near 3.4 there. On the real NEFs the flattest of the darkest blocks (about
100 DN, variance 40–45 DN² against α·x ≈ 42) suggest a read-noise variance of a few DN²; the
estimate of 17–20 is still above that. A real Z 7II read-noise calibration (dark frames per
ISO) has not been done. `test_core_align` has the dark-patch cases as a check (β must land in
3–20 and 40–220 DN²).

**Sensitivity.** Forcing the true β into the merge (desktop experiment, not kept) moved
`adaptive` by −0.22 to +0.22 dB on six representative runs, with the largest loss on the
image scene at scale 2, ISO 1600, motion part: the merge thresholds were tuned with the
inflated β. β matters little at these brightness levels; the change is about a correct model
in dark areas, not about PSNR.

**Acceptance (whole matrix, same 39 runs as sections 2–4, `fast`/`adaptive`/`handheld`,
`results/betafix_matrix.csv`).**
- PSNR: worst change −0.19 dB (image scene, 16 frames, scale 2, ISO 1600, motion part;
  static part of that run −0.11, whole image −0.17); every other run within −0.14 dB. Gains
  in the chart's motion part at ISO 1600: +0.04 to +0.24 dB in all six runs (+0.17 to +0.24
  at 4, 8 and 16 frames), with ghosting slightly lower. No configuration loses more than 0.3 dB in
  the whole image, the static part or the motion part.
- `fast`: bit-identical in every run (it does not use the noise model; emulator hashes
  unchanged).
- Alignment RMS and max, centre and grid: identical in every run.
- MTF50: largest drop 0.0014 (chart, 4 frames, scale 1, ISO 100, motion: 0.3886 → 0.3872);
  the others within ±0.0009.
- Full-size chart, 16 frames, scale 2, ISO 100 (`eval --full`, `adaptive` only): 52.164 →
  52.162 dB, PSNR-BL 51.843 → 51.841, MTF50 0.1952 and alignment unchanged; maximum RSS
  5.26 GB.
- `ctest` 14/14 (134 s, with the new dark-patch cases in `test_core_align`), 0 warnings on a
  clean rebuild, `check_core: OK (4 objects)`, core text 43,717 → 44,025 bytes.
- Emulator (`emu/run.sh`, QEMU cortex-a7 and vexpress-a9): all hashes bit-identical to the
  host. `fast` hashes unchanged; `adaptive` RGB 4 frames `a02db22ceae86801`, 16 frames scale 2
  `d89f48b94c048935` (masks and fields unchanged). Align instructions change by at most
  0.1 M (the dark-block selection), merge `adaptive` 120.2 → 120.3 M (4 frames) and 872.4 → 872.8 M (16 frames,
  scale 2) on cortex-a7.
- Camera glue harness (`COMPARE=1`, 4 frames, both NEFs): reader 0 mismatches, camera and
  desktop identical; `fast` unchanged, `adaptive` lossless `5dcf83c0cbd1e5ab`, packed
  `81e2a6a3301cc419`. Arena unchanged (adaptive ×1: 33.0 MB at band 64, 11.5 MB at band 8,
  9.5 MB without pairs); pool ladder the same (13 MiB → band 8 with pairs, 12 MiB → without
  pairs, 11 MiB → `MERGE_MEMORY_ERROR`).
- Module build (`extensions/build_modules.py --output`): OK, 701,884 bytes.
- The bench text report now prints the estimated α and β of the reference frame.

## Local motion compensation

**Target.** Inside moving regions `reference` led `adaptive` by up to 4.5 dB on the chart and
2.8–5.8 dB on the image scene with the pixel-shift pattern, and by 3.0–9.4 dB (chart) and
5.0–7.1 dB (image) with the handheld pattern, where the same-site test of G1 never applies.
This section finds what `reference` does differently and ports it to the core.

**What `reference` does differently.** Its robustness (`src/reference.c`, IPOL v1.2.2 style)
works on half-resolution guides (R, mean G, B per quad) like the core: 3×3 local means of the
reference and of the warped frame, Dodgson interpolation; d² with a shrinkage term
dp²·(dp²/(dp²+dt²))², dt² = 0.14·noise; s² = Σ max(var_ref, 0.835·noise) over the channels;
R = clamp(S·exp(−d²/s²) − 0.12, 0, 1) with S = 2 where the 3×3 tile flow spreads by more than
0.8 px and 12 elsewhere; a 5×5 raw px min filter; the other frames are dropped where the summed
R is below 8(N−1)/19, and the reference is then merged with an 8× wider kernel. The core uses
σ² = max(var_ref, var_warped) + noise/4.5 + unresolved detail, exp2, a 3×3 quad min filter and
a fallback threshold of (N−1)/4. The decisive difference is not in that list: `reference`
aligns every 16–32 px tile of every frame on its own (block matching plus ICA), so a moving
object is followed and merged, while the core field is global (affine plus a smooth residual on
a 512 px grid) and can only reject it. Measured on four runs (`results/motion_ablation.csv`):

| `reference` variant, motion part (dB) | chart, handheld ±3, 8 f, ISO 100 | image, handheld ±3, 8 f, ISO 100 | chart, pixel shift, 16 f s2, ISO 100 | image, pixel shift, 16 f s2, ISO 1600 |
|---|---|---|---|---|
| as is | 43.65 | 50.28 | 44.61 | 48.64 |
| S fixed at 12 (no flow switch) | 42.59 | 50.23 | 43.18 | 48.49 |
| no accumulated-robustness fallback | 43.23 | 50.38 | 43.97 | 48.63 |
| one global flow (median of the tile flows) | **35.29** | **44.86** | **35.64** | **44.81** |
| core `adaptive` before this change | 36.11 | 44.06 | 40.15 | 42.69 |

With a global flow `reference` falls to the core's level or below. The opposite experiment
agrees: the `reference` statistic ported into the core (desktop experiment, float, all parts:
shrinkage, s² floor, no warped variance or detail term, exp, ratio of sums) gained 0.9 dB on
average in the motion part of 16 runs but cost up to 13.8 dB in static aliased chart areas;
each part alone gained 0.0–1.2 dB and lost up to 13.8 dB static, or lost in motion (ratio of
sums −0.7 dB). The reference-style fallback gained 0.5 dB and lost 0.5 dB static; a stricter
test near rejected quads gained 0.2 dB and lost 1.3–1.6 dB static. None of them was kept. So
the part of `reference` that matters is its local alignment, and that is what was ported.

**Change (core, `ps_merge.c`, `mg_local`, robust modes only, both patterns).** For each
non-reference frame and each 16×16 raw px tile of the band (8×8 quads):
1. After the usual robustness pass, a tile is searched if its mean R (before the min filter) is
   below 250/255, and, for a frame that has a same-site partner (pixel-shift pattern), if the
   pair test of G1 found motion in it: with that pattern the field is exact elsewhere, and
   searching aliased static tiles cost up to 3 dB static.
2. Integer block search on the quad guide (R2, G2, B2, black-subtracted, bilinear between
   quads), SSD over the tile, on top of the field: ±24 raw px in 2 px steps on every other quad,
   then 1, ½ and ¼ px steps on all quads. Vertically the search only reaches the rows the
   frame buffer already holds for the band (about 6–8 rows beyond the field range); 26 more rows
   per buffer (+1.7 MB at full size with pairs) changed the motion part by −0.2 to +0.1 dB.
3. The offset is kept if it is not zero, halves the SSD of the field, and a neighbouring tile
   found the same offset within ¼ px. Single tiles were spurious matches on periodic or aliased
   texture (bars, zone plate): −0.5 dB static on the handheld chart without this rule.
4. If a tile moved, the frame is warped again with the tile offsets and tested again. In a
   moved tile the same-site veto is skipped (it saw the unmoved frame) and σ² is
   max(0.4·var_ref, 1.5·noise), without the warped variance and the detail term: the moved
   samples must agree with the reference, not just stay within its texture. The min filter,
   coverage and accumulation then use the moved positions.

Tried and dropped: a uniqueness test on the search (best below 60–85 % of the best offset
2 px away), which removed the good offsets on edges with an aperture problem (gain 1.2 →
0.1–0.3 dB); choosing per quad between field and offset (−1.3 to −7.8 dB: it kept the field
samples at object borders that the lenient test does not reject); a per-tile noise floor on the
SSD gain and propagation of neighbour offsets (no gain or worse at ISO 1600); acceptance at
30 % of the SSD (worse at ISO 1600); a stricter σ² (0.15×) or the same σ² without the 0.4
factor (−0.4 to −0.6 dB on the image scene at scale 2).

Integer only, no division, no new libc use; arena +10.6 to +18.3 KB (tile offsets and a
scratch byte per tile), no extra frame rows; stack `mg_band` 376 → 384 B, `ps_merge` 824 →
840 B, new leaf `mg_tcost` 160 B (deepest chain unchanged, the align path).

**Result, motion part of `adaptive` (`handheld` within 0.05 dB in the same runs), ISO 100/1600,
4/8/16/32 frames (scale 1 at 4/8, scale 2 at 16/32), before → after, with `reference` and
ghosting:**

| scene | pattern | frames, scale, ISO | adaptive motion part (dB) | reference | ghosting |
|---|---|---|---|---|---|
| chart | pixel shift | 4, s1, 100 | 42.26 → **43.02** | 42.68 | 0.0038 → 0.0032 |
| chart | pixel shift | 8, s1, 100 | 43.07 → **44.36** | 43.93 | 0.0034 → 0.0025 |
| chart | pixel shift | 16, s2, 100 | 40.15 → **40.84** | 44.61 | 0.0049 → 0.0041 |
| chart | pixel shift | 32, s2, 100 | 42.10 → **43.47** | 44.85 | 0.0040 → 0.0029 |
| chart | pixel shift | 4, s1, 1600 | 39.56 → **39.76** | 41.41 | 0.0059 → 0.0059 |
| chart | pixel shift | 8, s1, 1600 | 41.05 → **41.27** | 42.03 | 0.0050 → 0.0049 |
| chart | pixel shift | 16, s2, 1600 | 38.56 → **38.60** | 41.99 | 0.0065 → 0.0064 |
| chart | pixel shift | 32, s2, 1600 | 40.90 → **41.51** | 41.70 | 0.0054 → 0.0050 |
| chart | handheld ±3 | 4, s1, 100 | 34.28 → **35.66** | 41.90 | 0.0101 → 0.0084 |
| chart | handheld ±3 | 8, s1, 100 | 36.11 → **37.68** | 43.65 | 0.0080 → 0.0065 |
| chart | handheld ±3 | 16, s2, 100 | 35.09 → **36.62** | 44.51 | 0.0090 → 0.0071 |
| chart | handheld ±3 | 32, s2, 100 | 41.85 → **43.01** | 44.82 | 0.0042 → 0.0033 |
| chart | handheld ±3 | 4, s1, 1600 | 34.34 → **34.94** | 41.42 | 0.0108 → 0.0100 |
| chart | handheld ±3 | 8, s1, 1600 | 35.57 → **35.66** | 41.65 | 0.0091 → 0.0090 |
| chart | handheld ±3 | 16, s2, 1600 | 34.43 → **34.85** | 41.82 | 0.0104 → 0.0098 |
| chart | handheld ±3 | 32, s2, 1600 | 36.51 → **37.57** | 41.55 | 0.0083 → 0.0073 |
| image | pixel shift | 4, s1, 100 | 45.70 → 45.76 | 48.86 | 0.0021 → 0.0021 |
| image | pixel shift | 8, s1, 100 | 47.09 → 46.97 | 50.76 | 0.0018 → 0.0019 |
| image | pixel shift | 16, s2, 100 | 44.90 → 44.77 | 49.74 | 0.0023 → 0.0024 |
| image | pixel shift | 32, s2, 100 | 46.38 → 46.34 | 50.17 | 0.0020 → 0.0020 |
| image | pixel shift | 4, s1, 1600 | 42.02 → 42.02 | 47.18 | 0.0045 → 0.0045 |
| image | pixel shift | 8, s1, 1600 | 43.81 → 43.80 | 48.59 | 0.0036 → 0.0036 |
| image | pixel shift | 16, s2, 1600 | 42.69 → 42.68 | 48.64 | 0.0042 → 0.0041 |
| image | pixel shift | 32, s2, 1600 | 43.73 → 43.74 | 48.84 | 0.0038 → 0.0037 |
| image | handheld ±3 | 4, s1, 100 | 41.97 → 42.11 | 48.63 | 0.0040 → 0.0039 |
| image | handheld ±3 | 8, s1, 100 | 44.06 → 44.28 | 50.28 | 0.0034 → 0.0033 |
| image | handheld ±3 | 16, s2, 100 | 42.74 → 42.70 | 49.87 | 0.0039 → 0.0037 |
| image | handheld ±3 | 32, s2, 100 | 45.22 → 45.21 | 50.21 | 0.0025 → 0.0025 |
| image | handheld ±3 | 4, s1, 1600 | 41.79 → 41.90 | 47.02 | 0.0044 → 0.0044 |
| image | handheld ±3 | 8, s1, 1600 | 43.14 → 43.35 | 48.50 | 0.0037 → 0.0037 |
| image | handheld ±3 | 16, s2, 1600 | 42.88 → 42.68 | 48.74 | 0.0041 → 0.0041 |
| image | handheld ±3 | 32, s2, 1600 | 43.74 → 43.73 | 48.88 | 0.0037 → 0.0037 |

- **Chart:** +0.04 to +1.87 dB in the motion part with the pixel-shift pattern and +0.09 to
  +1.57 dB with the handheld pattern, ghosting down by up to 28 %. With the pixel-shift pattern
  at ISO 100 `adaptive` now beats `reference` in the motion part at 4, 8 and 32 frames, scale 1
  (and at 32 frames, scale 1, ISO 1600); the largest remaining gap with that pattern is 3.8 dB
  (16 frames, scale 2, ISO 100). With the handheld pattern the gap is still 1.8–7.9 dB (it was
  3.0–9.4).
- **Image scene: no gain** (−0.20 to +0.21 dB, ghosting unchanged). The gap to `reference`
  stays 2.9–6.0 dB (pixel shift) and 5.0–7.2 dB (handheld). What the crops showed: before the
  change most of the error is a ghost of the person's and the car's outline (frames whose
  object sits 1–7 px away pass the 3×3-mean test where the object edge meets a low-contrast
  background); `reference` has none. Earlier variants that moved more tiles did remove part of
  that ghost (up to +1.2 dB on one run) but left blocky window-edge artefacts on the car, with
  the tile offsets of the bilinear quad guide, and lost up to 7.8 dB elsewhere; the kept rules
  move few tiles on this scene. Why the moved car tiles carry those artefacts was not settled; a
  finer search (1/8 px) changed nothing. `reference` aligns at full resolution with sub-pixel
  ICA per tile.
- Read the gains as the chart's: its moving objects (car, person) are rigid translations,
  exactly what a tile offset models.

**Acceptance (the 39 runs of sections 2–4, `adaptive` and `handheld`, plus the 20 extra motion
runs above, `results/motion_local_matrix.csv`).**
- PSNR: worst change −0.20 dB (image, handheld ±3, 16 frames, scale 2, ISO 1600, motion part;
  whole image −0.14), static parts within −0.07 dB, every other run within −0.14 dB. Every
  static run of section 2 and 3 is bit-identical in PSNR (the pixel-shift pattern searches only
  where the pair test fired); handheld-pattern static runs within ±0.12 dB (the ±24 px failure
  case +0.12). No configuration loses more than 0.3 dB in the whole image, the static part or
  the motion part. `fast` is not affected (not a robust mode).
- Alignment RMS and max, centre and grid: identical in every run (pass 1 is unchanged).
- MTF50: no drop in any run (largest change +0.001).
- Rejected candidates before this one, on the same matrix: without the neighbour test
  (−0.5 dB static, handheld chart, 32 frames), without the pixel-shift gate (−3.1 dB static,
  chart 8 frames), with the lenient σ² in moved tiles (−0.4 dB motion part, image scale 2).
- `ctest` 14/14 (115 s), 0 warnings on a clean rebuild, `check_core: OK (4 objects)`, core text
  44,025 → 46,407 bytes.
- Emulator (`emu/run.sh`, cortex-a7 and vexpress-a9): all hashes bit-identical to the host and
  unchanged (the emulator burst is static, so no tile moves there; the moved-tile path is
  checked host-side only, by `ctest` and this matrix). Merge `adaptive` 120.3 → 120.6 M
  instructions (4 frames) and 872.8 → 867.3 M (16 frames, scale 2) on cortex-a7; arena need of
  the emulator job +704 to +832 bytes.
- Camera glue harness (`COMPARE=1`, 4 frames, both NEFs): reader 0 mismatches, camera and
  desktop identical, hashes unchanged (identical frames: no motion); arena adaptive ×1
  33,032,320 → 33,050,624 bytes at band 64; pool ladder unchanged (13 MiB → band 8 with pairs,
  11.5 MB; 12 MiB → band 8 without pairs; 11 MiB → `MERGE_MEMORY_ERROR`).
- Module build (`extensions/build_modules.py --output`): OK, 701,884 → 704,252 bytes, BSS
  unchanged.

**Cost.** A searched tile costs about 10,000 bilinear quad samples for the coarse step and
1,600 for the refinement. On the small evals 0 % (pixel-shift static), 3–5 % (handheld static)
and up to 10 % (handheld, image, ISO 1600, motion) of the tile visits were searched. Desktop
merge time of `adaptive` went up by a median 1.5× (static runs) and 2.0× (motion runs), from
0.6× to 7.8× in single runs, measured on a machine with a load average of 20–60 from other
jobs, so these ratios are rough. The camera cost was not measured: the emulator burst has no
moving tile.

## Held-out validation

**Why.** The thresholds of the gap fixes (G1, G2), of the β fit and of the local motion search
were tuned on seed 1 of two scenes, the chart and `Z72_0031.NEF`, and scored on the same runs.
This section checks them on data they were not tuned on, with the same core code.

**Matrix (desktop, `eval --small`, 240 runs).**
- Seeds 2–6 are held out; seed 1 is run too, for comparison with the tables above. The seed
  sets the noise, the IBIS jitter (pixel shift) or the random offsets (handheld pattern), the
  chart's random patches and the motion objects.
- Scenes: the chart; `Z72_0031.NEF` (the tuning image, new seeds); `Z72_0027.NEF`, the other
  CC0 NEF, as a held-out image scene (same crop rule, 2000×1312 active; it was never used for
  tuning).
- 8 frames (scale 1) and 16 frames (scale 2), ISO 100 and 1600, motion on and off.
- Pixel-shift pattern on all three scenes; handheld pattern (±3 px) on the chart and
  `Z72_0027`.
- Modes `fast`, `adaptive`, `handheld`, `reference`.
- Each new feature switched off in turn, in the same process on the same burst (a desktop-only
  build with a runtime switch in a copy of the core, not kept): the local motion search; the dark-block β (β back to the line intercept); the G1 same-site veto
  (no same-site partners, with the local search also off, since its gate uses them); the G2
  noise floor of D_tr. "Gain of a feature" below is the PSNR with it minus the PSNR without it,
  paired by seed. G2's consensus noise line and flat-area kernel were not switched off.

At seed 1 the build without the local search reproduces the "before" values of
[Local motion compensation](#local-motion-compensation)
(motion part: chart pixel shift 43.07, 41.05 and 40.15 dB at 8 f ISO 100, 8 f ISO 1600 and
16 f ISO 100; `Z72_0031` 44.90 and 43.81 dB; handheld chart 8 f 36.11 dB), and the current
build reproduces the "after" values (44.36, 40.84, 44.77 dB).

All values are in `results/heldout_runs.csv` (one row per run and mode or variant),
`results/heldout_summary.csv` (mean, sd, min, max over seeds 2–6 and the seed-1 value, per
configuration, mode and metric) and `results/heldout_ablation.csv` (the same for the gain of
each feature).

### Spread and seed 1

PSNR in dB, mean ± sd over seeds 2–6, with seed 1 in brackets. Pixel-shift pattern, static
runs, whole image:

| scene | frames, scale, ISO | fast | adaptive | handheld | reference |
|---|---|---|---|---|---|
| chart | 8, s1, 100 | 53.41 ± 0.62 (54.62) | 50.88 ± 0.34 (51.64) | 50.88 ± 0.34 (51.64) | 33.82 ± 0.16 (33.87) |
| chart | 8, s1, 1600 | 44.02 ± 0.08 (44.13) | 45.36 ± 0.10 (45.58) | 45.36 ± 0.10 (45.58) | 34.30 ± 0.21 (34.40) |
| chart | 16, s2, 100 | 50.55 ± 0.44 (50.77) | 50.04 ± 0.39 (50.30) | 50.05 ± 0.39 (50.30) | 34.49 ± 0.04 (34.53) |
| chart | 16, s2, 1600 | 41.12 ± 0.05 (41.12) | 43.52 ± 0.09 (43.62) | 43.52 ± 0.09 (43.62) | 35.16 ± 0.02 (35.19) |
| image 0027 | 8, s1, 100 | 59.16 ± 0.01 (59.17) | 63.27 ± 0.03 (63.27) | 63.27 ± 0.03 (63.27) | 61.87 ± 0.03 (61.91) |
| image 0027 | 8, s1, 1600 | 47.16 ± 0.00 (47.16) | 52.95 ± 0.02 (52.91) | 52.95 ± 0.02 (52.91) | 54.11 ± 0.01 (54.12) |
| image 0027 | 16, s2, 100 | 56.26 ± 0.01 (56.26) | 62.85 ± 0.03 (62.84) | 62.85 ± 0.03 (62.84) | 62.30 ± 0.03 (62.33) |
| image 0027 | 16, s2, 1600 | 44.27 ± 0.01 (44.28) | 54.24 ± 0.03 (54.19) | 54.24 ± 0.03 (54.19) | 55.68 ± 0.00 (55.67) |
| image 0031 | 8, s1, 100 | 58.48 ± 0.01 (58.49) | 62.73 ± 0.02 (62.74) | 62.73 ± 0.02 (62.74) | 61.40 ± 0.02 (61.43) |
| image 0031 | 8, s1, 1600 | 46.48 ± 0.01 (46.47) | 52.37 ± 0.03 (52.31) | 52.37 ± 0.03 (52.31) | 53.61 ± 0.01 (53.62) |
| image 0031 | 16, s2, 100 | 55.58 ± 0.01 (55.58) | 62.47 ± 0.04 (62.46) | 62.47 ± 0.04 (62.46) | 61.85 ± 0.02 (61.87) |
| image 0031 | 16, s2, 1600 | 43.57 ± 0.01 (43.57) | 53.73 ± 0.05 (53.66) | 53.73 ± 0.05 (53.66) | 55.26 ± 0.01 (55.26) |

Pixel-shift pattern, motion runs, motion part:

| scene | frames, scale, ISO | fast | adaptive | handheld | reference |
|---|---|---|---|---|---|
| chart | 8, s1, 100 | 33.30 ± 0.03 (33.32) | 43.90 ± 0.62 (44.36) | 43.90 ± 0.62 (44.36) | 43.90 ± 0.27 (43.93) |
| chart | 8, s1, 1600 | 33.15 ± 0.03 (33.15) | 41.36 ± 0.09 (41.27) | 41.36 ± 0.09 (41.27) | 42.07 ± 0.08 (42.03) |
| chart | 16, s2, 100 | 30.10 ± 0.01 (30.11) | 39.30 ± 0.76 (40.84) | 39.73 ± 0.78 (40.84) | 44.63 ± 0.12 (44.61) |
| chart | 16, s2, 1600 | 29.95 ± 0.01 (29.96) | 38.55 ± 0.79 (38.60) | 38.55 ± 0.80 (38.60) | 41.96 ± 0.05 (41.99) |
| image 0027 | 8, s1, 100 | 36.86 ± 0.01 (36.87) | 46.91 ± 0.10 (46.97) | 46.91 ± 0.10 (46.97) | 50.83 ± 0.03 (50.76) |
| image 0027 | 8, s1, 1600 | 36.70 ± 0.04 (36.73) | 43.93 ± 0.07 (43.85) | 43.93 ± 0.07 (43.85) | 48.58 ± 0.08 (48.60) |
| image 0027 | 16, s2, 100 | 32.37 ± 0.01 (32.39) | 44.62 ± 0.19 (44.99) | 44.66 ± 0.19 (44.94) | 49.73 ± 0.02 (49.74) |
| image 0027 | 16, s2, 1600 | 32.29 ± 0.01 (32.28) | 42.90 ± 0.07 (42.77) | 42.90 ± 0.06 (42.77) | 48.59 ± 0.04 (48.65) |
| image 0031 | 8, s1, 100 | 36.87 ± 0.01 (36.88) | 46.93 ± 0.10 (46.97) | 46.93 ± 0.10 (46.97) | 50.84 ± 0.02 (50.76) |
| image 0031 | 8, s1, 1600 | 36.72 ± 0.03 (36.78) | 43.92 ± 0.08 (43.80) | 43.92 ± 0.08 (43.80) | 48.55 ± 0.09 (48.59) |
| image 0031 | 16, s2, 100 | 32.39 ± 0.00 (32.39) | 44.57 ± 0.20 (44.77) | 44.57 ± 0.23 (44.75) | 49.74 ± 0.02 (49.74) |
| image 0031 | 16, s2, 1600 | 32.30 ± 0.02 (32.30) | 42.82 ± 0.13 (42.68) | 42.82 ± 0.13 (42.68) | 48.57 ± 0.04 (48.64) |

Handheld pattern (±3 px), static runs, whole image:

| scene | frames, scale, ISO | fast | adaptive | handheld | reference |
|---|---|---|---|---|---|
| chart | 8, s1, 100 | 39.32 ± 2.57 (39.31) | 39.16 ± 2.41 (39.16) | 39.16 ± 2.41 (39.16) | 33.77 ± 0.12 (33.67) |
| chart | 8, s1, 1600 | 38.05 ± 1.70 (38.22) | 38.34 ± 1.92 (38.51) | 38.35 ± 1.91 (38.51) | 34.29 ± 0.20 (34.07) |
| chart | 16, s2, 100 | 39.54 ± 1.34 (39.78) | 39.38 ± 1.13 (39.51) | 39.38 ± 1.10 (39.51) | 34.27 ± 0.09 (34.21) |
| chart | 16, s2, 1600 | 37.92 ± 0.97 (38.19) | 38.55 ± 0.94 (38.68) | 38.56 ± 0.92 (38.69) | 34.85 ± 0.10 (34.78) |
| image 0027 | 8, s1, 100 | 57.77 ± 0.31 (58.05) | 60.45 ± 0.93 (60.76) | 60.45 ± 0.93 (60.76) | 59.85 ± 0.66 (59.95) |
| image 0027 | 8, s1, 1600 | 47.12 ± 0.56 (47.22) | 52.73 ± 0.09 (52.81) | 52.73 ± 0.09 (52.81) | 53.83 ± 0.07 (53.89) |
| image 0027 | 16, s2, 100 | 56.84 ± 0.14 (57.10) | 60.95 ± 0.40 (61.03) | 60.95 ± 0.40 (61.03) | 61.08 ± 0.45 (61.24) |
| image 0027 | 16, s2, 1600 | 45.91 ± 0.29 (45.95) | 54.30 ± 0.04 (54.29) | 54.30 ± 0.04 (54.29) | 55.51 ± 0.07 (55.56) |

Handheld pattern, motion runs, motion part:

| scene | frames, scale, ISO | fast | adaptive | handheld | reference |
|---|---|---|---|---|---|
| chart | 8, s1, 100 | 32.52 ± 0.52 (33.06) | 38.12 ± 2.52 (37.68) | 38.14 ± 2.49 (37.83) | 43.76 ± 0.17 (43.65) |
| chart | 8, s1, 1600 | 32.40 ± 0.53 (32.93) | 36.91 ± 2.15 (35.66) | 36.88 ± 2.14 (35.66) | 41.98 ± 0.24 (41.65) |
| chart | 16, s2, 100 | 30.83 ± 0.33 (30.82) | 37.99 ± 2.23 (36.62) | 38.06 ± 2.11 (36.84) | 44.16 ± 0.29 (44.51) |
| chart | 16, s2, 1600 | 30.73 ± 0.38 (30.71) | 36.20 ± 2.36 (34.85) | 36.24 ± 2.38 (34.90) | 41.89 ± 0.13 (41.82) |
| image 0027 | 8, s1, 100 | 36.62 ± 0.51 (36.70) | 43.87 ± 1.26 (42.92) | 43.89 ± 1.31 (43.57) | 50.04 ± 0.24 (50.26) |
| image 0027 | 8, s1, 1600 | 36.58 ± 0.44 (36.62) | 43.14 ± 0.30 (43.52) | 43.14 ± 0.30 (43.52) | 48.41 ± 0.11 (48.53) |
| image 0027 | 16, s2, 100 | 33.16 ± 0.26 (33.01) | 43.61 ± 0.89 (42.67) | 43.61 ± 0.86 (42.62) | 49.96 ± 0.15 (49.85) |
| image 0027 | 16, s2, 1600 | 33.09 ± 0.29 (32.94) | 42.93 ± 0.16 (42.80) | 42.93 ± 0.16 (42.81) | 48.71 ± 0.06 (48.75) |

- **Image scenes:** the seed barely matters (sd 0.00–0.05 dB static, 0.07–0.23 dB in the motion
  part with the pixel-shift pattern). Seed 1 is representative there. The held-out scene
  `Z72_0027` behaves like the tuning scene: same order of modes, and every gap between
  modes (`adaptive` minus `fast` or `reference`, static and motion part) within 0.3 dB of the
  same gap on `Z72_0031`.
- **Chart, pixel shift:** seed 1 is optimistic. Static at ISO 100 it is 1.2 dB (`fast`) and
  0.8 dB (`adaptive`) above the held-out mean at 8 frames, about 2 sd. In the motion part at
  16 frames, ISO 100, `adaptive` scores 40.84 dB at seed 1 against 39.30 ± 0.76 held out.
- **Handheld pattern:** the spread is large: sd 0.9–2.6 dB on the chart and up to 1.3 dB in the
  motion part of the image, because the random offsets change from seed to seed. Seed 1
  understates `adaptive` in the motion part of the chart by 0.4–1.4 dB.
- Alignment and MTF50 hold: core grid RMS 0.028–0.048 px (`adaptive`) and 0.005–0.016 px
  (`fast`) on every static chart run; MTF50 on the pixel-shift chart 0.383–0.386 at scale 1 (truth
  0.394) and 0.194–0.195 at scale 2 (truth 0.198) for `fast` and `adaptive`, `reference`
  0.169–0.178 at scale 2. With the handheld pattern MTF50 is lower and seed-dependent for the
  core modes (0.33–0.36 at scale 1, sd 0.010, `reference` 0.38–0.39; 0.18 at scale 2 against
  `reference` 0.17), which section 4 did not report.
- On the image scenes with motion, the `adaptive` field's grid maximum error is 0.24–1.17 px
  (RMS 0.06–0.17 px), seed 1 included: the moving objects pull nodes. This is pass 1, not
  changed by any of the later changes.
- `fast` used 15 of 16 frames in 3 of the 24 handheld-pattern `Z72_0027` runs at 16 frames
  (static, seeds 3 and 4: an offset beyond its ±2 quad px search). Every other run of every
  mode used all frames.

### Does the ranking hold

Counts are held-out seeds out of 5.
- `adaptive` above `fast`, static: on every image run (5/5, +1.8 to +10.2 dB), and on the
  chart at ISO 1600 (5/5, +1.3 to +2.6 dB pixel shift, +0.3 to +0.6 dB handheld pattern).
  `fast` above `adaptive` on the chart at ISO 100 (5/5 pixel shift: 2.5 dB at 8 frames,
  0.5–0.7 dB at 16; handheld pattern 0.2–0.3 dB on average, 3 to 5 seeds of 5). As claimed.
- `adaptive` above `fast` in the motion part: every run (+4.5 to +12.3 dB). As claimed.
- `reference` above `adaptive` in the motion part: every held-out run except one
  configuration (pixel-shift chart, 8 frames, ISO 100: a tie, 43.90 against 43.90 dB, 3 of 5
  seeds for `adaptive`). At seed 1 `adaptive` with the local search beat `reference` there
  (44.36 against 43.93); held out it is level, not ahead. The gap elsewhere: 0.7 dB
  (chart 8 frames ISO 1600), 3.4–5.3 dB (chart 16 frames), 3.9–5.8 dB (images, pixel shift),
  5.1–6.4 dB (handheld pattern).
- `reference` above `adaptive` static at ISO 1600 on the images (5/5, 1.1–1.8 dB), below it at
  ISO 100 (static +0.6 to +2.9 dB for `adaptive`, except handheld pattern, 16 frames,
  `Z72_0027`: −0.13 dB, 0/5). `reference` stays far below on the chart (33–35 dB). As claimed,
  with that one exception.
- `handheld` equals `adaptive` on the pixel-shift pattern within 0.08 dB in every run except
  the 16-frame ISO 100 motion runs: on the chart it scores 39.73 against 39.30 dB in the motion
  part (+1.4 and +0.7 dB at seeds 2 and 3, otherwise within 0.03 dB), on `Z72_0027` up to
  +0.16 dB. Its wider search gives a slightly different field on moving content. "Within
  0.05 dB" is true at seed 1, not at every seed.

### Does each change hold

Gain of each feature in the motion part (dB), mean ± sd [min, max] over seeds 2–6, seed 1 in
brackets; `adaptive`:

| pattern, scene | frames, ISO | G1 veto | G2 D_tr floor | β fit | local search |
|---|---|---|---|---|---|
| pixel shift, chart | 8, 100 | +6.44 ± 0.88 [+5.10, +7.17] (+7.04) | +0.00 ± 0.00 [+0.00, +0.00] (+0.00) | +0.00 ± 0.02 [-0.01, +0.03] (+0.03) | +1.44 ± 0.33 [+1.21, +2.03] (+1.29) |
| pixel shift, chart | 8, 1600 | +5.28 ± 0.14 [+5.10, +5.47] (+5.16) | +0.09 ± 0.01 [+0.08, +0.10] (+0.10) | +0.32 ± 0.08 [+0.23, +0.44] (+0.16) | +0.24 ± 0.04 [+0.18, +0.28] (+0.23) |
| pixel shift, chart | 16, 100 | +5.41 ± 0.92 [+4.16, +6.23] (+6.21) | -0.00 ± 0.00 [-0.00, +0.00] (+0.00) | +0.03 ± 0.02 [+0.00, +0.05] (+0.03) | +0.12 ± 0.56 [-0.48, +0.90] (+0.69) |
| pixel shift, chart | 16, 1600 | +4.95 ± 0.83 [+3.81, +5.75] (+4.75) | +0.16 ± 0.02 [+0.13, +0.19] (+0.17) | +0.33 ± 0.17 [+0.16, +0.60] (+0.11) | -0.05 ± 0.18 [-0.33, +0.17] (+0.04) |
| pixel shift, image 0027 | 8, 100 | +3.98 ± 0.06 [+3.92, +4.08] (+4.01) | +0.00 ± 0.00 [+0.00, +0.00] (+0.00) | +0.00 ± 0.01 [-0.01, +0.01] (+0.03) | -0.10 ± 0.05 [-0.16, -0.03] (-0.05) |
| pixel shift, image 0027 | 8, 1600 | +0.85 ± 0.05 [+0.79, +0.92] (+0.80) | +0.38 ± 0.02 [+0.35, +0.40] (+0.38) | +0.08 ± 0.06 [+0.03, +0.17] (+0.17) | +0.01 ± 0.03 [-0.02, +0.04] (-0.01) |
| pixel shift, image 0027 | 16, 100 | +2.49 ± 0.14 [+2.32, +2.71] (+2.79) | -0.00 ± 0.00 [-0.00, +0.00] (+0.00) | -0.00 ± 0.00 [-0.00, +0.00] (+0.01) | -0.28 ± 0.10 [-0.38, -0.14] (-0.15) |
| pixel shift, image 0027 | 16, 1600 | +0.13 ± 0.01 [+0.12, +0.14] (+0.13) | +0.92 ± 0.05 [+0.87, +1.00] (+0.85) | -0.11 ± 0.03 [-0.15, -0.08] (-0.12) | -0.06 ± 0.04 [-0.11, -0.01] (+0.00) |
| pixel shift, image 0031 | 8, 100 | +3.86 ± 0.07 [+3.75, +3.94] (+3.78) | +0.00 ± 0.00 [+0.00, +0.00] (+0.00) | -0.00 ± 0.01 [-0.01, +0.01] (-0.00) | -0.18 ± 0.03 [-0.21, -0.13] (-0.12) |
| pixel shift, image 0031 | 8, 1600 | +0.86 ± 0.06 [+0.81, +0.94] (+0.82) | +0.35 ± 0.04 [+0.28, +0.39] (+0.39) | +0.16 ± 0.17 [+0.02, +0.44] (+0.23) | +0.03 ± 0.03 [-0.00, +0.07] (-0.00) |
| pixel shift, image 0031 | 16, 100 | +2.24 ± 0.22 [+1.98, +2.49] (+2.38) | +0.00 ± 0.00 [+0.00, +0.00] (+0.00) | -0.00 ± 0.00 [-0.01, +0.00] (+0.00) | -0.24 ± 0.12 [-0.43, -0.14] (-0.14) |
| pixel shift, image 0031 | 16, 1600 | +0.14 ± 0.02 [+0.12, +0.18] (+0.12) | +0.86 ± 0.16 [+0.60, +1.02] (+0.84) | -0.09 ± 0.04 [-0.15, -0.04] (-0.13) | -0.02 ± 0.05 [-0.09, +0.04] (-0.01) |
| handheld ±3, chart | 8, 100 | +1.67 ± 3.08 [-1.10, +6.95] (+0.39) | +0.00 ± 0.00 [-0.00, +0.00] (+0.00) | -0.00 ± 0.01 [-0.01, +0.00] (-0.01) | +1.57 ± 0.88 [+0.22, +2.46] (+1.57) |
| handheld ±3, chart | 8, 1600 | +1.17 ± 2.30 [+0.03, +5.28] (+0.00) | +0.09 ± 0.02 [+0.08, +0.13] (+0.12) | -0.06 ± 0.11 [-0.17, +0.12] (-0.00) | +0.97 ± 0.83 [-0.07, +2.09] (+0.09) |
| handheld ±3, chart | 16, 100 | +2.24 ± 2.01 [+1.23, +5.83] (+0.65) | +0.00 ± 0.00 [+0.00, +0.00] (+0.00) | +0.01 ± 0.01 [-0.01, +0.02] (-0.01) | +1.35 ± 0.57 [+0.52, +1.96] (+1.52) |
| handheld ±3, chart | 16, 1600 | +1.54 ± 1.92 [+0.10, +4.90] (+0.25) | +0.13 ± 0.04 [+0.08, +0.18] (+0.23) | -0.06 ± 0.03 [-0.11, -0.03] (-0.06) | +0.38 ± 0.17 [+0.12, +0.59] (+0.42) |
| handheld ±3, image 0027 | 8, 100 | +1.27 ± 1.04 [+0.34, +3.03] (+0.28) | +0.00 ± 0.00 [+0.00, +0.00] (+0.00) | +0.01 ± 0.01 [-0.01, +0.02] (+0.03) | +0.12 ± 0.18 [-0.15, +0.32] (-0.21) |
| handheld ±3, image 0027 | 8, 1600 | +0.14 ± 0.15 [-0.00, +0.32] (+0.29) | +0.46 ± 0.15 [+0.27, +0.63] (+0.31) | -0.05 ± 0.09 [-0.14, +0.11] (+0.01) | +0.15 ± 0.08 [+0.04, +0.27] (+0.04) |
| handheld ±3, image 0027 | 16, 100 | +0.80 ± 0.68 [+0.10, +1.84] (+0.41) | -0.01 ± 0.02 [-0.03, +0.00] (+0.00) | +0.01 ± 0.02 [-0.00, +0.05] (+0.01) | +0.06 ± 0.18 [-0.15, +0.31] (-0.15) |
| handheld ±3, image 0027 | 16, 1600 | +0.09 ± 0.07 [+0.04, +0.21] (+0.07) | +0.80 ± 0.09 [+0.74, +0.95] (+0.81) | -0.07 ± 0.09 [-0.14, +0.08] (-0.23) | -0.11 ± 0.05 [-0.19, -0.06] (-0.16) |

Static runs (motion off), whole image, `adaptive`:
- G1 veto: 0.00 on the pixel-shift pattern (no motion, no hit); −0.09 to 0.00 dB on the
  handheld chart.
- G2 D_tr floor: +0.02 dB (chart ISO 100), +0.29 to +0.34 dB (images ISO 100), +1.7 to +2.5 dB
  (chart ISO 1600), +5.6 to +10.0 dB (images ISO 1600), never negative in PSNR. Its only cost is
  MTF50 on the chart at 8 frames: worst seed −0.003 (mean −0.001 to +0.001).
- β fit: −0.10 to +0.10 dB on every run; at ISO 1600 on the images it costs 0.01–0.06 dB on
  average.
- Local search: 0.00 on the pixel-shift pattern (static: the pair test never fires), −0.04 to
  0.00 dB on the handheld pattern.

Reading:
- **G1 (same-site veto) holds** on held-out seeds and on the held-out scene: +5.3 to +6.4 dB on
  the chart, +2.2 to +4.0 dB on the images at ISO 100, +0.1 to +0.9 dB at ISO 1600, at a static
  cost of at most 0.06 dB. With the handheld pattern, where it was said not to apply, random
  offsets do give same-site pairs now and then: +0.1 to +2.2 dB on average, but per seed from
  −1.1 to +7.0 dB on the chart at 8 frames, ISO 100. One held-out seed loses 1.1 dB in the motion
  part (0.34 dB on the whole image) there; this is the largest loss of any change in this
  matrix.
- **G2 (D_tr noise floor) holds**: the large ISO 1600 gains reproduce on the new seeds and the
  new scene to within 0.25 dB of seed 1.
- **β fit holds**: average losses of at most 0.12 dB, average gains up to 0.33 dB; the gain in the chart's motion part at
  ISO 1600 is larger held out (+0.32/+0.33 dB) than at seed 1 (+0.16/+0.11). Worst single run:
  `Z72_0031`, 16 frames, ISO 1600, motion, seed 5, static part −0.38 dB (that seed's static part
  is 0.9 dB below the others with or without the β fit); mean −0.12 dB.
- **Local motion search: partly holds.**
  - Chart, 8 frames: the gain reproduces (+1.44 ± 0.33 dB at ISO 100, +0.24 at ISO 1600,
    pixel shift; +1.57 and +0.97 handheld pattern). Ghosting falls by 25–30 % at ISO 100 and
    2–3 % at ISO 1600 with the pixel-shift pattern, by up to 30 % with the handheld pattern
    (one seed +0.5 %).
  - Chart, 16 frames, scale 2, pixel shift: the +0.69 dB claimed at seed 1 is +0.12 ± 0.56 held
    out, from −0.48 to +0.90 per seed; at ISO 1600 −0.05 ± 0.18 (worst −0.33). At ISO 100
    ghosting still falls by 6–17 % in every seed, also where PSNR falls: the moved tiles remove
    the ghost but add other error.
  - Handheld pattern: positive on average in every chart configuration (+0.38 to +1.57 dB) and
    on `Z72_0027` except at 16 frames, ISO 1600 (−0.11 dB).
  - **Where it hurts: image scenes, pixel-shift pattern, ISO 100, motion part:** −0.10 and
    −0.18 dB at 8 frames, −0.28 and −0.24 dB at 16 frames (`Z72_0027` and `Z72_0031`), every
    one of the 20 held-out runs negative, worst −0.43 dB; ghosting up 3–9 % in every run. Seed 1
    showed −0.05 to −0.15 dB, so the tuning run understated it. The whole-image loss is
    −0.09 to −0.26 dB on average, worst −0.40 dB. Under the 0.3 dB rule on the mean, this passes;
    on single held-out seeds it fails (three configurations with a seed below −0.3 dB:
    pixel-shift chart 16 frames at ISO 100 and 1600, both images 16 frames ISO 100).
  - At seed 1 the image scene gained nothing; held out it loses a little, consistently. On these scenes the moving objects are partly non-rigid and partly on
    low-contrast background, and the moved tiles add more error than the ghost they remove.

**Not a core defect.** Every number above is a tuning outcome, not a bug: no run fails, the
core robust modes use every frame in every run, and the builds with and without the local
search reproduce the seed-1 before/after values exactly. The one systematic weakness is the local search on the image scenes at ISO 100 with
the pixel-shift pattern. Possible follow-ups, not tried: accept a moved tile only when the
re-test also lowers the rejected fraction, or require the SSD gain to exceed the noise level by
a margin that scales with ISO. Any such change has to be tuned on some seeds and checked on
others, with this matrix.

Run time of the matrix: about 50 minutes for the 240 runs on the M1 (two runs at a time).

## Local motion search made opt-in

**Why.** The held-out check above: the search gains on the synthetic chart at 8 frames only,
does not hold at 16 frames (+0.12 ± 0.56 dB at ISO 100, −0.05 ± 0.18 at ISO 1600, worst seed
−0.48 dB), and costs 0.10–0.43 dB in the motion part of every one of the 20 held-out
image-scene runs with the pixel-shift pattern at ISO 100, with ghosting up 3–9 %. It also
makes the merge slower (below). A default that loses on the scene closest to a real photo is
the wrong default.

**Change.**
- `ps_params.local_motion` (`ps_core.h`), u8, default 0 from `ps_params_default` (which zeroes
  the struct). It sits in the byte of padding after `motion_pairs`: `sizeof(ps_params)` stays
  64 and no other field moves (checked with `_Static_assert` on the host and on
  `arm-none-eabi` cortex-a9).
- `ps_merge.c`: `mg_local` runs only when the mode is robust and `local_motion` is 1, and the
  tile offset and scratch arrays are only planned and allocated then. With 0 nothing of the
  search runs (`tact` stays 0, so the warp, the robustness test and the accumulation take the
  field-only path).
- Desktop tool: `--local-motion` for `merge`, `eval` and `bench` (sets the field; no effect on
  `fast`, `legacy`, `reference`).
- Camera glue (`advanced.h`): unchanged code, a comment that `local_motion` stays 0.

**Verification that the default equals the core before the search**, against outputs
recorded with the pre-search core:
- Emulator (`emu/run.sh`, QEMU cortex-a7 and vexpress-a9): every `HASH` line bit-identical to
  the host on all three runs. RGB `fast` `e0082a6670456fe9` / `fe5ed02facef8720`, `adaptive`
  `a02db22ceae86801` (4 frames) / `d89f48b94c048935` (16 frames, scale 2), masks and fields
  unchanged. These two `adaptive` hashes are the ones of the β fit, recorded
  before the search; the search did not change them either, because the emulator burst is
  static. What does separate the two builds there is the arena: `arena_need` / `arena_peak`
  are back to the pre-search 2,351,488 / 2,051,008 (4 frames) and 2,570,752 / 2,267,904
  (16 frames), against 2,352,320 / 2,051,648 and 2,571,456 / 2,268,416 with the search.
- Motion data: all 59 configurations of `results/motion_local_matrix.csv` (sections 2–4 plus
  the 20 extra motion runs, chart and `Z72_0031`, both patterns, 4–32 frames, ISO 100/1600,
  seed 1) re-run with `adaptive` and `handheld`. Default build: PSNR (all, static, motion, BL),
  ghosting, MTF50, alignment and grid error and frames used are identical, digit for digit,
  to the recorded "before" values in all 118 rows. With `--local-motion`: identical to the
  "after" values in all 118 rows. So the default is the pre-search core on the runs where the
  search changed something, and the flag restores the search.
- Camera glue harness (`COMPARE=1`, 4 frames, both NEFs): reader 0 mismatches, camera and
  desktop identical, hashes unchanged (fast `7c1092be1178b1cb` / `819e782fb91664b1`, adaptive
  `5dcf83c0cbd1e5ab` / `81e2a6a3301cc419`), arena back to 33,032,320 bytes at band 64; pool
  ladder 13 MiB → band 8 with pairs (11,505,600), 12 MiB → band 8 without pairs (9,450,112),
  11 MiB → `MERGE_MEMORY_ERROR` (0x10e), the pre-search values.
- `ctest` 14/14 (109 s), 0 warnings on a clean rebuild; `check_core: OK (4 objects)`, core
  text 46,443 bytes (the search code stays in the core); module build OK, 704,252-byte file,
  BSS 5,882,864 (both unchanged by the switch); stack `ps_merge` 840 → 848 B.

**Cost of the search.** `eval --small`, `adaptive`, seed 1, ISO 100, merge time
`time_s`, median of 3 runs one at a time (M1, not idle: 1-minute load
average 5.5 right after the runs):

| run | off (s) | `--local-motion` (s) | ratio |
|---|---|---|---|
| chart, pixel shift, 8 f, s1, motion | 0.146 | 0.316 | 2.2 |
| chart, pixel shift, 16 f, s2, motion | 0.555 | 0.865 | 1.6 |
| image `Z72_0031`, pixel shift, 8 f, s1, motion | 0.516 | 1.028 | 2.0 |
| image `Z72_0031`, pixel shift, 16 f, s2, motion | 1.959 | 2.956 | 1.5 |
| chart, handheld ±3, 8 f, s1, motion | 0.149 | 0.283 | 1.9 |
| chart, pixel shift, 8 f, s1, static | 0.165 | 0.155 | 0.9 |
| image `Z72_0031`, pixel shift, 16 f, s2, static | 1.998 | 2.036 | 1.0 |

On moving content the search costs 1.5–2.2× the merge time; on static pixel-shift bursts it
costs nothing measurable (no tile passes the gate). These are desktop timings, not camera
timings.

**What the tables mean.** The `adaptive` and `handheld` numbers of sections 2–5 were measured
without the search and are what the default gives, up to the β fit (see
[Noise constant β](#noise-constant-β)). The "after" columns of
[Local motion compensation](#local-motion-compensation) and the held-out "with the feature"
values are `--local-motion`. Section 1 (bench) ran with the search on, on four identical
frames, where it moves no tile: same output, its time includes only the gate test.

## Where each mode wins and loses

**`legacy`** (upstream merge, desktop build)
- Wins: by far the cheapest: 0.4 s for 4 full frames and 1.05 s for the 16-frame
  full-size merge on the M1 (first measurement; 6.1 s in a loaded re-run), with a 1.2 MB heap.
  Nothing else comes close.
- Loses: 5.3–5.5 dB below the core modes on the full-size 16-frame chart, alignment error
  0.21 px RMS (core 0.015–0.08). Its MTF50 (0.192 with the new edge fit) is close to the
  core modes' 0.195–0.196. No motion handling, no mask, and it runs only on the full Z 7II
  geometry with 4/8/16/32 frames, so it is absent from the small, image and motion evals.
  There are no motion or image-scene numbers for it.

**`fast`**
- Wins: the best PSNR on the static synthetic chart at ISO 100 in every configuration
  (0.3–3.0 dB above `adaptive`). It is the cheapest core mode (22.9 MB arena, unchanged by
  the gap fixes, and less merge work than `adaptive`).
- Loses: anything that moves (motion-region PSNR 30.0–33.5 dB against 38.3–43.7 for
  `adaptive` and 41.4–45.3 for `reference`, and 3–4 times the ghosting of `adaptive`); high
  ISO (below `adaptive` on the static chart at ISO 1600 in 5 of 6 configurations and on the
  full-size chart); the real-image scene (2.9–6.9 dB below `adaptive` at ISO 100 and
  5.5–10.2 dB at ISO 1600, static); and handheld offsets beyond its ±2 quad px search
  (32.3 dB at ±8 px with only 3 of 16 frames used, 20.9 dB at ±24 px).
- Caveat: the chart's lead partly reflects the chart itself. Its aliased content (zone
  plate, sub-2 px bars) makes the anisotropic kernels and robustness of `adaptive` reject
  or smooth correct samples; the tool README already documents this.

**`adaptive`** (default)
- Wins: the real-image scene at ISO 100 (63.7 dB at scale 1, 62.5 dB at scale 2, both above
  `reference`), the static chart at ISO 1600 in 5 of 6 configurations, and the full-size
  chart (52.16 against 51.92 dB for `fast`). Usually the lowest false colour among the core
  modes. Motion handling well ahead of `fast` (+7.0 to +11.9 dB in the chart's motion region)
  and, since the gap fixes, close to `reference` on the chart (level to 4.5 dB behind).
- With `--local-motion`: +0.04 to +1.9 dB more in the chart's motion region at seed 1,
  nothing on the image scene. Held out, the chart gain holds at 8 frames (+1.4 dB at ISO 100)
  but not at 16 frames (+0.1 ± 0.6 dB), and on the image scenes at ISO 100 it costs 0.1–0.3 dB
  in the motion part; `adaptive` with it is level with `reference` in the chart's motion part
  at 8 frames, ISO 100 (43.90 against 43.90 dB), not ahead. The search is off by default, so
  the numbers in this section are the default's.
- Loses: 0.3–3.0 dB below `fast` on the static chart at ISO 100. Still 2.8–5.8 dB behind
  `reference` inside moving regions of the image scene, and 0.4 / 1.5 dB behind it on the
  image at ISO 1600 (scale 1 / 2). With handheld offsets of ±8 px or more its ±4 search fails
  (2.5 px and 20.8 px alignment RMS, 24.4 dB at ±24 px). Since the gap fixes it reserves 2–4
  MB more arena (33.0 MB ×1 at band 64) and its merge does about 9 % more work at 16 frames.
- The "high ISO weak point" of the first version (MTF50 0.053–0.066 at scale 2, 11.5 dB below
  `reference`) is resolved: part of it was the MTF metric, the rest the noise model and the
  tensor and kernel sizes (G2 above).

**`handheld`**
- Wins: it is the only mode that survives large handheld offsets: 39.2 dB at ±8 px and
  39.6 dB at ±24 px, with all 16 frames used and 0.02 px alignment error, while `fast` and
  `adaptive` collapse.
- Same as `adaptive` everywhere else: within 0.02 dB in every pixel-shift run. It costs
  more estimation time (0.1–0.4 s against 0.01 s in the bench) and more arena (47.3 against
  33.0 MB reserved). It is the right mode for handheld bursts, and it gains nothing on a
  tripod.

**`reference`** (float, desktop only, multithreaded)
- Wins: moving regions: 41.4–45.3 dB in the motion region on the chart and 48.6–50.7 dB on
  the image scene, with the lowest ghosting (1.1–1.7 times lower than `adaptive`, 3–5 times
  lower than `fast`). It is the best mode on the image scene at ISO 1600 (55.3 dB, 0.4–1.5 dB
  above `adaptive`, 5.9–11.7 dB above `fast`). Its false colour on the image scene is the
  lowest at ISO 1600 and at scale 2.
- Loses: the synthetic chart, badly (33–35 dB in every chart run, and 17.8 px centre flow
  error at full size), because its tile alignment is ambiguous on aliased chart content.
  Its MTF50 at scale 2 is 0.17–0.18 against 0.194–0.196 for the core modes. It needs 2 GB of
  heap for 4 frames at scale 1 and uses float, threads and libm, so it cannot run in the
  camera. It is a quality yardstick, not a candidate.

**Frames and scale.** On the chart at scale 1, going from 8 to 16 or 32 frames lowers PSNR
against the point-sampled truth (54.6 → 42.8 dB for `fast`, 51.6 → 42.4 for `adaptive`)
but raises it against the band-limited truth (43.1 → 57.4 and 59.8 dB for `fast`): see G3.
MTF50 at scale 1 does drop (0.39 → 0.33): the half-pixel samples fall between output pixels.
At scale 2 they pay off (MTF50 0.194–0.196 against 0.198). The tool's default (scale 2 at
16 frames or more) is the right choice at ISO 100 and, since the gap fixes, also at ISO 1600
on the chart (43.6 / 46.0 dB at scale 2 against 41.6 / 41.9 at scale 1); on the image scene at
ISO 1600 scale 2 is 1.1 dB below scale 1.

## Real-data alignment regression

Input: public CC0 pixel-shift raws of other bodies from raw.pixls.us (licence checked on the
site's repository list, 2026-12-12; ids and sha256 in
`tools/z7ii_pixelshift/data/realdata_sources.tsv`), wrapped into Z 7II NEFs by
`z7ii-pixelshift wrap` with their real ISO, black and WB (tool README, "Real-data
regression"). Run with `scripts/realdata_regression.sh`; two runs gave identical results.
These are real sensor samples and real IBIS steps, but not Z 7II data: other pixel pitch,
noise, optics, and a frame padded or cropped to the Z 7II size.

| file (raw.pixls.us id) | body | content |
|---|---|---|
| `DSC03791-94.ARW` (3251-3254) | Sony ILCE-7RM3 | 4 ARWs, 14-bit uncompressed, ISO 100, 7968 x 5320 (padded 144 / 92 px per side) |
| `IMGP9855.PEF` (5833) | Pentax K-3 Mark III | 4 shots in one PEF, "Pixel Shift with motion correction", ISO 800, 6224 x 4160 (padded about 1016 / 672 px per side) |
| `IMGP9856.PEF` (5834) | Pentax K-3 Mark III | the same without motion correction |
| `IMGP8552.PEF` (2471) | Pentax K-1 | 4 shots in one PEF, ISO 160; the frames drift by 2-9 px (negative case) |

`IMGP9863.PEF` (5835) is "HDR Advanced", not a pixel-shift series, and is not used. Shots
are decoded with LibRaw `shot_select` (rawpy's `shot_select` does not select the Pentax
shots).

Frames aligned out of 3 per mode, nodes accepted per frame, and the centre displacement of
the core against the wrapper's own SSD measurement (`expected` = the count the test checks),
with the alignment noise cap ([Alignment noise cap](#alignment-noise-cap); the counts before
it are in brackets where they differ). The node counts are those of that change; later
changes moved some of them without changing an aligned count ([Affine fit precision](#affine-fit-precision),
[Small fixes](#small-fixes)); a run writes the current ones to `results.tsv`):

| case | wrap | fast | adaptive | handheld | shifts |
|---|---|---|---|---|---|
| `sony_a7r3` | auto (flip h, order 1,2,3,0, pattern rms 0.035 px), mirror pad | 3/3 (27, 25, 28 of 216) | 3/3 (27, 23, 27) | 3/3 (412, 381, 414 of 2904) | within 0.03 px of the wrapper |
| `k3_mc` | auto (order 3,0,1,2, rms 0.098 px) | 3/3 (47, 31, 46; before 23, 16, 22) | 3/3 (47, 31, 43; before 23, 16, 22) | 3/3 (753, 622, 743; before 402, 338, 382) | within 0.17 px (frame 2 dy +1.16 to +1.32 against +1.15) |
| `k3_mc_dark` | as above, `--level-scale 0.8` | 3/3 (35, 24, 35; before **0/3**, 0 nodes) | 3/3 (36, 24, 32; before **0/3**) | 3/3 (549, 466, 545; before **0/3**) | within 0.17 px |
| `k3_mc_dark50` | as above, `--level-scale 0.5` | 3/3 (22, 16, 22; before **0/3**) | 3/3 (23, 16, 22) | 3/3 (324, 267, 302) | within 0.17 px |
| `k3_nomc` | auto (flip hv, rms 0.053 px), mirror pad | 3/3 (53, 41, 51; before **0/3**, 0 nodes) | 3/3 (45, 41, 55; before **0/3**) | 3/3 (759, 684, 817; before **0/3**) | within 0.04 px |
| `k3_nomc_blackpad` | as above, `--pad black` | 3/3 (41, 40, 40; before 15, 15, 15) | 3/3 (41, 40, 43; before 15) | 3/3 (691, 682, 686; before 229, 224, 223) | within 0.05 px |
| `k1_drift` | order 0,1,2,3, flip none, `--search 12` (wrapper: (+0.78, −1.88), (+1.89, −4.22), (+3.24, −8.39) px, SSD ratio 0.77-0.85) | 1/3 | 2/3 | 3/3 | adaptive frame 2 at (+2.11, −2.76), 1.5 px from the wrapper; handheld frame 3 0.8 px off; not checked |

Findings (the first five points describe the core before the cap):

- **The K-3 failure (0/3 in fast and adaptive) is reproduced.** The scratch wrap of the
  first K-3 test (`IMGP9855`, template ISO 100 and black 1008, samples scaled per channel by
  the ratio of the K-3 and template WB over its maximum: R ×0.81, G ×0.63, B ×1.0) gives 0/3
  with 0 of 216 nodes accepted per frame; the same frames without the per-channel scale
  align 3/3. The ISO alone does not matter (`--iso 100`: 3/3). A plain level scale does:
  with real metadata, `IMGP9855` aligns 3/3 at `--level-scale 1.0` and 0/3 (0 nodes) at
  0.8, 0.63 and 0.5. A darker exposure of the same scene should not stop the alignment, so
  this is a core problem, kept as the `k3_mc_dark` case.
- **The fitted noise model is erratic on these frames**: α 18.3 at scale 1.0, 1.67 at 0.8,
  7.74 at 0.63, 12.6 at 0.5 (β at its 0.25 floor every time), while the Sony frames give α
  0.35, β 0.75. Node acceptance follows the noise model, so the fit is the first suspect.
- **`IMGP9856` (no motion correction) fails 0/3 in every mode with real metadata and mirror
  padding**, and aligns 3/3 with black padding (where α collapses to 0.01 because of the
  noise-free padding). The mirrored padding covers about a third of the K-3 frame and moves
  the opposite way, which the global fit has to reject; how much of the failure is that
  padding and how much the noise fit is not separated yet. On a Z 7II frame there is no
  padding. With the cap it aligns 3/3 with mirror padding too, so the noise model was the
  cause.
- Accepted nodes are low even where alignment works (7-13 % of 216 in fast/adaptive before
  the cap, 11-25 % with it), partly because the padding has no consistent motion.
- K-1: the frames are not a usable pixel-shift series (best pattern match 1.7-3.5 px RMS).
  The pixel-shift modes still accept 1-2 frames at 2-5 px from nominal, and adaptive frame 2
  is 1.5 px from the independent shift measurement; recorded as current behaviour, not as
  correct.

## Alignment noise cap

**Cause.** The node texture test and the residual allowance of pass 1 use the noise line fitted
through all brightness bins (`align_noise`, kept in G2 because the consensus line raised the
synthetic alignment error by up to 0.013 px). On the K-3 III frames it followed the scene
texture: α 23.9 with β at the floor (`k3_mc`), α 14.3 with β 278,000 DN² (`k3_mc_dark`),
α 0.05 with β 109,000 DN² (`k3_nomc`), against α of about 2.2–2.5 and β under 20 DN²
measured from a same-site frame pair of `IMGP9855` (frames 0 and 2, green differences per
brightness bin, robust MAD). At 100–400 times the real variance in `k3_mc_dark`, only 9–11 of 216 nodes
passed the texture test, fewer than the 13 the fit needs, so no frame aligned.

**Fix** (`ps_align.c`, `psa_node_conf`, DESIGN.md "Cap of the alignment line"). A Z 7II noise
profile per ISO from published measurements (PhotonsToPhotos; DESIGN.md "Noise profile" has
the source, values and terms) replaces the uncited ISO fallback. If fewer than a quarter of
the nodes pass the texture test with the line, each node's variance is capped at 4 times the
profile at its brightness. Integer only, no division beyond the existing one per node,
`check_core.sh` OK; one more pass over the nodes per merge.

**Options compared** (scratch builds, not kept):

- Cap always on, factor K: on the real cases (fast, frames 1–3 nodes) K = 2 gives 47–100
  nodes, K = 4 24–53, K = 6 16–35, K = 8 14–23, K = 16 fails `k3_mc_dark` again (14, 0, 0).
  On the synthetic matrix below, K = 4 changes 74 of 120 `adaptive` runs: mean −0.02 dB, but
  the motion part of the handheld-pattern `Z72_0027` runs at 8 frames, ISO 100 loses 0.6 dB
  (mean of 3 seeds) and the worst single run gains +0.015 px of alignment error. K = 8 costs
  less (worst configuration −0.26 dB, +0.006 px) but leaves `k3_mc_dark` at 14 nodes for
  13 needed. Per-variant figures: `results/align_noise_cap.csv`.
- Cap only when the texture test starves (kept): the same real-data result as K = 4 always,
  and no change on the synthetic matrix, where at least a quarter of the nodes pass.
- The consensus line for alignment (G2's rejected option) is 18.3 on `k3_mc`, itself 5 times
  the profile, and costs the documented 0.013 px on synthetic data.
- A noise estimate from same-site frame pairs (the scratch measurement above) needs the frames
  before the nodes are weighted, a second pass over a frame and the residual of the sub-pixel
  offset between the pair (the high bins of the measurement above are inflated by it); not
  done.

**Real data** ([Real-data alignment regression](#real-data-alignment-regression)): every K-3 case
aligns 3/3 in every mode, with 16–55 of 216 nodes in `fast`/`adaptive` (before: 0/3 in three
cases), global fit RMS 0.06–0.20 px, and centre displacements within 0.17 px of the wrapper's
own measurement (frame 2, nominal (−1, +1): dy +1.14 to +1.32 against +1.15). The cap was used
on every K-3 and Sony case; on the Sony frames the line is already below it (α 0.35 at ISO 100,
profile 0.44), so their nodes (23–28) and shifts are unchanged. `--level-scale 0.3` still
fails: the scaled samples carry 0.09 times the variance, so the cap is about 20 times their
real noise. K-1 negative case unchanged.

**Synthetic** (`eval --small`, seeds 1–3, chart and both image scenes, pixel-shift and handheld
(±3 px) patterns, 8 frames scale 1 and 16 frames scale 2, ISO 100 and 1600, static and
motion, `fast`/`adaptive`/`handheld`: 360 runs): every metric identical to the core without the
cap. On these scenes either at least a quarter of the nodes pass, or the line already lies
under the cap where it matters (`Z72_0031` at ISO 1600, seed 1: 19 of 204 nodes pass, the cap
is used and changes nothing). `ctest`
`test_core_align` output is identical.

**Camera and emulator.** `camera_glue_harness` (`COMPARE=1`, both CC0 NEFs): all full-set and
partial hashes unchanged, camera == desktop. `emu/run.sh`: bit-identical to the host on the
three machines; the recorded `adaptive` RGB and all field hashes changed through the new ISO
fallback, not through the cap (tool README, "Emulated Cortex-A run"); the displacement
error against the burst's truth is the same within 0.0002 px.

## Merge noise cap

**Question.** The merge's own noise model (the consensus line, `st->noise`) sets the noise
terms of the robustness test, the same-site motion veto and the D_tr floor. On the K-3 III
frames it is α 18.3 (`k3_mc`) and 14.5 (`k3_nomc`) at ISO 800, against 1.7–2.6 from same-site
frame pairs of the same frames (green differences per brightness bin, robust MAD, inside the
real-data area only) and 3.5 for the Z 7II profile. An inflated model makes the robustness and
the veto more permissive, so moving content could be merged as static (ghosting).

**Method** (scratch, not in the repository): the four sets were wrapped with `wrap` as in the
regression (`k3_mc`, `k3_nomc`, `k1_drift`, `sony_a7r3`) and merged in `adaptive` and
`handheld` with `--mask`. A motion map independent of the merge was built from the same-site
pairs (frames 0/2 and 1/3, integer offset): per green, z² = d² / (2·var(x) + 0.16·maxstep²)
with the pair-measured noise, mean per 32 × 32 px block; static = mean z² < 1.5, moving > 5.
Mask statistics are taken inside the source image only (the mirrored padding is excluded).
K-1 has no same-site pairs, so its areas were picked by hand (mountain, bare branches, river,
clouds). PNG crops (reference frame, merges, masks) were inspected visually; none is kept in
the repository.

**Findings.**

- **No moving foliage on K-3 or Sony.** Both are static scenes: 99.99 % (K-3, 24,576 blocks)
  and 99.7 % (Sony, 39,852 blocks) of the blocks have z² < 1.5 and none has z² > 5. The K-3
  trees (dusk, no wind) show no ghosting in any variant; the mask there is 255.
- **K-1** (the drifting negative case) has real motion: clouds and river are rejected (mask
  20–110 in those areas). The bare branches show no doubled edges or zipper in the crops
  (mask 252.6 in that area). The mountain, which is static, has mask 206: one frame of three
  is rejected there (frame 3 alone against the reference: mask 146 on the mountain, 254 on
  the branches; fit RMS 0.57–0.81 px), so this follows the alignment residual of a series
  that is not a pixel-shift pattern, not the noise model.
- **The inflated α does not hide motion on these data, but an accurate model costs static
  samples.** Lowering the K-3 merge α by capping at K × the profile: K = 4 → static mask
  254.96 (0.12 % of blocks < 250), K = 2 → 254.76 (0.39 %), K = 1 (α 3.5, near the pair
  measurement) → 253.4 (9.9 %). On Sony, where the fit is already right (α 0.35 against
  0.325 from the pairs), the static mask is 234 (78 % of 32 px blocks < 250).
- **Cause of the Sony static rejections: the s1 path, not the noise.** `rob_s1` (2) applies
  wherever a field node is rejected; on Sony only 23–27 of 216 nodes have enough texture, so
  most of the frame gets s1, and R < 1 already at dist > 0.83. A scratch build with
  `rob_s1 = rob_s2` gives 254.5 (0.7 % of blocks < 250). It was not kept: s1 is what rejects
  moving untextured areas on the synthetic scenes, and changing it needs the full motion
  matrix.

**Cap kept: α ≤ 4 × α_p** (`psa_noise_cap`, after the estimate; off when the model is given in
params). Real data: `k3_mc` 18.3 → 14.0 and `k3_nomc` 14.5 → 14.0 (static mask 254.96 and
254.95, unchanged within 0.02); Sony, K-1 and both CC0 Z 7II NEFs (α 0.42, profile 0.44) are
not capped. Synthetic matrix (the 360 runs of the alignment cap): every metric identical. The
alignment regression counts and shifts are unchanged (the cap acts after the node weights).

**Option rejected: also β ≤ 4 × β_p.** β from the darkest blocks is an upper bound and is
inflated on K-1 (433 DN² against 34 = 4 × β_p at ISO 160), on the CC0 Z 7II NEFs (16.8 and
19.7 against 12.5) and on the synthetic image scenes (162 at ISO 100). With β capped, the
synthetic motion PSNR rises by +0.005 dB on average (worst run −0.017, best +0.066) and
ghosting is unchanged, but the static PSNR falls by 0.026 dB on average and up to 0.19 dB
(image scene `Z72_0027`, 16 frames, ISO 100; worst configuration over seeds −0.18 dB), for
the same reason as the Sony mask: a tighter noise term rejects more static samples. On K-1 it
moved the mask by +0.3. Per-variant figures: `results/merge_noise_cap.csv`.

`merge --align-report` gains `fit_alpha`, `fit_beta` (the merge model before the cap) and
`noise_capped`.

**Camera and emulator.** `camera_glue_harness` (`COMPARE=1`, both CC0 NEFs, 25 checks OK each):
all full-set and partial hashes unchanged, camera == desktop. `emu/run.sh`: bit-identical to the
host on the three machines, every recorded hash unchanged. The core text grows by 48 bytes
(`ps_align.o` 23,602).

## Yield and cancel interval

Before, the merge yielded once per band. At camera size one band runs every frame through
every kernel, so the longest interval between two `hal.yield` calls was 0.5 G to 4.7 G
instructions, and between two `hal.cancelled` calls 0.17 G to 0.55 G (cancel was checked
per frame and per read). Now both passes count their kernel work per row, as an estimate
of cortex-a7 instructions (`MG_W_*` in `ps_merge.c`, `PSA_W_*` in `ps_align.c`, taken from
the emulator stage profile and rounded up). Every 2^24 (16.8 M) of it, the core calls
`hal.yield` and then `hal.cancelled`. The alignment still also polls once per node row.
A cancel stops the running kernel at that poll, and the band is not emitted.

Polls sit in these places:
- the merge kernels: guide, statistics, classes, warp, same-site veto, robustness, min
  filter, accumulation, accumulator clearing and normalisation, all per row; the local
  motion search per tile; the kernel LUT per class;
- the alignment: ring conversion per read chunk, node matching per node, the coarse
  handheld search per node, and the noise-model bins.

Measured with `emu/yield_gap.sh`: cortex-a9 image on `virt` cortex-a7, `-icount shift=0`,
8256 x 5504 active area, default grid. Only `HEIGHT` was changed.

| case | longest yield interval, before → after (M insn) | longest cancel interval, before → after | yields, before → after | merge M insn, before → after |
| --- | ---: | ---: | ---: | ---: |
| fast, 4 frames | 513.0 → 22.4 | 168.3 → 19.9 | 134 → 4,601 | 41,565 → 41,294 |
| adaptive, 4 frames | 1,040.6 → 22.4 | 203.7 → 19.9 | 134 → 6,181 | 83,579 → 83,133 |
| adaptive, 8 frames | 2,336.8 → 26.3 | 499.7 → 26.3 | 182 → 13,629 | 195,606 → 194,864 |
| fast, 16 frames, scale 2 | 2,770.0 → 22.4 | 335.6 → 21.1 | 364 → 37,351 | 472,209 → 471,129 |
| adaptive, 16 frames, scale 2 | 4,704.4 → 28.6 | 550.7 → 25.1 | 364 → 49,423 | 799,024 → 793,037 |

- All `HASH` lines (RGB, mask, field) of these full-size runs are identical before and
  after. The merge and align counts did not grow (−0.8 % to −0.1 %). The core already
  checked cancel per read, so the counts changed only through code generation.
- At 640 rows, the default of `yield_gap.sh`, the merge intervals are the same as at
  full size. Results: 21.8 / 26.3 / 21.9 / 28.7 M for fast 4, adaptive 8, fast 16 x2 and
  adaptive 16 x2.
- Desktop-only `handheld` mode, 4 frames, 640 rows: 1,106 M → 26.4 M. The coarse search
  per node row had been the longest interval.
- The local motion search (off in the camera) polls once per searched tile. The emulator
  burst is static, so no tile is searched there, and that interval is not measured.
- Merge and alignment output is unchanged. Small emulator burst: every `HASH` line is
  still bit-identical on the three runs. Camera glue harness: the full-set and partial
  hashes are unchanged. Cancel at 10 % returns `MERGE_CANCELLED` with no file. Cancel at
  50 % returns `MERGE_CANCELLED` and deletes the `.TMP`.
- `test_core_merge` has a new check. In a one-band merge, the merge must yield inside the
  band (141 yields). A cancel seen at yield 2 must return `PS_ERR_CANCELLED` with no
  further yield and no row emitted. The old code fails this check.

## Clip level

Finding F1 of PRIOR_ART.md: rawspeed gives the Z 7II a 14-bit white level of 15520 and
LibRaw's generic rule 15311, while the code used 16383. If the sensor clipped near 15520,
blown areas would end below the DNG WhiteLevel and turn magenta after white balance.

### Measurement

Public Z 7II NEFs with blown highlights from Imaging Resource's Z 7II gallery and lab shots
(`old.imaging-resource.com/PRODS/nikon-z7-ii/`; the site allows downloads for local, private,
non-commercial use). They were downloaded for this measurement only, are not in the
repository and were deleted afterwards. Per-CFA-site histograms of the raw values, black
1008 in every file:

| file | mode (MakerNote 0x93) | ISO | samples at 16383 (R, G1, G2, B or total) |
|---|---|---:|---|
| `Y-JG-Z7-II-24-200-1439.NEF` (gallery, 3 s) | lossless | 160 | 4,468, 7,808, 7,813, 3,987 |
| `Y-JG-Z7-II-24-200-1857-24MM-F4.NEF` (gallery) | lossless | 64 | 1, 126, 119, 8 |
| `Z7IIhSLI000032NR0.NEF` (still life) | lossless | 31 | 36,141 |
| `Z7IIhSLI000064NR0.NEF` | lossless | 64 | 11,639 |
| `Z7IIhSLI000100NR0.NEF` | lossless | 100 | 11,648 |
| `Z7IIhSLI000400NR0.NEF` | lossless | 400 | 11,765 |
| `Z7IIhSLI001600NR0.NEF` | lossless | 1600 | 11,727 |
| `Z7IIhSLI006400NR0.NEF` | lossless | 6400 | 12,067 |
| `Z7IIhSLI025600NR0.NEF` | lossless | 25600 | 10,346 |
| `Z7IIhSLI102400NR0.NEF` | packed 14-bit | 102400 | 12,444 |

- Every file clips at **16383**, the 14-bit ADC maximum, on all four CFA sites, in both the
  lossless and the packed mode. Values just below 16383 are sparse: a hard clip, not a
  soft shoulder. The 318 NEFs of the gallery are all lossless; the only packed file found is
  the ISO 102400 lab shot.
- Linearity: the ISO 31 (0.4 s) and ISO 64 (1/5 s) still lifes of the same scene, compared
  per raw level after a fitted gain of 1.9883, agree within ±13 DN up to raw 13000 and
  within −17 to −38 DN (at most 0.3 %) up to raw 16007; above that the brighter frame clips.
- So rawspeed's 15520 and LibRaw's 15311 are conservative, and 16383 is right
  (`PS_Z7II_WHITE` in `core/ps_core.h`, used by `ADV_WHITE` and as the `ps_align` default).
  The DNG keeps WhiteLevel 65535 and LinearResponseLimit 1.

### Merge

What was still wrong: the fixed-point normalisation left fully clipped channels at
65533–65534, just under WhiteLevel, so converters did not treat them as clipped, and clipped
edges read as motion in the robust modes. `ps_merge` now:

- marks, per output pixel and channel, a window that held a clipped sample, and writes
  exactly 65535 where the merged value is within 1 DN of the clip level (every sample that
  reached the channel was clipped: the merge-HDR rule of darktable, reimplemented);
- leaves clipped reference channels, clipped warped samples and clipped same-site samples
  out of the robustness distance and the motion veto (a clipped value bounds the scene but
  does not measure it). Where green is clipped the whole quad is left out, because the
  unresolved-detail term (g1 − g2) is then capped too;
- runs the unchanged code in bands without a clipped sample (one branch-free scan per band
  and frame).

Leaving clipped samples out of the average where unclipped ones exist (the literal
merge-HDR policy) was measured and rejected: in an equal-exposure burst the unclipped
samples in a clipped area come from neighbouring, darker scene points. Small chart, 4
frames, ISO 100, `--exposure 4` (2 stops over):

| variant | fast | adaptive |
|---|---:|---:|
| core before | 46.35 | 31.47 |
| clipped samples left out where any unclipped one exists | 22.52 | 21.08 |
| same, decided per frame by the window majority | 22.76 | 22.73 |
| saturate where clipped weight exceeds half | 30.56 | 30.37 |
| **kept: clipped samples at the clip level, exact white, clip-aware robustness** | **46.35** | **38.52** |

Small chart, old core against this one, PSNR in dB (fast / adaptive; `handheld` equals
`adaptive` within 0.01 dB in every row):

| configuration | before | after |
|---|---|---|
| 4 frames ISO 100 | 51.72 / 50.37 | 51.72 / 50.37 |
| 4 frames ISO 1600 | 41.14 / 43.03 | 41.14 / 43.03 |
| 16 frames ISO 100 | 50.77 / 50.30 | 50.77 / 50.30 |
| 8 frames ISO 100, motion (motion part) | 39.98 / 47.69 (33.32 / 43.07) | identical |
| 4 frames ISO 100, `--exposure 2` | 48.08 / 45.32 | 48.08 / 45.45 |
| 4 frames ISO 100, `--exposure 3` | 46.75 / 31.14 | 46.75 / 46.76 |
| 4 frames ISO 100, `--exposure 4` | 46.35 / 31.47 | 46.35 / 38.52 |
| 16 frames ISO 400, `--exposure 4` | 42.16 / 32.42 | 42.16 / 38.91 |
| 8 frames ISO 100, motion, `--exposure 3` (motion part) | 30.52 / 30.86 (23.77 / 33.62) | 30.52 / 39.81 (23.77 / 33.62) |

- Without clipping every output is bit-identical: emulator `HASH` lines (all three runs),
  camera glue harness full-set and alignment-status hashes for `Z72_0027.NEF` and
  `Z72_0031.NEF`, and the real-data regression (7 cases, every aligned count and node count
  as in [Real-data alignment regression](#real-data-alignment-regression)). Neither CC0
  Z 7II sample reaches 16383.
- `tests/test_clip.c` (ctest `test_clip`): 2 stops over, 384 × 264, 4 frames. Where the scene is
  above 1.1 × clip within 2 output px, all 33,967 channels are exactly 65535 in every mode
  and the 3,853 fully clipped pixels are neutral after the as-shot white balance (old core:
  0 and 0 for `fast`; lowest value 65534). No 65535 appears without clipping. The distance
  of `adaptive` to `fast` is −1.67 dB over-exposed and −1.85 dB at exposure 1 (old core:
  −13.20 dB).
- Cost on the emulator burst (no clipped sample): merge +0.9 % to +2.6 % on cortex-a7
  (tool README).
- At `--exposure 4`, `adaptive` is still 7.8 dB below `fast` on the eval chart (38.52
  against 46.35), while at `--exposure 3` the two are equal (46.76, 46.75); the cause of the
  remaining gap was not isolated.

## Frame brightness

Finding F2 of PRIOR_ART.md: the merge compared and summed raw values, so a frame that
collected a different amount of light than the reference (mains or LED flicker under the
electronic shutter, an exposure or aperture error, a cloud) was compared and averaged at the
wrong level.

### The failure, measured

`synth`/`eval` gained `--gain-jitter F` (frame n > 0 collects a gain uniform in 1 ± F times
the light of frame 0, before the photon noise), `--gain-jitter-colour F` (an extra gain per
channel) and `--offset-jitter DN` (an offset after the noise); frame 0 and the truth are
unchanged. Small chart, 4 frames, ISO 100, seed 1, core before this change (PSNR in dB, `cover`
= mean coverage mask, 255 = every frame trusted everywhere):

| drift | fast | adaptive | adaptive cover |
|---|---:|---:|---:|
| none | 51.72 | 50.37 | 246.4 |
| 0.5 % | 51.51 | 50.23 | 241.3 |
| 1 % | 50.99 | 49.96 | 228.0 |
| 2 % | 49.42 | 49.13 | 198.0 |
| 3 % | 47.66 | 48.14 | 176.3 |
| 5 % | 44.54 | 46.23 | 149.1 |

The estimate of F2 holds: from about 1 % the robustness test rejects static samples and the
merge falls back to the reference frame (coverage −70 of 255 at 3 %), and `fast`, which has
no robustness test, averages frames at different levels (−4 dB at 3 %). Every frame still
aligned, but the node search was biased too: grid RMS 0.0859 → 0.1561 px on the image
scene at 3 %, 0.2151 px at 5 %.

### What the core does

- **Estimate (`ps_align`).** While each frame streams through pass 1, every quad of every
  second quad row is summed per block of 32 × 32 quads (64 × 64 raw px) and colour (R,
  G1 + G2, B). The reference pass keeps the block means (6 bytes per block); a frame pass
  takes, per usable block, the ratio reference mean / frame mean. A block is usable when its
  reference mean is at least 128 DN, its frame mean at least 64 DN and neither holds a
  clipped sample. The gain of a colour is the median of these ratios (`psa_select`, one
  `ps_udiv32` per block and colour, Q14 then Q16). A colour with fewer than 32 usable blocks
  takes the green gain, or 1; gains are limited to 0.5–2, and a gain within 0.2 % of 1 is
  taken as exactly 1. The frame pass now always streams its frame to the last row, so the
  blocks cover the same area as the reference's.
- **Why block means and not histograms.** A first version compared histogram quantiles per
  colour (RawTherapee's approach). Without any drift it measured gains of 0.986 to 1.008 on
  the chart: at a 1 px sensor offset fine detail (bars, star, zone plate) aliases into
  different values on each CFA site, which changes the per-site histogram. Blocks with such
  detail or with moving content give outlying ratios, and the median ignores them. Without
  drift the block estimate is within 0.3 % of 1 on every scene tried (chart and both image
  scenes, ISO 100–3200, motion, handheld pattern); with 3 % drift it is within 0.06 % of the
  applied gain on the chart.
- **Merge (`ps_merge`).** Each frame's raw rows are scaled after the read, before the clip
  scan, the robustness test, the same-site veto and the accumulation:
  v' = black + (v − black) · gain. Clipped samples stay at the clip level, and a scaled value
  at or above it becomes the clip level, so the clip handling of "Clip level" applies
  unchanged. Frames with unit gains are not touched.
- **Alignment (`ps_align`).** The node search (integer SAD and the ICA residual) multiplies
  the frame's green by a running green gain: the median of the blocks streamed so far, used
  once 32 blocks are known and only if it is more than 0.5 % from 1. A threshold of 0.2 % or
  fewer blocks moved nodes in the chart's motion area without drift (motion part of 16
  frames, ISO 1600, −1.1 dB with 4 blocks).
- **Tried and rejected: brightness normalisation per ICA patch.** Removing the least-squares
  fit a + b·w of the residual per patch (offset and gain, b limited to ±1/4) made the
  alignment insensitive to drift but changed results without drift: the per-patch gain also
  absorbs moving content, so moving nodes were accepted (handheld pattern, motion part −1.1
  dB; image scene −0.5 dB). The offset alone (mean removal of DIS) changed the no-drift
  results by up to −0.2 dB and corrected the drift less than the running gain.
- **Not handled: offset drift.** The estimate models a gain only. With `--offset-jitter 20`
  (±20 DN, no gain drift) the equalisation reads part of the offset as a gain: −0.0 to −0.19 dB
  against the core without it (`fast`, 4 frames), static part of the image scene
  61.95 → 61.50 dB. The core without equalisation already loses up to 0.5 dB there.
  The Z 7II black level is a constant 1008 in every NEF read so far; whether it drifts within a
  series is not known.

Cost: `ps_job_memory` +68,608 bytes on the Z 7II geometry (CAMERA_INTEGRATION.md, "Memory");
core text 63,229 → 65,293 bytes (`check_core.sh`); stack unchanged (`-fstack-usage`). Emulator: align +4.3 % to +7.7 % without
drift (block sums), merge unchanged; with drift the merge scales the frame rows (+2.8 % to
+6.9 % on the emulator burst) and the node search uses the gain path (tool README).

### Measured

Small chart (`c`), image scenes from `Z72_0031.NEF` (`i31`) and `Z72_0027.NEF` (`i27`),
`--small`; `f` frames, ISO, `m` = moving objects, `x4` = `--exposure 4`, `hh` = handheld
pattern (`handheld` mode, the others `fast` / `adaptive`). PSNR in dB of the whole image, in
brackets the static part / motion part where there is motion.

No drift, seed 1, core before → after (equal to 0.01 dB unless shown):

| run | fast | adaptive / handheld |
|---|---|---|
| c f4 ISO 100 | 51.72 | 50.37 |
| c f4 ISO 1600 | 41.14 | 43.03 |
| c f16 ISO 100 | 50.77 | 50.30 |
| c f8 ISO 100 m | 39.98 | 47.69 (motion 43.06 → 43.07) |
| c f16 ISO 1600 m | 35.64 | 41.86 → 41.88 (motion 38.55 → 38.60) |
| c f4 ISO 100 x4 | 46.35 | 38.52 |
| i31 f8 ISO 100 m | 44.24 | 54.05 |
| i27 f8 ISO 1600 m | 42.51 | 49.20 |
| hh f8 ISO 100 m | | 37.70 → 37.71 (motion 36.18 → 36.21) |

On these 17 runs and on the same 17 at seeds 2, 3 and 4 (68 runs), 31 are bit-identical in
every metric. In the others a gain left its dead zone: a frame gain beyond 0.2 % (16 runs
also differ with the running gain switched off) or the running gain of the node search beyond
0.5 %. Whole-image PSNR moves by −0.008 to +0.027 dB, the static part by −0.021 to +0.026 dB,
the motion part by −0.025 to +0.094 dB, grid RMS by −0.0116 to +0.0031 px. A 1 % running
threshold left 46 of 68 identical; the 0.5 % threshold was kept. The
emulator burst and the camera glue harness are bit-identical (below).

3 % drift, core before → after; the value without drift in the last column:

| run | fast | adaptive / handheld | cover | no drift |
|---|---|---|---|---|
| c f4 ISO 100 | 47.66 → 51.69 | 48.14 → 50.35 | 176 → 246 | 51.72 / 50.37 |
| c f4 ISO 1600 | 40.62 → 41.10 | 42.49 → 43.00 | 232 → 246 | 41.14 / 43.03 |
| c f16 ISO 100 | 47.55 → 50.77 | 47.84 → 50.28 | 177 → 246 | 50.77 / 50.30 |
| c f8 ISO 100 m | 39.81 → 39.97 | 47.09 → 47.69 (49.41 → 50.69 / 42.99 → 43.08) | 155 → 220 | 39.98 / 47.69 |
| c f16 ISO 1600 m | 35.50 → 35.64 | 40.99 → 41.57 (42.79 → 43.33 / 37.30 → 37.91) | 211 → 223 | 35.64 / 41.88 |
| c f4 ISO 100 x4 | 42.40 → 46.33 | 37.81 → 38.51 | 191 → 251 | 46.35 / 38.52 |
| i31 f8 ISO 100 m | 44.04 → 44.25 | 53.19 → 54.05 (59.83 → 62.33 / 46.52 → 47.10) | 157 → 221 | 44.24 / 54.05 |
| i27 f8 ISO 1600 m | 42.42 → 42.50 | 49.00 → 49.18 (51.79 → 52.37 / 43.95 → 43.84) | 221 → 236 | 42.51 / 49.20 |
| hh f8 ISO 100 m | | 37.50 → 37.64 (38.08 → 38.20 / 35.83 → 36.01) | 171 → 233 | 37.71 |

Grid RMS of the core field with 3 % drift, before → after: image scene 0.1561 → 0.0928 px
(0.0859 without drift), chart with motion 0.0959 → 0.0758 (0.0655), handheld 0.0944 → 0.0619
(0.0617).

Over drift levels (seed 1, same 17 runs), core after minus core before, whole-image PSNR:

| drift | fast | adaptive / handheld |
|---|---|---|
| 0.5 % | +0.00 to +0.17 | −0.37 to +0.11 |
| 1 % | +0.02 to +0.71 | −0.10 to +0.40 |
| 2 % | +0.03 to +2.28 | −0.67 to +1.23 |
| 3 % | +0.08 to +4.03 | +0.14 to +2.44 |
| 5 % | +0.23 to +7.17 | +0.39 to +4.97 |
| 3 % + 1 % per channel | +0.07 to +3.98 | +0.10 to +2.76 |
| 3 %, seeds 2–4 | +0.07 to +4.88 | +0.21 to +3.65 |

The only losses are in the motion part of the chart at 16 frames, ISO 1600 (0.5 %: motion
part 38.73 → 37.87, 2 %: 38.94 → 37.18; the static part gains). That number is unstable on
its own: with no drift at all it moves between 37.4 and 39.0 dB with small changes of the
node search (the variants above), and the core before this change scores higher there with
2 % drift (38.94) than without (38.55). The static part and the coverage gain in every run.

`tests/test_gain.c` (ctest `test_gain`): 1024 × 704, 4 frames, ISO 100, seed 2, 3 % drift
plus 1 % per channel. The gains in `ps_state` are within 0.21 % of the inverse of the applied
ones (the 0.21 % is a 1.0021 channel taken as 1 by the 0.2 % dead zone); PSNR 52.13 → 52.14 dB
(`fast`) and 50.44 → 50.44 dB (`adaptive`) against the same burst without drift, coverage
246.4 → 246.1; without drift every gain is exactly 1.

- Hashes: every emulator `HASH` line (all three runs), the camera glue harness hashes
  (`Z72_0027.NEF` fast/adaptive `7c1092be1178b1cb`/`5dcf83c0cbd1e5ab`, alignment-status
  `2e3058a518690cbf`/`1a620a72fe97d096`; `Z72_0031.NEF` `819e782fb91664b1`/`81e2a6a3301cc419`,
  `788219f7c827ccf4`/`fa091a2668245535`) and the real-data regression are unchanged.
- Real data: `scripts/realdata_regression.sh` (7 cases, 3 modes) gives the same aligned
  frames, accepted nodes and centre shifts as before, to the last digit. The frame gains it now reports (`--align-report`):
  1 on every channel for K-1, K-3 III with motion compensation (dark and dark50) and two of
  the three Sony frames; Sony frame 2 0.9975–0.9977 on all channels (a 0.25 % brightness
  step, the size expected from exposure-time quantisation, not checked); K-3 III without
  motion compensation 1.0043–1.0059 on red or blue of frames 1–2 with green 1. The latter
  are colour-only gains of about 0.5 % in single frames, plausibly the sensor-shift CFA
  sampling of a scene with colour detail rather than a real exposure change; the merge
  applies them. Whether the K-3 III merge output improves or degrades by it is not measured
  (no ground truth).

## Affine fit precision

PRIOR_ART.md findings F4 (Q16 slopes) and F5 (fit centred on the frame, not on the nodes).

**Change** (`ps_align.c`, `ps_affine_fit`, used by the IRLS of `psa_fit_frame`). Node positions
and displacements are centred on their weighted means before the normal equations are
accumulated (Umeyama-style). The means are rounded to raw Q1 and Q8; the exact centred moments
follow from the integer remainders (sum w (X - Xm)(D - Dm) = sum w (X - xb)(D - db) - eX eD / sw).
The translation then decouples and only a 2 × 2 system is left, solved by Cramer's rule after
Jacobi equilibration to 30 bits (the 3 × 3 solve equilibrated to 19–20 bits because of its
triple products, and quantised the right-hand side to 21 bits across slopes and translation).
Slopes come out in Q24 and stay Q24 inside `ps_align` (node values, IRLS residuals, scores);
`ps_field.affine_q16` keeps Q16 for reporting. The translation is moved back to the model
centre in int64 and rounded once to Q8. Refusal rule unchanged in form (1 − ρ² < 1/4096 of the
weighted node positions, slopes beyond 1/16), now on the centred system. Bounds: w ≤ 4096,
|X| < 2^14, |d| < 2^17, n < 2^16 keep every sum under 2^59; |S| < 2^20 in Q24. About
15 software 64-bit divides per fit call, no float, no statics.

**Solver test** (`tests/test_affine_fit.c`, ctest `test_affine_fit`, desktop only): random
weighted node sets on the full 8256 × 5504 frame against a long-double least-squares oracle on
the same integer data; the figure is the displacement difference at the four frame corners.
Truth slopes up to ±1/32, translations up to ±120 px; 0.05 px noise except on the grids.
30,000 cases per kind (`test_affine_fit 30000`; ctest runs 3,000):

| node set | old fit: translation-only (unexpected) | old corner error p99 / max (px) | new: translation-only (unexpected) | new corner error p99 / max (px) |
|---|---|---|---|---|
| whole-frame grid (step 128/256/512) | 0 (0) | 0.060 / 0.072 | 0 (0) | 0.0027 / 0.0029 |
| cluster (grid in a 128–2048 px sub-rectangle) | 5,924 (5,924) | 1.15 / 14.4 | 0 (0) | 0.0027 / 0.0030 |
| sparse (3–40 nodes in a random rectangle) | 733 (714) | 1.66 / 45.1 | 14 (0) | 0.0027 / 0.0030 |
| tilted band (64–512 px wide, random angle) | 1,678 (1,678) | 2.21 / 13.5 | 0 (0) | 0.0027 / 0.0030 |

"Unexpected" counts fallbacks on node sets the oracle finds well conditioned (1 − ρ² ≥ 1/1024)
with slopes below 0.9 × the 1/16 limit; the 14 remaining fallbacks are near-limit slopes from
three or four noisy nodes. The new error is the Q8 rounding of the translation (at most
0.0028 px) plus less than 0.0003 px from the slopes. The old figures come from the same test
linked against a copy of the previous fit.

**Synthetic matrix** (`eval --small`, seeds 1–3, chart and both image scenes, pixel-shift and
handheld (±3 px) patterns, 4/8/16 frames, ISO 100 and 1600, static and motion: 69 runs).
`fast` (translation model) is bit-identical in all 30 runs. `adaptive`/`handheld`, 39 runs
(the eval truth is a uniform translation, so this measures spurious slopes only):

| metric (px) | before | after | change per run |
|---|---|---|---|
| grid error RMS (9 × 9 points), mean | 0.0578 | 0.0572 | −0.0041 to +0.0017 (25 better, 11 worse) |
| grid error max, mean | 0.2663 | 0.2621 | −0.0862 to +0.0021 |
| centre error RMS, mean | 0.0325 | 0.0324 | −0.0030 to +0.0071 |
| PSNR (dB), mean | 47.14 | 47.15 | −0.07 to +0.33; static −0.03 to +0.02 |

The motion part moves by −0.17 to +0.78 dB (single runs; mean +0.06 dB). `test_core_align`
(rotation truth, `affine` case): frame RMS 0.0057 / 0.0066 → 0.0048 / 0.0041 px; the other
cases move within ±0.0008 px RMS.

**Real data** (`scripts/realdata_regression.sh`, LibRaw build, 7 cases): OK, every aligned
count unchanged, centre shifts within 0.03 px of the previous run. Node counts change in the
robust modes: on `k3_mc` (`handheld`) frame 1 goes from 753 to 629 accepted nodes while its
fit RMS halves (0.145 → 0.074 px); its vertical slope a11 is now 8 (Q16), as on frames 2 and 3
(9 and 8), where the old fit stopped at 0. `adaptive` frame 1 RMS 0.172 → 0.148 px.

**Camera and emulator.** `check_core.sh` OK, core text 65,293 → 64,989 bytes (`ps_align.o`
25,366 → 25,064). Worst stack chain of the fit on cortex-a9 (`-fstack-usage`):
`psa_fit_frame` 256 + `psa_irls` 80 + `ps_affine_fit` 256 + `psa_solve2` 72 bytes, against
256 + 376 + 152 before. `emu/run.sh`: bit-identical to the host on the three runs; `fast`
hashes unchanged; `adaptive` RGB `f9e5924aeea1f91c` → `e63ed7fb8f9c270e` (4 frames) and
`9b438cabfd945aae` → `70f8ccce779c4cd1` (16 frames), fields `f4363ca7c5fe963e` →
`19980237f7a65e47` and `ee3b3637d9031642` → `58611df84092dbed`, masks unchanged; measured centre
displacements move by at most 1/256 px. Align instructions 37.1 → 37.0 M and 178.2 → 177.4 M
(cortex-a7), merge unchanged. `camera_glue_harness` (`COMPARE=1`, both CC0 NEFs): 0 FAIL, all
hashes unchanged.

## Small fixes

PRIOR_ART.md findings F3/F7 (reference part), F6, F9, F10, F11, F13, F14, F15, F16 and two
real-data observations. The merge output of the core is unchanged: emulator, harness and
real-data aligned counts as before.

**Changes.**

- DNG patent notice (F9) in `core/ps_dng.{c,h}`, the desktop DNG sources, `--license` and
  the tool README.
- LensInfo and LensSpecification write a zero numerator as 0/0 (F10).
- DistortionInfo byte 4 = 2 (DistortionCorrection Off) writes no WarpRectilinear2, from the
  shot or the table; 1 and 3 use the coefficients, other values make the block ignored
  (F16, LENS_METADATA.md). Both CC0 NEFs carry 1.
- The desktop `reference` takes its ISO prior from the core's cited profile
  (`ps_noise_profile`, formerly the static `psa_noise_iso`) instead of β = 9·(ISO/100)² DN²
  (F7).
- Desktop hardening (F14, F15): exact packed strip size in `nef_io.c`; `wrap` white from
  LibRaw `linear_max` (Nikon excepted); relative pivot test in `lenscal.c`.
- Desktop `merge` checks the series like the camera glue: ISO, exposure time, f-number,
  focal length and lens model of every frame against the first.
- `ps_lens_shot` keeps its two DistortionInfo flags at offsets 0 and 1: with the new flag
  after `has_distortion` at offset 1, clang merged the two byte stores into one 16-bit store
  at an odd address, which made the emulated guest (MMU off) take an alignment fault.

**Tests** (ctest now 25): `test_core_common` (LensInfo 0/0), `test_lens` (byte 4 = 1, 2, 3,
4, repeats; every emitted opcode list valid: 180 table and fixture lists, the CC0 shots,
11,880 accepted of 20,000 random blocks; interior vignetting maxima: 0, 0 and 1,488),
`test_lenscal` (a fit scaled by 1e-152 solves, a 1e-9 collinear fit is refused, other output
identical), `test_nef_io` (strip size ±16 refused, ISO mismatch refused),
`test_noise_cap` and `test_ica_oscillation` (new, no network or raw files).

**Noise caps without network** (`tests/test_noise_cap.c`, about 1 s). Profile values at
ISO 64–102400 equal the cited ones, 360 takes the variance of 320 (dual-gain step). ISO 100
chart: no cap, fit α 0.541, worst frame 0.031 px. ISO 3200 noise declared as ISO 100: merge
α 17.38 → 1.75 (4 × 0.438), alignment not capped, 3/3 aligned, 0.031 px. A blurred (PSF 5),
dark (exposure 0.1) burst with ISO 3200 noise: declared ISO 3200 gives `PS_ERR_ALIGN`;
declared ISO 100, both caps act and 3/3 align, worst 0.445 px.

**ICA oscillation** (F11). Crossed gratings of 4.2, 4.4, 4.8 and 5.6 px period at 0°, 30° and
60° in the centre (512 × 352 px) of a chart burst: 108 of 108 frames aligned in `fast`,
`adaptive` and `handheld`, worst centre error 0.109 px. With an instrumented core, 2 of 3,299
ICA runs showed sign reversals and the half-step rule changed no frame, so the ICA is not
changed. With the gratings over the whole frame, frames are accepted far off (worst 4.6,
8.2 and 53 px in 4, 7 and 11 of 12 cases): the SAD search locks onto another period and
nothing compares the result with the nominal offset. This is open.

**Desktop reference prior** (`eval --small`, 8 frames, seeds 1–2, ISO 100/1600/6400, chart
and image, static and motion). ISO 1600 and 6400: +0.01 to +0.05 dB. ISO 100: chart
±0.01 dB, image −0.03 dB, static part of the image motion scene −0.38 dB (59.44 → 59.06).
The smoke floors of `reference` pass.

**Real data with the new `wrap` white.** The level gain changes on A7R III (1.0000 →
1.0689, white 15360), K-1 (1.0041) and K-3 III (1.0005). `realdata_regression.sh`: OK, 7
cases, aligned counts unchanged, centre shifts within 0.004 px of the previous run, 14 of
84 node counts change by 1–10.

**Sony static mask (not changed).** `adaptive` on the wrapped A7R III series, inside the
source area: mask 236.3, 78.1 % of 32 px blocks below 250. Two scratch variants of the
robust weighting: V1 `rob_s1 = rob_s2` gives 254.63 (0.5 % below 250), V2 without the "field
node rejected → s1" rule gives 254.51 (1.6 %). On the synthetic motion matrix (seeds 1–3,
chart and `Z72_0027` scenes, ISO 100 and 1600, pixel-shift and handheld patterns, 8 and 16
frames, `adaptive` and `handheld`: 96 runs) both cost motion PSNR: V1 −0.40 dB mean,
−2.02 dB worst; V2 −0.40 dB mean, −2.02 dB worst, for +0.09 dB static (best +0.29); total
PSNR −0.22 / −0.21 dB mean. Neither is kept: s1 on rejected nodes is what rejects moving
untextured areas.

**K-1 frame 2 in `adaptive` (not changed).** The drifting K-1 series (not a pixel-shift
pattern) accepts frame 2 at (+2.14, −2.77) px against the wrapper's (+1.89, −4.22). Of
216 nodes, 135 pass the texture test, 38 of those end on the ±4 quad px search bound (not
measured), 97 are measured and 19 accepted, fit RMS 0.29 px; frame 3 has 109 of 134 on the
bound, 5 accepted, and is refused. A gate on the
accepted share would refuse frame 2, but this is the only case seen, and the wrapper's shift
comes from the central 2048 × 2048 px of a scene with moving clouds and water, so it is not a
ground truth. No change.

**F6 PDAF rows**: documented only (PRIOR_ART.md F6), row excess at most 0.46 % on both CC0
NEFs.

**Profile reduction (not kept).** The 34-entry PhotonsToPhotos table was compared with a
two-segment physical model, rn² = F² + (E·ISO/228)² per conversion-gain mode, anchored at
ISO 64, 320, 400 and 6400. It misses the cited read noise by −10 to −24 % between ISO 100 and
5000 and turns the starved case of `test_noise_cap` from 0.445 to 0.729 px worst, so the
table stays (DESIGN.md "Noise profile").

**Camera and emulator.** `check_core.sh` OK, core text 64,989 → 65,029 bytes (`ps_lens.o`
+30, `ps_dng.o` +12, `ps_align.o` −2). `emu/run.sh`: bit-identical to the host on the three
runs, every HASH line equal to the previous run. `camera_glue_harness` (`COMPARE=1`, both
CC0 NEFs): 25 checks OK each, all hashes unchanged. Synthetic subset (seed 2, 8 frames,
chart and image, ISO 100 and 1600, both patterns, `fast`/`adaptive`/`handheld`): every
metric identical to the previous core.

## Task stack budget

PRIOR_ART.md finding F17. Every native task the module starts has an 8192-byte stack
(`z72_native_task_start`, `extensions/sdk/core/native_task.h`): `merge_worker` and
`menu_watcher` (`pixel_merge/job.c`), `lx_worker` (`lens_exif/service.c`). The integration
document called the size unknown and estimated the deepest chain from per-function figures
only. The merge output is unchanged.

**Static bound.** `scripts/check_stack.sh` builds all 150 module units with the module flags
plus `-fstack-usage` and as optimised IR; `scripts/stack_graph.py` builds the call graph
(direct and tail calls and `__aeabi_*` helpers from the disassembly, calls through constant
firmware addresses and indirect-call types from the IR), resolves every indirect call on a
task path through reviewed overrides, and fails on recursion, dynamic frames, unresolved
calls or a chain over budget: module chain ≤ 8192 − 1024 (margin for the task trampoline,
context saves and exceptions), and module chain at a firmware call + 2048 ≤ 8192 − 1024.
The 2048 bytes per firmware call are an assumption: the firmware's own stack use is not
known. `-fstack-usage` does not count the bytes a frame skips when it realigns the stack
for an over-aligned local; the script adds them (`merge_write_image` +56 B before the fix,
`merge_read_tags` +56 B). `scripts/check_stack_selftest.sh` checks the analyser on fixtures.

| task (cortex-a9) | before | after |
|---|---:|---:|
| `merge_worker`, deepest module chain | 4,600 B (`ps_align` → `psa_noise_estimate` → `psa_noise_fit` → `psa_div_shift`) | 2,160 B (card read below `psa_frame_pass`) |
| `merge_worker`, module stack at the deepest firmware call | 4,488 B (tick count in `adv_ticks_us`, called from `psa_noise_estimate`); card read 4,400 B | 2,160 B (card read, `nx_read_current`) |
| `merge_worker`, worst with the 2,048 B firmware reserve | 6,536 of 7,168 B | 4,208 of 7,168 B |
| `menu_watcher` | 8 B (+ 2,048) | unchanged |
| `lx_worker` | 320 B (+ 2,048) | 328 B (+ 2,048) after the power-off poll of the card fault test (`lens_exif_rewrite` +8 B) |

No recursion and no dynamic frame on any task path (166 functions and 27 firmware addresses
reachable from `merge_worker`, 24 and 12 from `lx_worker`).

**Changes.**

- `ps_align.c`: the two 64-entry `int64_t` noise-fit point arrays of `psa_noise_estimate`
  (1 KiB of its 1,184-byte frame) are arena scratch (`psa_ctx.bin_x`, `bin_v`, counted in
  `psa_scratch_bytes`). `arena_need` +1,152 bytes, `arena_peak` unchanged (the merge, not the
  alignment scratch, sets the peak); core text 65,029 → 65,053 bytes (`ps_align.o` +24).
- `output.c`: `merge_write_image` keeps the first frame's `struct merge_metadata` (1,109
  bytes) and the legacy TIFF header (1 KiB, `_Alignas(64)`, which also made the frame realign
  the stack) in module statics. Its frame went from 2,560 + 56 to 368 bytes; it runs only on
  the merge worker, one call at a time, like the existing `merge_extra` and
  `merge_series_scratch`. Module file −128 bytes, BSS +2,176 bytes.

**Emulator high-water mark.** `emu/stack_hwm.sh` paints 64 KiB below the stack pointer
before each core entry of the `emu/` burst and reads back the deepest written word. `fast`
and `adaptive`, scale 1 and 2, 4, 8, 16 and 32 frames, cortex-a9 image on `-M vexpress-a9`
and cortex-a7 image on `-M virt` (32 runs, all `PS_OK`):

| entry | before: measured / static | after: measured (a9 / a7) / static |
|---|---:|---:|
| `ps_job_prepare` | 32 / 32 B | 32 / 32 / 32 B |
| `ps_align` | 1,808 / 1,840 B | 1,340 / 1,376 / 1,376 B |
| `ps_merge` | 1,544 / 1,544 B | 1,544 / 1,544 / 1,544 B |

The value is the same in all 16 cases of a run: no frame size depends on the frame count,
scale or algorithm, and the deepest chains are on paths every case takes. Measured never
exceeds the static bound, which supports the frame sizes and call graph the static check
uses for the core. The camera glue (card reads through the firmware) cannot run in the
emulator; its part is static only. The camera-width burst of `emu/yield_gap.sh` (8256 ×
640, default grid, cortex-a9 image on the cortex-a7 `virt` machine, which has a timer, so the
tick callbacks run too: `fast` ×4, `adaptive` ×8, `fast` ×16 at scale 2, `adaptive` ×16 at
scale 2) printed `ps_job_prepare` 32, `ps_align` 1,376 and `ps_merge` 1,544 B in every case,
equal to the static bound; its hashes and yield intervals are those of a normal run.

**Checks.** `check_core.sh` OK. `ctest` 25/25, 0 warnings. `emu/run.sh`: bit-identical to
the host on the three runs, every RGB, mask and field hash unchanged (only `arena_need`
moved). `camera_glue_harness/run.sh` (`COMPARE=1`, both CC0 NEFs): output identical to the
previous tree apart from the arena figure, all checks OK; legacy TIFF, DNG and JPEG from
`Z72_0031.NEF` (harness modes `tif`, `dng`, `jpeg`): header bytes and pixel hashes
identical to the previous tree. Real-data regression (`scripts/realdata_regression.sh`, 7 cases on CC0 Sony A7R III and
Pentax K-3 III / K-1 sets): `realdata: OK`, log and `results.tsv` identical to the previous
build. Synthetic subset (`eval --small --seed 2`, 4/8/16/32 frames, chart and image scenes,
ISO 100 and 1600, pixel-shift and handheld patterns, `fast`, `adaptive`, `handheld`: 96
rows): every metric identical to the previous build (timing columns excluded).

## Sanitizers and fuzzing

Host-only memory-safety and undefined-behaviour checks of the camera glue, the core, the
desktop reader and the lens_exif plugin (tool README, "Sanitizers and fuzzing"). Nothing was
built for or loaded onto a camera. Run on 2026-12-13 on an M1 (Apple clang 17 for the
sanitizer builds, Homebrew clang 23 with libFuzzer for the fuzz targets).

**Sanitizer runs.**

| run | result |
|---|---|
| ctest, `address,undefined` | 26/26 pass; before the fixes 4 UBSan reports, all in `ps_affine_fit` (below) |
| ctest, `integer,implicit-conversion,undefined` | only intended modular arithmetic (hashes and random generators, 128-bit helpers in `core/ps_lens.c`, bit buffers in `nef_io.c`, tick difference, angle index); `smoke_eval_16_motion` hits its 300 s timeout under this instrumentation on a loaded machine, it passes in the other builds |
| camera glue harness, `COMPARE=1 FRAMES=4`, both CC0 NEFs | every check OK (read test 0 mismatches, robustness, series, alignment status); pixel hashes equal the reference ones (`819e782fb91664b1`, `81e2a6a3301cc419`, `7c1092be1178b1cb`, `5dcf83c0cbd1e5ab`) |
| lens_exif harness (its default ASan + UBSan build), both CC0 NEFs | 124 checks OK, 0 failures |
| real-data regression, ASan + UBSan binary | 7 cases OK, per-frame figures identical to the Release run |

**Fuzz targets** (libFuzzer + ASan + UBSan, seeds from the two CC0 NEFs; a first round of
50 min per target, then 25 min per target with the fixes and the grown corpora):

| target | executions | coverage (edges) | findings |
|---|---|---|---|
| `fuzz_camera_nef` (2 processes, one with `FZ_DIFF=1`) | 1.6 M + 4.0 M, then 2.5 M | 1,211 → 1,272 | none; camera and desktop rows never differed |
| `fuzz_nef_io` | 0.28 M + 3.3 M, then 4.9 M | 643 → 758 | 1 (white balance, below) |
| `fuzz_lens_exif` | 0.79 M, then 1.6 M | 222 → 226 | none |
| `fuzz_lens_shot` | 20.3 M, then 18.8 M | 250 | none |
| `fuzz_dng` | 0.85 M, then 0.43 M | 509 → 513 | none (the cursor wrap below was found by review of the size arithmetic) |

Source coverage of the camera corpus: `merge_read_tags` 98 %, `merge_ca_read` 96 %,
`merge_read_layout` 94 %, `merge_read_note` 91 %, `adv_read_rows` 98 %; `nefx_expand_note`
only 38 % (the seeds' MakerNote rarely passes its first checks).

**Defects and fixes.**

- `core/ps_align.c` `ps_affine_fit`: `dbx << 17` and `edx << 17` on negative `int64_t`
  (undefined in C11). Now multiplied by 2^17. The cortex-a9 code of `ps_align.c` is
  byte-identical before and after, so no output changed.
- `core/ps_dng.c` `dng_entry`: the out-of-line data cursor was 32-bit. With 2^29 strips
  (for example 1 × 2^29 pixels, one row per strip) the two strip arrays wrapped it,
  `ps_dng_header_bytes` returned 604 bytes and `ps_dng_begin` wrote far past the scratch
  buffer (ASan heap-buffer-overflow in `dng_ent_strips`). Not reachable from the camera or
  the tool (fixed 8256 × 5504 or 16512 × 11008, 64 rows per strip). The cursor is now
  summed in 64 bits and an entry past 4 GiB refuses the header (`tests/test_fuzz_regress.c`).
- `src/nef_io.c`: MakerNote 0x0c white balance levels far apart (for example R
  0xffffffff/1) overflowed the double-to-`uint32_t` Q10 conversion (UBSan
  float-cast-overflow), giving a nonsense AsShotNeutral. The reader now applies the camera
  glue's range (each level within 1/8–8, red and blue at most 4 × green) and refuses the file
  otherwise, as `merge_read_note` does (`test_wb_range` in `tests/test_nef_io.c`).

Output: emulator hashes (cortex-a7, cortex-a9, vexpress-a9) bit-identical to the host and
equal to the README values, harness hashes unchanged, real-data aligned counts and shifts
unchanged, ctest 26/26 in Release, `check_core.sh` OK (`ps_dng.o` 2,957 → 3,001 bytes).

## Camera safety test battery

Card and power faults, module image and start-up labels, emulated camera boot and static
analysis, run with the stack and sanitizer passes above; full description, how to run each
test, residual risks and the recommended first use on a camera: SAFETY.md. Results after
integrating every fix (2026-12-13):

| test | result |
|---|---|
| card and power faults, `FULL=1` | 216 merge scenarios, 0 failures, no hang, no write-capable access to `\DCIM\`, source NEFs unchanged; `lens_exif` power-loss and fuzz modes 0 failures |
| module image (`scripts/module_image/run.sh`) | 729,484-byte file, image + BSS 6,622,284; loader rules, 11 corrupted copies refused; start-up labels of 41 features × 36 languages on Cortex-A7 and A9, hash `f3254885` |
| lens_exif harness / rewrite fuzz | 0 failures / 500 cases, 0 failures |
| static analysis gate | passes |
| `check_stack.sh` | `merge_worker` 4,208 of 7,168 B, `lx_worker` 328 B (the new power-off poll) |
| camera glue, emulator, ctest (29/29, also under ASan + UBSan) | every hash unchanged |
| real-data regression, synthetic subset (96 rows) | identical to the run before the battery |

Changes to the camera code from this battery: the stale `.TMP` cleanup in
`merge_output_paths`, the arena fallback to pool 1 (`advanced.h`), and in `lens_exif` the
power-off poll before each write, the sector-boundary guard and the size check before the
append. None changes a merged pixel.

## What is not verified

- Brightness equalisation was measured only on synthetic drift (a gain per frame and
  channel). Rolling-shutter flicker that changes along the rows of one frame, offset (black)
  drift and colour shifts that depend on brightness are not modelled; a gain per frame
  averages them. No real Z 7II series with flicker was available.
- Clipping was measured on single NEFs (gallery and lab shots), not on a pixel-shift series,
  and the clip-aware merge only on synthetic over-exposed bursts. The opt-in local motion
  search does not test clipping in its block search. Imaging Resource's lab shots carry no
  12-bit or High Efficiency files; those modes stay rejected.
- The affine fit precision was checked on the solver (random node sets) and on synthetic
  translations; the eval matrix has no rotation, so the gain on rotated or tilted real series
  is measured only by `test_core_align` and on the K-3 III slopes. Node sets that the old
  solver refused (clustered or banded texture) are now fitted as affine and extrapolated to
  the frame corners; IRLS and the 1/16 slope limit are the only guards there.
- The cost of the extra yields on the camera. Each one is `merge_sleep(1)`, whose tick length
  is not measured. A merge now yields about every 16 M instructions (up to 49,423 times for
  16 frames at scale 2). If one tick is long, `MG_POLL_WORK`/`PSA_POLL_WORK` can be raised:
  the interval scales with it.
- Nothing ran on a Z 7II or in a Z 7II firmware emulator (the Cortex-A emulator runs only the
  core). Camera speed, memory headroom and card
  throughput are unknown for every mode, including `legacy` against its published 4/8 min.
- No real Z 7II pixel-shift NEF series exists for these tests; real-sensor alignment is
  checked only on other bodies' CC0 series wrapped into Z 7II NEFs ([Real-data alignment
  regression](#real-data-alignment-regression)), and image quality not at all on real data. The bench input is four copies of
  one NEF (zero displacement), and every quality figure is against synthetic ground truth
  with an approximate noise model. Sections 2–5 use a single seed; the held-out check adds seeds 2–6 and a second image scene, still synthetic, at 8 and 16 frames only
  (4 and 32 frames, the full size and the ±8/±24 px handheld runs were not re-checked).
- The causes of the high-ISO loss and of the scale-1 drop at 16/32 frames were isolated
  (gaps G2 and G3), but only on synthetic data.
- The alignment noise cap uses published measurements of one Z 7II at each ISO, not of the
  camera at hand, and was checked only on other bodies' frames (Sony A7R III, Pentax K-3 III)
  wrapped as Z 7II NEFs. The trigger (a quarter of the nodes) and the factor 4 were set on
  those cases and on the synthetic matrix. The merge's own model has only its slope capped
  (α ≤ 4 × the profile), so on such scenes it can still be up to about 8 times the real noise
  (K-3: 14.0 against 1.7–2.6 from frame pairs), and β is not capped.
- Ghosting on real moving content is checked only on K-1 (clouds, river, bare branches, a
  drifting series that is not a pixel-shift pattern). The K-3 and Sony series are static, so
  no real pixel-shift series with moving foliage was available. On static real scenes with
  little texture the robustness rejects samples through `rob_s1` (Sony static mask 236 of 255,
  [Merge noise cap](#merge-noise-cap)); the two variants that remove it cost 0.4 dB of motion
  PSNR on the synthetic matrix ([Small fixes](#small-fixes)), so this is not changed.
- β comes from the darkest blocks. It is an upper bound: right where the
  frame has flat dark areas, not resolvable (floor 0.25 DN²) where the darkest areas are
  hundreds of DN above black, and still too high where the darkest areas are textured
  (image scene ISO 100: 162 against 3.4). The Z 7II NEF has no optical-black samples, and a
  real read-noise calibration (dark frames per ISO) has not been done.
- The motion test of G1 was tuned and measured on one chart and one image scene with
  synthetic motion (leaves, water, car, person, cloud shadow). On real scenes, a transient
  object seen by only one frame of a same-site pair vetoes both frames of that pair at that
  place (fewer samples, more noise there); this was not measured on real data.
- The second frame buffer of G1 raises the `adaptive` arena by 2–2.5 MB. The camera glue
  falls back to `motion_pairs = 0`, and below about 12 MiB of free pool 0 to an error, but
  the free heap in the merge menu on a real camera is still unknown.
- Section 1 ran on an idle machine (spread under 1 %); the merge times in sections 2–5
  and in the sections on the changes were taken on a shared, loaded machine, where differences under
  about 2× between core modes in one run are within the observed noise.
- `reference` alignment error is measured only at the image centre.
- Periodic texture over the whole frame can be accepted at a wrong period (up to 53 px in
  `handheld` on crossed gratings); there is no plausibility check against the nominal offset
  ([Small fixes](#small-fixes)).
- DistortionCorrection Off (byte 4 = 2) and 3 were tested only on synthetic NEFInfo blocks;
  no NEF with those values was available.
- The local motion search was tuned and measured on the same two synthetic
  scenes, one seed. Its cost on the camera is unknown: the emulator burst is static, so no tile
  moves there and its instruction count does not include the search on moving content. It finds
  rigid translations only; it gave nothing on the image scene's motion, and on held-out seeds it
  costs 0.1–0.3 dB there at ISO 100. It is opt-in and the camera module does not use it.

## Files in `results/`

| file | content |
|---|---|
| `bench_real4_null_run{1..3}.{json,csv}` | section 1: the three bench runs without storage, current code, idle machine |
| `bench_real4_write.{json,csv,txt}` | section 1: the bench run with the DNG written (and deleted) |
| `bench_real4_load.txt` | `uptime` load averages before and after each of those bench runs |
| `bench_real4_null_run{1..5}_firstround.{json,csv}`, `bench_real4_write_firstround.*` | the bench of the first core version (loaded machine) |
| `heldout_runs.csv` | all 240 held-out validation runs, one row per run and mode or feature-off variant (`adaptive-nolocal`, `-nobeta`, `-nog1-nolocal`, `-nodtrfloor`; the same for `handheld` on the handheld pattern) |
| `heldout_summary.csv` | per configuration, mode and metric: mean, sd, min, max over seeds 2–6, and the seed-1 value |
| `heldout_ablation.csv` | per feature, configuration and metric: gain with the feature minus without it, mean, sd, min, max over seeds 2–6, and seed 1 |
| `eval_small_chart.{json,csv}` | section 2, 24 runs, after the gap fixes (columns `psnr_bl_db`, `noise_alpha`, `noise_beta`) |
| `eval_image16.{json,csv}` | section 3, 8 runs, after the gap fixes |
| `eval_handheld_pattern.{json,csv}` | section 4, 7 runs, after the gap fixes |
| `eval_full16.{json,csv,txt}` | section 5, after the gap fixes |
| `eval_small_chart_oldcore.{json,csv}`, `eval_image16_oldcore.*`, `eval_handheld_pattern_oldcore.*` | the same runs with the core before the gap fixes, measured with the current tool (PSNR-BL, new MTF50 fit), for like-for-like deltas |
| `eval_full16_oldcore.{json,csv,txt}` | section 5 with the first core version and the old tool (old MTF50 fit, no PSNR-BL) |
| `betafix_matrix.csv` | `adaptive` and `handheld`, every run of sections 2–4, before and after the dark-signal β fit: β, PSNR (all, static, motion, BL), MTF50, alignment, ghosting |
| `motion_local_matrix.csv` | `adaptive` and `handheld` before and after the local motion search, every run of sections 2–4 plus 20 motion runs (4/8/16/32 frames, ISO 100/1600, chart and image, both patterns), with `reference` |
| `motion_ablation.csv` | the robustness experiments of [Local motion compensation](#local-motion-compensation) and the `reference` ablation (S switch, fallback, global flow) |
| `align_noise_cap.csv` | Alignment noise cap: per variant (cap always on with K = 2, 4, 8; cap when starved, kept), mode and metric, the change against the core without the cap over the 360-run synthetic matrix (mean, worst configuration mean over seeds 1–3, worst run) |
| `merge_noise_cap.csv` | Merge noise cap: mask statistics per real-data case and variant (no cap, α cap kept, α and β caps with K = 4, 2, 1, the `rob_s1` diagnostic), and the synthetic changes of the rejected β cap over the 360-run matrix |
| `gapfix_steps.csv` | `adaptive` per step for every small-chart and image run: before, G2 alone (rejected), G1 alone, G1 + G2 (final) |

In the CSV files, the `run` column encodes the frames, scale, ISO and motion flag
(`f16_s2_iso1600_m1`).

## Changelog

All on 2026-12-11, in this order; each step was accepted on the whole eval matrix of
sections 2–4 (no configuration loses more than 0.3 dB, alignment and MTF50 not worse).

1. First version of `ps_core` (`fast`, `adaptive`, `handheld`), desktop modes `legacy` and
   `reference`, bench and eval.
2. Gap fixes G1 (same-site motion veto), G2 (noise model, D_tr floor, flat-area kernel), G3
   (band-limited truth in the tool). `ps_params.motion_pairs` added (default 1).
3. Dark-block noise constant β.
4. Local motion search in the robust modes.
5. Held-out validation on seeds 2–6 and `Z72_0027.NEF`; bench re-run on an idle machine.
6. Local motion search made opt-in (`ps_params.local_motion`, default 0), because it did not
   hold on held-out data.
7. (2026-12-12, tool only, merge output unchanged) `wrap` command, `merge --align-report`
   and `scripts/realdata_regression.sh`: real-data alignment regression on CC0 Sony and
   Pentax pixel-shift raws; reproduces the K-3 alignment failure.
8. (2026-12-12, merge output unchanged) No silent single-frame output: `ps_job.frames_aligned`
   (set by `ps_align`); the camera fails with `MERGE_ALIGN_ERROR` and its own label when no
   frame besides the reference aligns, and saves with "Saved, not all frames aligned" when
   some do; desktop `merge` exits 3 in the first case and reports `frames_aligned` in
   `--bench-json`/`--bench-csv`. Emulator hashes, full-set harness hashes and the real-data
   regression counts unchanged (CAMERA_INTEGRATION.md, "Alignment status").
9. (2026-12-12, camera glue only, merge output unchanged) Robustness checks: memory
   pre-flight before any card access, every frame's ISO, exposure time, aperture, focal
   length and lens checked against frame 0 (`MERGE_SERIES_ERROR`), distinct memory, card
   read and series labels, no "Saved without lens CA" for the advanced formats, and the
   progress line now says that leaving the screen cancels. Harness and emulator hashes
   unchanged (CAMERA_INTEGRATION.md, "Robustness").
10. (2026-12-13, merge output unchanged) Bounded yield and cancel interval. Both passes poll
    `hal.yield` and `hal.cancelled` per 16.8 M instructions of estimated work instead of
    once per band. The longest interval at camera size went from 0.5–4.7 G to 22–29 M
    instructions. `emu/yield_gap.sh` and the interval lines of `emu/run.sh` measure it. All
    emulator and harness hashes are unchanged ("Yield and cancel interval").
11. (2026-12-13) Alignment noise cap: the ISO fallback is now a cited Z 7II noise profile, and
    the alignment line is capped at 4 times it when fewer than a quarter of the nodes pass
    the texture test. K-3 III real-data cases 0/3 → 3/3 aligned; synthetic matrix and harness
    hashes unchanged; emulator `adaptive` RGB and field hashes changed through the fallback
    ("Alignment noise cap"). `merge --align-report` gains `align_alpha`, `align_beta` and
    `align_capped`.
12. (2026-12-13) Merge noise cap: the slope α of the merge's noise model is capped at 4 times
    the Z 7II profile. K-3 III real data α 14.5–18.3 → 14.0, robustness mask in static areas
    unchanged; synthetic matrix identical; a β cap was rejected (static PSNR up to −0.19 dB).
    `merge --align-report` gains `fit_alpha`, `fit_beta` and `noise_capped` ("Merge noise
    cap").
13. (2026-12-13) Clip level: measured at 16383 on public Z 7II NEFs (PRIOR_ART.md F1 closed).
    The merge writes exactly 65535 where every sample clipped and keeps clipped samples out
    of the motion tests; `synth`/`eval --exposure`, `tests/test_clip.c`. All hashes on
    unclipped input unchanged ("Clip level").
14. (2026-12-13) Frame brightness (PRIOR_ART.md F2 closed): per-frame, per-channel gains from
    the median ratio of 64 × 64 px block means, applied to the frame rows in the merge and,
    through a running green gain, in the node search; `synth`/`eval --gain-jitter`,
    `--gain-jitter-colour`, `--offset-jitter`, `eval` coverage column, `--align-report` gains,
    `tests/test_gain.c`. 3 % drift: `adaptive` +0.1 to +2.4 dB, `fast` +0.1 to +4.0 dB; no
    drift: emulator and harness hashes unchanged ("Frame brightness").
15. (2026-12-13) Affine fit precision (PRIOR_ART.md F4, F5 closed): `ps_affine_fit` demeans
    positions and displacements on their weighted means and solves a 2 × 2 system with
    slopes in Q24; `tests/test_affine_fit.c` (double oracle). Solver corner error at most
    0.003 px (before up to 0.072 px on grids and 45 px on sparse sets), no unexpected
    translation-only fallback; `fast` unchanged, emulator `adaptive` hashes changed ("Affine
    fit precision").
16. (2026-12-13, merge output unchanged) Small fixes (PRIOR_ART.md F9, F10, F11, F13, F14,
    F15, F16 closed, F7 reference part, F6 documented): DNG patent notice, LensInfo 0/0,
    DistortionCorrection Off drops the warp, the desktop `reference` uses the cited profile,
    exact packed strip size, `wrap` white from `linear_max`, relative pivot in `lenscal`,
    series check in the desktop `merge`; new tests `test_noise_cap` and
    `test_ica_oscillation`. Emulator, harness and synthetic hashes unchanged; Sony mask, K-1
    frame and profile reduction investigated and not changed ("Small fixes").
17. (2026-12-13, merge output unchanged) Task stack budget (PRIOR_ART.md F17 closed):
    `scripts/check_stack.sh` (static bound of the three 8 KiB native tasks, opt-in ctest
    `-DZ7PS_STACK=ON`), `emu/stack_hwm.sh` (painted stack in the emulator); noise-fit points
    in the arena, `merge_write_image` metadata and TIFF header in module statics. Deepest
    card read of the merge worker 4,400 → 2,160 B of module stack ("Task stack budget").
18. (2026-12-13, output unchanged) Sanitizer builds and libFuzzer targets for the camera glue
    reader, `ps_lens_shot_parse`, `nef_io.c`, lens_exif and `ps_dng.c`: signed shift in
    `ps_affine_fit` replaced by a multiplication (same cortex-a9 code), 64-bit data cursor
    in `ps_dng.c`, white balance range check in `nef_io.c`; `tests/test_fuzz_regress.c`,
    `test_wb_range`. All hashes unchanged ("Sanitizers and fuzzing").
19. (2026-12-13, output unchanged) Static analysis (clang-tidy, cppcheck; gate
    `scripts/static_analysis.sh`, STATIC_ANALYSIS.md): white level above 16383 refused in
    `ps_job_prepare` with accumulator bounds as static assertions (`test_accum_bound`),
    `wrap --order` range check, PGM size limit, `synth.c` allocation check.
20. (2026-12-13, output unchanged) Card and power fault harness
    (`scripts/card_fault_harness`): stale `.TMP` files deleted and their names reused;
    `lens_exif` polls power-off before each write and refuses a pointer across a sector
    boundary.
21. (2026-12-13, output unchanged) Module image and start-up label check
    (`scripts/module_image`), lens_exif rewrite fuzz; `lens_exif` refuses an Exif IFD whose
    rewrite would not fit before appending anything.
22. (2026-12-13, output unchanged) Emulated camera boot test (`emu/boot`), host loader fuzz
    (`scripts/host_loader_fuzz`, default ctest); arena falls back to pool 1 when pool 0 is too
    small (measured in the emulated camera). Battery summary and first use: SAFETY.md.
