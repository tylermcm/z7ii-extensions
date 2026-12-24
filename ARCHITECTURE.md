# Pixel shift in z7ii-extensions (Nikon Z 7II, firmware C 1.70): architecture (reference commit `3fa532f`, v0.33.0)

This describes the upstream code as found at commit `3fa532f5b5ffed6bdbecb805f6b612efd6515eb`
(branch `main`, "release: prepare v0.33.0"), and what branch `advanced-pixel-shift` adds.
Line numbers refer to that commit. The only target is the Nikon Z 7II with firmware C 1.70. Firmware addresses are the ones
already used in the code; none were added on this branch.

## 1. Overview

```
extensions/plugins/pixel_shift/   capture: menus, settings, IBIS (BodyVR) commands, calibration, NEF note
extensions/plugins/pixel_merge/   in-camera merge: gallery, alignment, accumulation, TIF/NEFX/JPEG/DNG writers
extensions/sdk/                   SDK: firmware ABI, features registry, NEF/TIFF helpers, storage, tasks
host/                             loader patched into the C 1.70 firmware (loads Z72APP.BIN / Z72SLV.BIN)
tools/                            firmware/module build scripts, Parsek NEFX (Rust, desktop merge), QEMU slave test
```

- **Module format.** `extensions/tools/module.py` builds each module from an ELF.
  - Header: 64-byte `Z72M` (master) or `Z72S` (slave) header with CRC32.
  - Relocations: `R_ARM_ABS32` only.
  - Size limits: 4 MiB file, 12 MiB image plus BSS.
  - The host loader (`host/host.c` `extension_boot` → `worker` → `load` → `read_module`) loads `B:\Z72APP.BIN` (SD) or `A:\Z72APP.BIN` (CFexpress), relocates it, cleans the caches and calls `z72_main(&api)`.
- **Features.** Each feature is a `struct z72_feature` (`sdk/core/features.h:64-110`) listed in `FEATURES` in `extensions/build_modules.py`. Pixel shift is `z72_pixel_shift` (`plugins/pixel_shift/capture.c:734`) and merge is `z72_pixel_merge` (`plugins/pixel_merge/job.c:158`).
- **Compiler.** clang `--target=arm-none-eabi -mcpu=cortex-a9 -mthumb -mfloat-abi=soft -Os -fPIC -ffreestanding -fno-builtin`, linked with `ld.lld --no-undefined`. There is no libgcc or compiler-rt, so no runtime division and no floating point.
  - The SDK itself executes `udiv` (`sdk/core/subject_af_types.h:20`, `sdk/menu/photo_af_dial.c:87`), so the master cores very probably have hardware divide (Cortex-A7, as qemu-expeed models EXPEED 6). This is not verified on hardware.
  - NEON/VFP is never enabled or used anywhere.
- **Firmware ABI.** Fixed C 1.70 addresses are called through `CALL`/`FN` macros (`host/platform.h`). Hooks check instruction words before patching (for example `prepare()` in `pixel_merge/job.c:150-153`).

## 2. Capture (`extensions/plugins/pixel_shift/`)

| File | Role |
|---|---|
| `capture.c` | Feature object, tasks, state machine, release, IBIS position commands, series capture |
| `pixel_shift_vr.h`, `ibis_grid_vr_queue.h` | BodyVR queue access: D7 position write (opcode 0xf1f1), telemetry read (0xf040) |
| `pixel_shift_capture_settings.h` | Forces 14-bit (0x0507=1), uncompressed (0x0506=0), silent (0x057a=1), single release; restores them afterwards |
| `calibration*.h` | In-camera IBIS calibration: registration, fit, drift, rounds, CSV trace |
| `nef.c`, `pixel_shift_nef_note.h` | Rewrites each NEF's MakerNote after the series (tags 0x51, 0x56 group/frame, 0x5e mode) |
| `menu.c`, `settings.c` | Menu rows and `PIXELDEV.CFG` persistence |

### Call flow
1. `pixel_shutter_event` (capture.c:102) takes the full press and moves the state IDLE → STARTING → RUNNING.
2. `pixel_worker` (capture.c:531) runs, in order:
   - `pixel_wait_capture` (start delay)
   - `pixel_settings_prepare`
   - `wait_baseline`
   - `pixel_capture_ready(1)`
   - `pixel_capture_with_review_deferred` → `pixel_capture_series` (capture.c:439)
   - per frame: D7 `send_position` → `wait_position` → `pixel_take_frame` (capture.c:309)
   - `center_request`
   - `restore_d2`
   - `pixel_settings_restore`
   - `pixel_nef_tag` for each file
3. `pixel_capture_worker` (capture.c:286) does the native release (0x103ba6eb) when `pixel_job` goes 1 → 2.

### Shift sequence
- Positions are in D7 units: 1 px = 21 units on X and 18 on Y. The default half steps are X=11 and Y=9, so the X half step is really 11/21 ≈ 0.524 px going 0→11 and 10/21 ≈ 0.476 px going 21→31.
- 4 shots: grid 0..3 = (0,0), (21,0), (21,18), (0,18).
- 8 shots: the same four positions twice.
- 16 shots: column order `pixel_grid_index` = {0,12,15,3, 4,8,11,7, 1,13,14,2, 5,9,10,6} (`sdk/core/pixel_grid.h`).
- 32 shots: the 16 grid positions twice.
- The NEF frame number is grid + 1. No commanded or measured offsets are stored in the NEF. The merge reads MakerNote 0x54 (a firmware position record) when it is present.

### Other details
- **Timing and cancellation.** Polling with sleep 0x103dc539 and tick 0x1062e59d; there are no timer callbacks. The frame timeout is 15 s. `pixel_cancelled()` checks power-off, leaving live view, and mode OFF.
- **Sensor calibration.** None at pixel level: no dark frame, flat field or defect map. "Calibration" in this repo always means IBIS target calibration.
- **Measured IBIS accuracy.** These are the upstream author's measurements. `docs/pixel-shift.md` and `docs/pixel-shift-measurements.md` report positioning errors of 0.03–0.21 px, and 16-shot RMS of 0.08–0.17 px.

## 3. In-camera merge (`extensions/plugins/pixel_merge/`)

### Call graph
- **Opening the merge menu.** `z72_pixel_merge_open` (menu.c:345) → `merge_reserve` (job.c:92) → `merge_gallery_reset` → `merge_scan`. The worker then runs `merge_gallery_scan` (gallery.c:128).
- **Picking a format.** `merge_menu_start` (menu.c:402) → `merge_output` (job.c:111). The worker task `merge_worker` (job.c:32) then calls `merge_write_image` (output.c:543), which:
  1. Runs `merge_prepare` (output.c:170) for each frame. This reads the layout and the MakerNote: crop 0x45, black 0x3d, WB 0x0c, position 0x54, format 0x93/0x96. All frames must have the same orientation, card and black levels. Exposure, ISO and WB are not checked.
  2. `merge_output_paths` → `X:\Synthesis\PSnnnnnn.<ext>` via `.TMP`.
  3. `nx_alloc` workspace, then `merge_huffman` (lossless tables).
  4. `merge_align` (output.c:428) → `merge_probe_source` / `merge_probe_band` (alignment.h:57) → `merge_select_fit` (alignment.h:116).
  5. Writes the header: `nefx_write_header`, `merge_dng_header`, `merge_jpeg_header` or `merge_tiff_header`.
  6. Band loop (output.c:643-687). For each band of 8 source rows:
     - zero the band;
     - for each frame, `merge_read_aligned` (output.c:467) and `merge_accumulate` (pixels.h:19);
     - `merge_ca_band` (lateral CA correction);
     - the format writer;
     - `merge_write` (128 KiB chunks).
  7. Close, rename (0x105beb5b), free.

### Algorithm, as implemented upstream
- **Alignment.** One global translation per frame, in 1/16 px.
  - Samples come from one green phase in only the first 64 bands, i.e. the top 512 rows (about 9% of the image).
  - Each frame is fitted with a single linearised Lucas–Kanade step per tile (8 tiles), accepted by consensus vote.
  - The result is clamped to ±0.5 px around the nominal offset and seeded by the 0x54 record. Corrections of 1/16 px or less are set to zero.
- **Reconstruction.** Each frame adds its native Bayer sample to the matching channel of the output site, with equal weights.
  - The fractional correction is a bilinear interpolation between same-colour neighbours 2 px apart.
  - At 16 and 32 frames, each half-pixel phase is an independent 4-frame sub-image interleaved into the 2× grid.
  - There is no demosaicing (the four positions give full RGB), no noise weighting, and no motion detection.
- **Colour.**
  - TIFF/JPEG: black, then WB times a white gain (Q10), then a fixed camera→sRGB matrix (Q12, applied with `>>10`), then an sRGB LUT.
  - DNG: LinearRaw 16-bit RGB with the Adobe Z 7II ColorMatrix1, AsShotNeutral, and BlackLevel/WhiteLevel ×4.
- **Memory.** Bands of 8 rows; about 11 MB peak at 32 frames.
- **I/O.** Synchronous, single worker. For more than 4 frames each frame's file is reopened for every band.
- **Tasks.** `merge_worker` runs on affinity 2 and `menu_watcher` on affinity 1. Cancellation is checked with every core yield (about every 17 M instructions of estimated work, longest measured interval 29 M, see docs/advanced-pixel-shift/RESULTS.md) and before every frame read: `merge_stop_requested` = cancel flag, or powering off, or the menu is no longer current.

### Timing published by the project
These are the project's own figures, not measurements made on this branch:
- 4 frames: TIF 74.411 s, NEFX 75.011 s.
- 16 frames: about 4 min for JPEG and about 8 min for DNG (test on 2026-12-01).

### Bottlenecks found by reading the code
1. Open, seek and close for every band of every frame when there are more than 4 frames.
2. Lossless decoding re-reads chunk tails, and the top 512 rows are decoded twice (once for alignment, once for the merge).
3. A fully serial read → compute → write pipeline.
4. Scalar zeroing of the whole band.
5. Byte-wise bit I/O in the JPEG and NEFX packers.

## 4. What `advanced-pixel-shift` adds

| Path | What |
|---|---|
| `extensions/plugins/pixel_merge/core/` | `ps_core`: portable freestanding merge. Alignment: green-quad patches, SAD + inverse-compositional LK, robust affine + local field, noise model. Merge: structure-tensor kernel classes with a weight LUT, robustness, reference fallback, band streaming. Streaming DNG writer (Z 7II Make/Model/UniqueCameraModel, D65 ColorMatrix1). `ps_lens`: lens table and DNG OpcodeList3 (FixVignetteRadial, WarpRectilinear2) for the Z 7II 3:2 frame; table generated from `tools/z7ii_pixelshift/data/` (Lensfun data, CC BY-SA 3.0, see `NOTICE`). |
| `extensions/plugins/pixel_merge/advanced.h` | Camera glue: the "DNG advanced: fast/adaptive" formats of the merge menu, reading the Z 7II NEF frames through the existing reader and file calls. |
| `extensions/plugins/lens_exif/` | Opt-in feature `z72_lens_exif`: after capture, writes standard Exif lens names for Viltrox lenses into Z 7II NEFs (IFD0 Model `NIKON Z 7_2` only), using only events and calls already in upstream code. |
| `tools/z7ii_pixelshift/` | Desktop tool for Z 7II NEFs only (any other body is refused, except as `lenscal` calibration input through LibRaw). CLI (`merge`, `synth`, `eval`, `bench`, `lenscal`, `licenses`); NEF reader and writer; `legacy` mode built from the upstream `alignment.h`/`pixels.h` unchanged; float `reference` mode (Wronski 2019 / IPOL 2023); synthetic bursts with ground truth; metrics; Lensfun-model lens calibration from Z 7II NEFs (or other full-frame raws); firmware-free Cortex-A emulation of the core (`emu/`). |
| `docs/advanced-pixel-shift/` | Design, results, camera integration, lens metadata and calibration, Z 7II emulation plan. |

The data flow and the algorithms are in `docs/advanced-pixel-shift/DESIGN.md`.
