# Advanced pixel shift and lens metadata (Nikon Z 7II)

**Experimental. Built and tested on the desktop and in emulation. On a camera, one
16-shot series and one merge to the standard DNG have worked
([camera tests](SAFETY.md#7-first-boot-series-and-merge-on-a-camera)); the advanced formats
have not run on one.** Target: Nikon Z 7II, firmware C 1.70 (Exif Model `NIKON Z 7_2`, raw 8288 x 5520,
image area 8256 x 5504 at left 16 / top 8, RGGB, 14-bit, black 1008). Other bodies are
refused.

What this adds to z7ii-extensions:

- **"DNG advanced: fast" and "DNG advanced: adaptive"** rows in the pixel-shift merge
  **Output format** page. They run `ps_core`, a freestanding integer merge (sub-pixel
  alignment with an affine plus local field, structure-tensor kernels, motion robustness)
  and write a LinearRaw DNG. The four legacy formats stay the default. They place every frame at its
  planned position and can say when a frame was taken somewhere else (not reliably in dim,
  plain or noisy scenes).
- **Lens metadata in that DNG**: serial numbers, Artist/Copyright, LensInfo, and for the
  Viltrox AF 35mm F1.2 LAB Z and AF 14mm F4.0 Air Z normalised lens names plus Lensfun-based
  DNG opcodes (currently a WarpRectilinear2 distortion correction for the 14 mm).
- **`lens_exif`**: an opt-in Photo Shooting Menu setting, "Viltrox lens name in NEF" (off by
  default), that writes the standard Exif LensMake/LensModel of those two lenses into each
  saved NEF. It never writes the Nikon MakerNote.
- **`tools/z7ii_pixelshift`**: a desktop tool that runs the same merge sources on Z 7II NEFs,
  with synthetic bursts, quality metrics, benchmarks, lens calibration and a Cortex-A
  emulator run of the core.

| Document | Content |
|---|---|
| [../../ARCHITECTURE.md](../../ARCHITECTURE.md) | Upstream pixel-shift capture and merge code, and what this branch adds |
| [DESIGN.md](DESIGN.md) | `ps_core` algorithms, data flow and parameters |
| [CAMERA_INTEGRATION.md](CAMERA_INTEGRATION.md) | Camera glue: menu rows, reader, memory, checks |
| [RESULTS.md](RESULTS.md) | Benchmarks and synthetic-ground-truth evaluation |
| [LENS_METADATA.md](LENS_METADATA.md) | Viltrox lens identification, `lens_exif`, DNG lens tags and opcodes |
| [LENS_CALIBRATION.md](LENS_CALIBRATION.md) | Measuring lens vignetting, TCA and distortion on the Z 7II |
| [EMULATION_Z7II.md](EMULATION_Z7II.md) | Emulator status and plan (qemu-expeed) |
| [STATIC_ANALYSIS.md](STATIC_ANALYSIS.md) | Static analysis, sanitizers, fuzzing, integer ranges and stack |
| [SAFETY.md](SAFETY.md) | Camera safety test battery: what is tested, results, residual risks, first use on a camera |
| [../../tools/z7ii_pixelshift/README.md](../../tools/z7ii_pixelshift/README.md) | Desktop tool: build, commands, tests |

Licences: the code is MIT. The lens table (`extensions/plugins/pixel_merge/core/ps_lens_db.h`)
contains data derived from the Lensfun database under CC BY-SA 3.0; see
[NOTICE](../../NOTICE).
