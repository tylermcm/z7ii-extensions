# Static analysis, sanitizers and fuzzing

Scope: the sources this branch adds or changes and that run on the camera or read files:
`extensions/plugins/pixel_merge` (core and glue), `extensions/plugins/lens_exif`, the SDK change
in `extensions/sdk/core/nef_file.c` (`nx_insert_typed`) and the desktop tool
`tools/z7ii_pixelshift/src`. Everything here runs on the desktop (macOS); nothing is loaded on
a camera.

Tools (all opt-in, none needed for the normal build or `ctest`):

| Tool | Version used | Entry point |
| --- | --- | --- |
| clang-tidy (`clang-analyzer-*`, `bugprone-*`, `cert-*`) | Homebrew LLVM 23.1.7 | `tools/z7ii_pixelshift/scripts/static_analysis.sh` |
| cppcheck `--enable=all --inconclusive` | 2.23.0 | same script |
| AddressSanitizer + UndefinedBehaviorSanitizer, whole `ctest` suite | Homebrew LLVM 23.1.7 | CMake flags below |
| libFuzzer + ASan + UBSan | Homebrew LLVM 23.1.7, `ld64.lld` | `tools/z7ii_pixelshift/fuzz/run.sh` (tool README, "Sanitizers and fuzzing") |
| `-fstack-usage` with the module flags | Homebrew LLVM 23.1.7 | command below |

## Static analysis

`scripts/static_analysis.sh [WORKDIR]` builds two compile databases and runs both analysers on
them:

- camera units with the module flags of `extensions/tools/module.py`
  (`--target=arm-none-eabi -mcpu=cortex-a9 -mthumb -mfloat-abi=soft -Os -fPIC -ffreestanding
  -fno-builtin -std=c11`) and the include directories of `extensions/build_modules.py`:
  `pixel_merge/{job,gallery,menu,output}.c`, `pixel_merge/core/*.c`, `lens_exif/*.c`,
  `sdk/core/nef_file.c`;
- the desktop tool through the CMake compile database.

High-signal classes are gated: clang-analyzer `core`, `security`, `unix`, `optin.core`,
`optin.taint` (without the insecure-API advice for `fprintf`/`fscanf`/`memcpy`), cppcheck
`error` and `warning`. Each such finding must be listed in
`scripts/static_analysis_baseline.txt` with its reason below; a new one fails the script
(exit 1). Style classes are counted only. Run time: about 11 minutes on an M-series Mac.

### Triage of the gated findings

| Finding | Verdict | Reason |
| --- | --- | --- |
| `ps_merge.c` `NullDereference` on `veto` (mg_local) and `vcnt` (reference frame) | false positive | both pointers are read only when `pl.robust` is set, and the arena allocates them exactly in that case; the analyser does not carry the flag across the two functions |
| `ps_align.c` cppcheck `negativeIndex` `bv_[-1]`, `bx_[-1]` | false positive | `lo` is `i` or `j`, both loop indices in `0..n-1`; cppcheck takes the `int32_t lo` initialiser path with `i = -1` that the loop never produces. No longer reported since the points moved to the arena (pointers instead of local arrays); removed from the baseline |
| `output.c:339` `BitwiseShift` by 4294967288 (`merge_fill`, upstream) | false positive | `available` is at most 24 and the longest code read is 8 + 14 = 22 bits (lossless Huffman tables of the NEF), so the shift count never wraps |
| `menu.c`, `sdk/menu/setup_switch.h` `FixedAddressDereference` | by design | firmware addresses already used by the upstream menu code |
| `main.c:387` `ArrayBound` (`sink_preview`) | false positive | `img` holds `pw * ph * 3` samples and the loops stay below `ph` and `pw` (`pf >= 1`, set next to the allocation of `pacc`); the analyser does not relate the loop bounds to the allocation size |
| `reference.c:261` `NullDereference` | false positive | the analyser loses `c->N >= 2` across the earlier loop |
| `main.c` `unix.Malloc` (`wrap` input list) | accepted | strings leak only on an error exit of the CLI process |
| `main.c:1003`, `lenscal_raw.c` `unix.Stream` | false positive | every `fgetc`/`fscanf` result is checked for `EOF` before the next read |
| `lenscal_raw.c` `TaintedAlloc` | fixed, still reported | the PGM header is now limited to 65536 x 65536 (as `nef_io.c`), which the taint checker does not model |
| `lenscal.c:1009` `FloatLoopCounter` | accepted | a plot loop over a double step, desktop only, bounded by its range |
| `burst.c:122` cppcheck `uninitvar` `names` | false positive | `qsort` reads only the `n` entries written by the loop |

Style classes seen and why they are not defects: `bugprone-signed-bitwise` (about 1,300,
shifts of signed fixed-point values; see the next section), `implicit-widening` (all small
constant products), `narrowing-conversions` (upstream `output.c` and deliberate casts),
`cert-int09-c` (enum style), cppcheck `shiftNegativeLHS` at `ps_merge.c` (right shifts of
negative values, implementation-defined and arithmetic on Arm and clang, not undefined),
`bitwiseOnBoolean` (branchless code on purpose), `duplicateExpression` in `output.c`
(lookup, create, lookup again) and `knownConditionTrueFalse` on compile-time limits.

## Sanitizers on the test suite

```
CC=/opt/homebrew/opt/llvm/bin/clang cmake -S tools/z7ii_pixelshift -B build-asan -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_C_FLAGS="-fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer -g" \
  -DCMAKE_EXE_LINKER_FLAGS="-fsanitize=address,undefined"
cmake --build build-asan -j
cd build-asan && ASAN_OPTIONS=detect_leaks=0 ctest -E "smoke_eval_legacy_full|test_lenscal|test_legacy"
```

The excluded tests pass under the same flags but take a long time; they ran once separately.
All tests pass with no sanitizer report. Before this pass, `ps_align.c` shifted negative
`int64_t` values left (`dbx << 17`, `edx << 17`, and the same for y) in the affine fit; C11
leaves that undefined and UBSan stopped 10 tests on it. clang compiled it as a plain shift (no
`nsw`), so the output was correct, but the code now multiplies by `2^17` instead, which is the
same instruction and is defined; the emulator and camera glue hashes are unchanged.

## Integer ranges at 32 frames and scale 2

- **Merge numerators** (`mg_accum`, `mg_fold`, `uint32_t` per channel): kernel weights are at
  most 32768 (Q15), a 3x3 window gives one channel at most 5 samples, and a sample adds
  `sample - black + MG_OFFSET <= 16383 + 1024`. The reference frame shifts the product by 5,
  other frames multiply by `rw <= 256` and shift by 13, so one frame adds at most
  `5 * 32768 * 17407 >> 5 = 89,123,840`; 32 frames give 2,851,962,880 < 2^32 (margin 1.5).
  The bound holds only for 14-bit samples: a white level of 25,190 or more would wrap at 32
  frames. `ps_job_prepare` now refuses a white level above `PS_Z7II_WHITE` (the desktop NEF
  reader derives it from BitsPerSample, which a damaged or non-Z 7II file can set to 16), and
  `ps_merge.c` checks the three bounds with `_Static_assert` next to `MG_OFFSET`.
- **Merge denominators**: at most 32 x 5 x 32768 x 257/256 < 2^31, below `MG_CLIPPED`.
- **Coverage and counts**: robustness coverage `uint16_t` at most 31 x 255 = 7,905; veto
  counts `uint8_t` at most 31.
- **DNG sizes**: 16,512 x 11,008 x 3 x 2 = 1,090,584,576 bytes < 2^32 for strip offsets and
  byte counts.
- **Test**: `tests/test_accum_bound.c` merges a 32-frame scale-2 synthetic burst whose
  brightest parts sit at 0.985 of the clip level, with `fast` and `adaptive`, and requires
  every sample between 0.80 and 0.97 of white to stay within 4 % of the ground truth
  (measured worst: 1.3 % fast, 1.7 % adaptive). With the non-reference shift reduced from 13
  to 9 bits (16 x the bound) the same test fails with 1,159 samples off by 100 %.

## Indexing with file-derived values and table bounds

Reviewed by hand, no defect found:

- `advanced.h` `adv_read_rows`: row and strip ranges are checked against the frame geometry
  before each read; the frame count comes from the series checkpoints and is capped at
  `PS_MAX_FRAMES`.
- `metadata.h` `merge_read_tags`, `merge_read_lens_shot`: every IFD entry offset and count is
  checked against the bytes read (`NX_SCAN_BYTES`); text values are copied with their length
  bound.
- `ps_lens.c` NikonNEFInfo parser: entry count, offsets and lengths are checked against the
  block; the fuzz targets `lens_shot` and `dng` cover it.
- `lens_exif/rewrite.c`: `nx_directory` caps the IFD entry count at 170, so the rebuilt Exif
  IFD (at most about 2,150 bytes) fits the 2,304-byte buffer; text lengths are bounded.
- `sdk/core/nef_file.c` `nx_insert_typed`: the entry count and the value area are bounded by
  the caller's buffer size.
- Menu tables (`pixel_merge/menu.c`): 29 labels per language (`MERGE_LABEL_COUNT`), the format
  and action tables have static size checks, the percent buffer `char[8]` holds "100%" and
  "32/32".
- `output.c` `merge_read_note` (upstream): the averaged black level is checked against 2048;
  the individual entries of `black4` are not, but each is a `uint16_t` read from the note and
  only the average is used.

## Fuzzing

This pass first used three libFuzzer targets of its own (`dng_meta`: NikonNEFInfo parser,
lens lookup, OpcodeList3, DNG header and rows; `lens_exif`: `rewrite.c` and `nef_file.c` on an
in-memory card file with a chosen write or open failing; `nef_meta`: desktop NEF reader and
lossless decoder). Runs on 2026-12-13 (macOS, arm64): 240 s and 300 s per target with
`shift-base` off, then 150 s per target with it on; about 164,000 executions of `dng_meta`,
1,259,000 of `lens_exif` and 1,016,000 of `nef_meta`. No crash, sanitizer report or
invariant failure (leak detection off).

The repository keeps one fuzz suite, `tools/z7ii_pixelshift/fuzz/` (tool README, "Sanitizers
and fuzzing"; results in RESULTS.md, "Sanitizers and fuzzing"). Its targets cover the same
code: `lens_shot` and `dng` for the first target, `lens_exif` (injected open and write
failures, untouched bytes on refusal, idempotent second run) for the second, `nef_io` for the
third, and `camera_nef` for the camera glue reader in addition.

## Stack

The merge runs on a native task with an 8 KiB stack (`sdk/core/native_task.h`). At the time of
this pass the largest frames from `-fstack-usage` with the module flags were
`merge_write_image` 2,560 B, `psa_noise_estimate` 1,184 B, `merge_jpeg_band` 936 B and
`ps_merge` 920 B, with deepest static chains of about 4.4 KB (alignment) and 4.1 KB (merge)
plus the native file calls. That agreed with PRIOR_ART.md F17. The stack test that followed
moved the first frame's metadata, the TIFF header and the noise-fit points off the stack and
added a whole-program check, `scripts/check_stack.sh`; current figures are in RESULTS.md,
"Task stack budget", and SAFETY.md.

## Defects found and fixed in this pass

| Where | Severity | Defect | Fix |
| --- | --- | --- | --- |
| `ps_common.c` `ps_job_prepare` | wrong output (desktop; camera unaffected, its white level is fixed) | a white level above 16383 (a NEF with BitsPerSample 16) let the 32-bit merge accumulators wrap at high frame counts | refuse `white > PS_Z7II_WHITE`; build-time bounds in `ps_merge.c`; `tests/test_accum_bound.c` |
| `src/main.c` `wrap --order` | wrong output or crash (desktop) | the first `--order` entry was never range-checked; `--order 5,0` with two inputs read uninitialised `src[5]` | check every entry; `smoke_cli_wrap_order_range` |
| `ps_align.c` affine fit | none in practice | left shift of negative values (undefined in C11) | multiply by `2^17` |
| `src/nef_io.c` white balance | cosmetic (desktop) | extreme WB rationals converted out of `uint32_t` range (undefined) | refuse the file outside the camera glue's range (each level 1/8..8, red and blue at most 4 x green), as `merge_read_note` does; `test_wb_range` |
| `src/lenscal_raw.c` PGM header | hardening (desktop) | unbounded width and height | limit to 65536 |
| `src/synth.c` `build_kernel` | hardening (desktop) | `calloc` result not checked | report it with the other buffers |
