# Camera safety test battery

**Nothing in this battery runs on a camera** (what has run on one is in section 7). Every test below runs on the desktop (macOS),
in QEMU Cortex-A7/A9 machines, or in the qemu-expeed `z7ii` machine with the stock C 1.70
firmware members kept outside the repository. No raw file is part of the repository: the
tests read local CC0 samples from raw.pixls.us (`Z72_0031.NEF` packed, `Z72_0027.NEF`
lossless) or download them into a cache.

The aim is to find, before any camera sees the module, every way the advanced pixel shift
(`pixel_merge`) and the lens name rewrite (`lens_exif`) could hang or crash the camera,
lose or change a photo, or leave the card or the menus in a bad state. Section 5 lists what
only a real camera can show, and section 6 the recommended first use.

## 1. What each test covers and how to run it

Paths are relative to `tools/z7ii_pixelshift` unless they start with `docs/` or
`extensions/`. "Opt-in" tests need `cmake -D<option>=ON` to appear in `ctest`, or can be
run directly.

| Area | Test | What it checks | How to run |
|---|---|---|---|
| Core rules | `scripts/check_core.sh` | cortex-a9 soft-float build of `ps_core`: no float, no runtime divide, no libc call, no mutable static, no undefined symbol | `scripts/check_core.sh` |
| Unit and smoke tests | `ctest` (33 tests) | core, NEF reader, DNG writer, lens tables, accumulator bounds at 32 frames ×2 (`test_accum_bound`), regression cases of the fuzzers (`test_fuzz_regress`, `test_wb_range`), CLI argument checks, output files that must survive a failed or refused run (`smoke_cli_outputs_*`, `test_safe_out`), the module loader checks (`host_loader_fuzz`, 20,000 mutated module files under ASan/UBSan against an independent model) | `ctest --test-dir build` |
| Bit identity | `emu/run.sh` | the core built for cortex-a7 and cortex-a9 gives the same hashes as the desktop build (RGB, mask, field, alignment, lens opcodes) | `emu/run.sh` |
| Camera glue | `scripts/camera_glue_harness/run.sh` | the unchanged camera glue (`output.c`, `advanced.h`, `nef_file.c`) on the host with firmware calls stubbed: pixels equal to the desktop tool's, memory ladder, pool 1 fallback, mismatched series, missing frame, cancel, alignment status | `COMPARE=1 scripts/camera_glue_harness/run.sh NEF WORKDIR` |
| Task stack | `scripts/check_stack.sh` (+ `check_stack_selftest.sh`) | static worst case of the three 8 KiB native tasks (`merge_worker`, `menu_watcher`, `lx_worker`) over the whole module call graph, with a 2,048 B reserve at every firmware call and a 1,024 B margin; fails on recursion, VLA/alloca, an unlisted indirect call or a chain over budget | `scripts/check_stack.sh`, `CPU=cortex-a7 scripts/check_stack.sh`; ctest `-DZ7PS_STACK=ON` |
| Task stack, measured | `emu/stack_hwm.sh` | painted stack high-water mark of `ps_job_prepare`, `ps_align`, `ps_merge` in the emulator, 16 configurations, both cores; never above the static bound | `emu/stack_hwm.sh` |
| Memory safety | sanitizer builds | the whole `ctest` suite under ASan + UBSan, and the glue harness with `HARNESS_CFLAGS`. `Z7PS_SANITIZE` does not add `-fno-sanitize-recover`, so UBSan only prints a report unless it is told to stop | `cmake -DZ7PS_SANITIZE=address,undefined`, then `UBSAN_OPTIONS=halt_on_error=1 ctest` |
| Fuzzing | `fuzz/run.sh` | libFuzzer + ASan + UBSan on the camera NEF reader (`camera_nef`, optionally against the desktop reader), NikonNEFInfo and OpcodeList3 (`lens_shot`), the desktop reader (`nef_io`), the lens rewrite with injected open/write failures and power-off polls (`lens_exif`), and the DNG writer (`dng`) | `FUZZ_SECONDS=600 fuzz/run.sh OUTDIR`; ctest `-DZ7PS_FUZZ=ON` |
| Static analysis | `scripts/static_analysis.sh` | clang-tidy (`clang-analyzer-*`, `bugprone-*`, `cert-*`) and cppcheck on the camera units with the module flags and on the desktop tool; gated by a reviewed baseline | `scripts/static_analysis.sh` (about 11 min); triage in `STATIC_ANALYSIS.md` |
| Card and power faults | `scripts/card_fault_harness/run.sh` | the merge on a simulated card: read and write errors, short transfers, card removal and power loss at every class of card operation, card full at every byte class, cancel at about 20 points, stale `.TMP` files; source NEFs never opened for writing, no partial final file, a label for every status, the next merge works. `lens_exif`: power cut during each of its two writes under five models, power-off before each write, structure fuzz | `scripts/card_fault_harness/run.sh WORKDIR [PACKED_NEF [LOSSLESS_NEF]]` (66 merges); `FULL=1` for 216; ctest `-DZ7PS_CARD_FAULTS=ON` |
| Lens rewrite | `scripts/lens_exif_harness/run.sh`, `fuzz.sh` | the unchanged `rewrite.c` on copies of real NEFs (tags, idempotence, torn append, lost reopen, torn pointer write, LibRaw pixels unchanged), and on synthetic TIFFs with random Exif directories | `scripts/lens_exif_harness/run.sh WORKDIR NEF...`; `scripts/lens_exif_harness/fuzz.sh WORKDIR 500 1`; ctest `-DZ7PS_MODULE_CHECKS=ON` |
| Module image | `scripts/module_image/run.sh` | full `Z72APP.BIN` build, host loader rules (header, CRC, sorted in-image relocations, entry `z72_main`, every `z72_feature` word a module pointer), 4 MiB file and 12 MiB image+BSS limits, 11 corrupted copies refused; the image loaded as the host does on emulated Cortex-A7 and Cortex-A9 and the start-up label code run for 41 features × 36 languages (a missing translation would be a NULL dereference at start) | `scripts/module_image/run.sh`; ctest `-DZ7PS_MODULE_CHECKS=ON` |
| Emulated camera boot | `emu/boot/boot_test.sh` | the qemu-expeed `z7ii` machine (C 1.70, r5 host rebuilt byte for byte by `r5_members.py`) boots with the module, without a card, without the module, with the slave module, with 13 damaged or wrong-version files, with a failing `z72_main`, with the module on SD only: loader status, live view and the module menus | `emu/boot/boot_test.sh WORK` with `QEMU_EXPEED`, `QEMU`, `STOCK_MASTER`, `STOCK_SLAVE`, `SCENE_NEF`; ctest `-DZ7PS_EMU_BOOT=ON` |
| Output regression | `scripts/realdata_regression.sh`, synthetic subset | alignment on CC0 pixel-shift raws of other cameras (7 cases, 3 modes); 96 synthetic configurations (4/8/16/32 frames, chart/image, ISO 100/1600, pixel-shift/handheld pattern, fast/adaptive/handheld) | `scripts/realdata_regression.sh build/z7ii-pixelshift` (ctest `-DZ7PS_REALDATA=ON`); `eval --small --seed 2 ...` |

## 2. Results (2026-12-13, after integrating every fix below)

| Test | Result |
|---|---|
| Desktop build (Release, Apple clang 17) | 0 warnings |
| `ctest` | 29/29 passed |
| `ctest` under ASan + UBSan | 29/29 passed, 0 sanitizer reports |
| `check_core.sh` | OK, 5 objects, core text 65,105 bytes |
| `emu/run.sh` | cortex-a7 on virt, cortex-a9 on vexpress-a9 and on virt: bit-identical to the host (17 HASH lines); RGB/mask/field hashes equal the tool README values |
| `camera_glue_harness`, `COMPARE=1` | 31 checks OK on each CC0 NEF; camera = desktop: packed fast `819e782fb91664b1`, adaptive `81e2a6a3301cc419`; lossless fast `7c1092be1178b1cb`, adaptive `5dcf83c0cbd1e5ab`; pool 0 with 9.37 MB alone refused (`0x10e`, nothing opened), with pool 1 22.2 MB merged at band 16, same pixels |
| `check_stack.sh` (cortex-a9 and cortex-a7) | OK. `merge_worker` deepest module chain 2,160 B (a card read), worst with the reserve 4,208 of 7,168 B; `menu_watcher` 8 B; `lx_worker` 328 B |
| `emu/stack_hwm.sh` | 16 cases OK on both cores; measured `ps_align` 1,340 B (a9) / static 1,376 B, `ps_merge` 1,544 / 1,544 B |
| `module_image/run.sh` | OK. File 729,484 bytes (limit 4,194,304), image + BSS 6,622,284 (limit 12,582,912), 2,291 relocations, entry `z72_main`; 315 labels, hash `f3254885` on both cores. After the merge with v0.41.0: 1,009,164 bytes, image + BSS 10,969,356, 3,059 relocations, 430 labels, hash `a368e160` |
| Card and power faults, `FULL=1` | 216 merge scenarios, 0 failures, 0 hangs, 0 write-capable accesses to `\DCIM\`, source NEFs unchanged (SHA-256). `lens_exif`: 0 failures; 3 risk outcomes per lens (section 5) |
| `lens_exif_harness` (both NEFs) | 0 failures |
| `lens_exif_harness/fuzz.sh` | 500 cases, 0 failures |
| `fuzz/run.sh`, 60 s per target | 0 crashes: `camera_nef` 0.61 M, `lens_shot` 4.97 M, `nef_io` 0.61 M, `lens_exif` 0.11 M, `dng` 0.17 M executions. The longer campaigns are in RESULTS.md, "Sanitizers and fuzzing" |
| `static_analysis.sh` | gate passes (every high-signal finding in the reviewed baseline) |
| Real-data regression | 7 cases OK; every per-frame line identical to the run before this battery |
| Synthetic subset (96 rows, 21 metrics each) | identical to the run before this battery (timing columns excluded) |
| Emulated boot (`emu/boot/boot_test.sh`, `BOOTS=3`) | 22/22 scenarios PASS (section 2.1) |

### 2.1 Emulated camera boot

The integrated module (729,484 bytes) was booted in the qemu-expeed `z7ii` machine (C 1.70,
r5 host rebuilt from the stock members, master `49d8526e…8bc3`, slave `495b5fff…b6b7`) with
`BOOTS=3`: 22 scenarios, all PASS. Three module boots and the module plus slave module end
`LOADED` and show the same Photo Shooting Menu > Pixel shift shooting panel; no card and the
default power-on at 10 s end `NO_CARD`; a card without the module `NO_FILE`; the 13 damaged
or wrong-version files end `BAD_HEADER`, `BAD_SIZE`, `BAD_CRC` or `BAD_RELOC` as expected; a
failing `z72_main` `MODULE_FAILED`; the module on SD only `NO_CARD` (the emulated firmware
cannot read the SD slot). Every non-loaded case shows the same panel as a boot without the
module. Live view was not compared in this run (the screenshot option of qemu-expeed's
driver is a local patch, section 4), and the in-camera merge (`MERGE=1`) was not rerun: in
the emulator it ends at the firmware's directory calls whatever the format (section 5). The
full run of the test team (20 module boots at power-on times from 2 to 9.5 s, live view
compared) is in `EMULATION_Z7II.md`, "Module boot test".

## 3. Defects found and fixed

| # | Where | Found by | Effect before the fix | Fix |
|---|---|---|---|---|
| 1 | `pixel_merge/output.c` `merge_write_image`; `core/ps_align.c` `psa_noise_estimate` | stack | Up to 4,400 B of module stack under every card read of the merge worker (8 KiB stack), leaving about 3.7 KB for firmware code of unknown stack use. A firmware call that needed more would hang or crash the camera during a merge | First frame's `struct merge_metadata` and the TIFF header moved to module statics (single worker); the noise-fit points moved to the arena. 2,160 B now; no output change |
| 2 | `pixel_merge/advanced.h` arena | emulated boot | In the emulated camera pool 0 has 15.99 MB free with the module loaded, less than the smallest adaptive arena plus the 2 MiB reserve: both advanced formats always showed "Not enough memory" | Arena ladder tries pool 0, then pool 1 (the same query and allocator as `movie_raw` and `movie_slow_shutter`); pre-flight accepts glue in pool 0 and arena in pool 1. Output unchanged (bands give identical pixels) |
| 3 | `pixel_merge/output.c` `merge_output_paths` | card faults | A `.TMP` left by card removal or power loss was never deleted (up to 272 MB at ×1, 1.09 GB at ×2, hidden from playback); after 100 of them a series could no longer be merged | A `.TMP` without its final name is deleted and the name reused once a re-probe no longer opens it. Only the merge worker writes these names |
| 4 | `lens_exif/rewrite.c`, `service.c` | card faults | A switch-off during the 4-byte Exif pointer write rewrites sector 0 (TIFF header and IFD0); a lost sector there makes the NEF unreadable | `lens_exif_rewrite(path, stop)` polls power-off and capture ownership right before the append and right before the pointer write (`LENS_EXIF_STOPPED`); a pointer crossing a 512-byte boundary is refused |
| 5 | `lens_exif/rewrite.c` `lx_prepare` | boot/settings audit | An Exif IFD of 169–170 entries needing new tags got about 2 KB appended that the commit pass could never accept (`reopen`): the NEF grew for nothing | Size checked before the append; text entries checked against `lx_out`; static assertion on the worst case |
| 6 | `core/ps_align.c` `ps_affine_fit` | sanitizers, static analysis | Left shift of negative `int64_t` (undefined in C11); the compiled code was correct | Multiplication by 2^17; cortex-a9 code identical |
| 7 | `core/ps_dng.c` `dng_entry` | sanitizers | 32-bit data cursor could wrap for 2^29 strips and the header writer overflow its buffer; not reachable with the fixed Z 7II sizes | 64-bit sums; an entry past 4 GiB refuses the header (`tests/test_fuzz_regress.c`) |
| 8 | `core/ps_common.c` `ps_job_prepare` | static analysis | A white level above 16383 (a damaged NEF with BitsPerSample 16) could wrap the 32-bit merge accumulators at 32 frames (desktop; the camera fixes white at 16383) | Refuses `white > PS_Z7II_WHITE`; `_Static_assert` bounds in `ps_merge.c`; `tests/test_accum_bound.c` |
| 9 | `src/nef_io.c` white balance | sanitizers, static analysis | Extreme MakerNote WB levels overflowed a double-to-`uint32_t` conversion (desktop) | The camera glue's range (each level 1/8–8, red and blue at most 4 × green) refuses the file, as `merge_read_note` does (`test_wb_range`) |
| 10 | `src/main.c` `wrap --order` | static analysis | The first entry was not range-checked; `--order 5,0` read an uninitialised pointer (desktop) | Every entry checked (`smoke_cli_wrap_order_range`) |
| 11 | `src/lenscal_raw.c`, `src/synth.c` | static analysis | Unbounded PGM size; unchecked `calloc` (desktop hardening) | 65536 limit; checked with the other buffers |
| 12 | `scripts/check_stack.sh` | integration | The `lens_exif` power-off poll (item 4) is a new indirect call on the `lx_worker` path; the stack check refused it as unresolved | Reviewed and listed (`lx_stop`); `lx_worker` 320 → 328 B |
| 13 | `fuzz/fuzz_lens_exif.c`, `fuzz/make_seeds.py` | integration | The fuzz target used the old `lens_exif_rewrite` signature and did not build | New signature; the last input byte 16/17 now also injects a power-off at the first or second poll; seeds for both |
| 14 | `emu/boot/boot_test.sh` | integration | Without `rawpy` (needed by qemu-expeed's `scripts/fe_raw.py`) every boot failed with an empty loader status; parallel first boots raced on the scene cache file; the final verdict grepped for `FAIL` and so matched the expected `MODULE_FAILED` status, failing every run | Skips (77) with a message when `rawpy` is missing; the scene cache is made once before the parallel boots; the verdict reads only the PASS/FAIL column |
| 15 | docs | stack, boot audit | The integration document called the task stack size unknown (it is 8 KiB) and blamed the fork for a link failure caused by Apple clang | Corrected; `check_image.py` refuses Apple clang with a message |
| 16 | `lens_exif/rewrite.c` | card faults | Before the pointer write only the appended directory was compared: a damaged lens name, rational or next-IFD pointer after it was published. The power-off poll came before the file was reopened, not right before the append | Every appended byte is read back and compared; the poll is right before each write; `HARNESS_BAD_APPEND` and `HARNESS_STOP_OPEN` cases. Turning the option off also stops queued work (`service.c`, not covered by a host test) |
| 17 | `pixel_shift/nef.c` `pixel_nef_tag` | code review | The series tag written after a pixel shift series had no power-off poll. For 8 and 32 frames its commit rewrites sector 0, the hazard of item 4. Older than this fork's changes | Power-off is polled right before the append and right before the commit; the photo then stays untagged. Checked once on the host with a throwaway harness (4, 8 and 32 shots, power-off at both polls: no original byte changes); no permanent test runs this file |
| 18 | `core/ps_merge.c` | code review | With local motion on, the first warp of a frame used the tile offsets of the previous one (wrong weights in moving areas; 16 frames with motion: 45.55 instead of 45.64 dB). Desktop `--local-motion` only: the camera never sets it | The offsets are cleared before the warp |
| 19 | `src/main.c`, `src/nef_io.c` | code review | `merge --output` onto one of its NEFs, and `synth` onto its template, deleted that NEF; `bench` deleted DNGs and NEFs kept by an earlier run; failed reports, masks and previews gave exit status 0 (desktop) | `src/safe_out.c`: temporary file and rename, inputs refused, errors in the exit status (`tests/cli_outputs.sh`) |
| 20 | `src/main.c` `synth` | code review | The NEFs kept the template's ISO, black level and white balance, so the core capped the noise model at the wrong ISO | The burst's own values are written (`tests/e2e_small.sh`) |
| 21 | `scripts/` harnesses | code review | Failures did not reach the exit status: the `lens_exif` power-loss test (status of `grep`), the camera/desktop pixel hashes (printed, not compared), static analysis whose tools failed to run. Apple's ASan could hang before `main` | Each now fails the script; the sanitizer builds prefer Homebrew LLVM (`scripts/sanitizer_cc.sh`) |

On the camera, only item 17 could lose a photo in the default configuration, and only if the
camera is switched off, and the sector write is cut, while a series is being tagged. The merge
opens the source NEFs read-only, and `lens_exif` is off by default.

After the merge with v0.41.0 the checks were repeated on the merged code: the 33 host tests, the
66 card fault scenarios, the camera/desktop pixel comparison on both sample NEFs, the fuzzers,
the stack check, the module image and `boot_test.sh` with `BOOTS=3` (22 of 22 scenarios, with
the LLVM 20.1.8 module). The in-camera merge was not run in the emulator, for the reason in
section 5.

After the merge with v0.42.0 (2026-12-23) these were repeated: the 33 host tests, the quick card
and power fault set, the camera/desktop pixel comparison on both sample NEFs, the `lens_exif`
rewrite, the core on emulated Cortex-A9/A7, the stack check, static analysis, the module image
and `boot_test.sh` with `BOOTS=3` (22 of 22 scenarios). The booted module is the one built by the
GitHub workflow (`Z72APP.BIN`, 1,034,760 bytes, SHA-256
`b8ee9c0946fd091389c5e989d9e11358666b5c5c7823b3a91f5f461ff81c2104`). The Image crop of v0.42.0
writes its XMP while the camera builds the NEF and keeps the file size; `lens_exif` works on the
closed file, so the two do not overlap (read in the code, not run on a camera). This build has
not been loaded on a camera yet.

After F18, F19 and F20 (PRIOR_ART.md, 2026-12-23) these passed: the 35 host tests, which now
include whole simulated series and the position check, the quick card fault set, the
camera/desktop pixel comparison on both sample NEFs, the `lens_exif` rewrite, the core on
emulated Cortex-A9/A7, the stack check, static analysis, the module image and `boot_test.sh`
with `BOOTS=3` (22 of 22 scenarios). DNG, TIF and JPEG merges of a sixteen-shot synthetic series
have the same pixels as before. The booted module is the one built by the GitHub workflow
(`Z72APP.BIN`, 1,037,396 bytes, SHA-256
`9ff979f30c8e81ef0a742104208b1c7712b3559dad7fa1cbcaeae6532d55be7b`). A failed series, a repeated
position and the message for them have only been seen in simulation. This build ran the first
series and merge on a camera (section 7).

After the change to planned positions (PRIOR_ART.md F23, 2026-12-24) these passed: the 35 host
tests, the quick card fault set, the power loss and fuzz tests of `lens_exif`, the camera/desktop
pixel comparison on both sample NEFs, the stack check, static analysis, the module image and
`boot_test.sh` with `BOOTS=3` (22 of 22 scenarios). `pixel_merge/core/` did not change, so its
Cortex-A9/A7 emulation was not repeated. The booted module is the one built by the GitHub workflow
(`Z72APP.BIN`, 1,035,284 bytes, SHA-256
`441e2249f7f59f1e4797f605911db31d20f371eb30e6c9106e5be7697b14071f`). It repeated the merge of the
first series on a camera the same day (section 7).

## 4. Findings not changed

| Finding | Why no change |
|---|---|
| A transient read error inside `merge_prepare` shows "Merge failed" instead of "Memory card read error" | Cosmetic; the layout reader cannot tell a failed read from an unknown layout. A removed card shows the read-error label |
| A full card is found only when a write fails, after the alignment | No known firmware call reports free space; nothing is left on the card |
| A failed name-probe open is taken as a free name; with an existing output of that name the merge runs and the rename then fails | Cosmetic; the earlier output is kept |
| Format row IDs `0x2eff`/`0x2f00` overlap `MERGE_MENU_STAY` (`0x2eff`) | Different pages; upstream already reuses IDs across pages. Unverified on hardware |
| Burst group delete (v0.41.0) can answer "Cannot verify burst photos" for NEFs that `lens_exif` rewrote: their size no longer matches the one burst playback saved | Nothing is deleted; single delete works. `lens_exif` is off by default. Refreshing the saved size would touch the delete safety check and needs a camera to test |
| FTP auto-upload or the browser gallery may read a NEF while `lens_exif` rewrites it | The card original stays valid; an uploaded copy could be torn. Both are opt-in; documented as a residual risk |
| Host loader deadline counts from the host start, not from application ready (a slow card start gives `NO_CARD`) | Safe fallback (camera runs without the module). A fix changes the released r5 host bytes |
| The r5 host is not reproducible with `tools/build.py` (compiler-dependent) | `emu/boot/r5_members.py` rebuilds r5 from `tools/build-master/src/patch.rs`, which must stay in the tree |
| The qemu-expeed `drive_poweron.py` screenshot patch | GPL code of another project, kept outside this repository; `boot_test.sh` uses it only when present |
| A second set of fuzz targets from the static-analysis pass (`dng_meta`, `lens_exif`, `nef_meta`) | Same code as the kept targets and conflicting file names; their results are recorded in `STATIC_ANALYSIS.md` |
| `nefx_expand_note` fuzz coverage 38 % | The seeds' MakerNote rarely passes its first checks; the main fuzz gap |

## 5. Residual risks only a real camera can reveal

- **Firmware stack use.** The module's own stack is bounded (2,160 B for the merge worker),
  but the stack used inside the firmware's file, allocation and tick calls, and by
  interrupts or exceptions on the task stack, is not measured. The check assumes at most
  2,048 B per firmware call plus a 1,024 B margin; the merge worker has 2,960 B more than
  that. A firmware path deeper than about 5 KB would overflow.
- **Memory pools.** Pool sizes and fragmentation in menu/playback state are known only from
  the emulator (pool 0 15.99 MB, pool 1 22.23 MB free). Borrowing the arena from pool 1 (about 6.9–33 MB for 4 frames
  at ×1, more for more frames and ×2) while the camera is in a menu follows the movie features' practice, but the effect on other firmware
  activity at that moment (live view return, image review, Wi-Fi) is not known.
- **Firmware file calls.** In the emulator every merge format, including the released legacy
  formats, ended "Merge failed" in `merge_output_paths` (no `Synthesis` folder created). It is
  most likely an emulator limitation, but it is not proven. The delete call's return value is
  not known (the `.TMP` cleanup re-probes instead).
- **Real power loss.** The card fault models (cut at a write, sector erased, old directory
  size) are assumptions about the FAT driver and the card's controller. `lens_exif` keeps one
  critical sector write: a sudden battery loss during the Exif pointer write can make a NEF
  unreadable (raw data intact, recoverable by an expert). A normal switch-off is polled and
  avoided.
- **Run time and power.** The core has not been timed on the camera's Cortex-A9; expect
  minutes to tens of minutes for advanced formats, with auto power-off, battery drain and heat
  not tested. Output files are 272 MB at ×1 and 1.09 GB at ×2.
- **SD slot.** The emulated C 1.70 firmware cannot read qemu-expeed's SD slot, so the host's
  SD-first load order and SD errors were not tested. A card with an older `Z72APP.BIN` in the
  SD slot is loaded before the CFexpress card.
- **Menus.** The six-row layout `0x1187c550`, the label rendering in each language, and the
  row ID overlap above are checked in emulation (screens and label tables). On a camera one
  merge has been started from the six-row page, in one language.
- **Feature interaction.** `lens_exif` together with FTP auto-upload or the browser gallery,
  and a merge started while another feature owns capture, were analysed, not run.

## 6. Recommended first use on a camera

1. **Keep the way back at hand.** Keep the hash-checked stock C 1.70 package and a card
   prepared for a firmware update that holds no `Z72APP.BIN`, `Z72SLV.BIN` or module folder.
   No card-based recovery is known for a Z 7II beyond reinstalling C 1.70 over C 1.70;
   nothing in this branch changes the host firmware, so a reinstall is not expected to be
   needed, but the module runs inside the camera firmware and that cannot be ruled out.
2. **Spare card, full battery.** Use a spare card formatted in the camera, with no
   photos that matter. Put the module on that card only, in the CFexpress slot, and leave the
   SD slot empty (it would be loaded first). Start with a fully charged battery.
3. **First boots.** Boot, check that live view, shooting and playback behave as without the
   module, and that the Photo Shooting Menu shows the module rows. Power-cycle several times.
   Then remove the card and check a normal boot. If the camera hangs at any point: remove the
   battery, remove the card, boot without the module.
4. **`lens_exif` off.** Check that "Viltrox lens name in NEF" is off (the default) and leave
   it off for the whole first session.
5. **Smallest merge first.** On a tripod, shoot a 4-frame pixel-shift series. Merge it with
   "DNG advanced: fast", ×1. Note the time, watch the progress screen, and let it finish.
   Then check on the desktop: the DNG in `Synthesis` opens, and its pixels equal the desktop
   tool's merge of the same four NEFs (`z7ii-pixelshift merge --files A.NEF B.NEF C.NEF D.NEF
   --algorithm fast --scale 1 --output OUT.dng`; compare the two with
   `emu/boot/boot_check.py dngpix`, which hashes the main image pixels only); the four NEFs
   are unchanged.
6. **Cancel and recovery paths.** Start the same merge and leave the screen to cancel it;
   check that nothing is left in `Synthesis`. Note any "Not enough memory" or "Merge failed".
7. **Widen step by step.** Then "DNG advanced: adaptive" ×1, then 8 and 16 frames, then ×2,
   one at a time, checking each output as in step 5.
8. **`lens_exif` last.** Only after the merge is trusted: switch `lens_exif` on with a Viltrox
   lens and a spare card, shoot a few frames, switch the camera off normally, and check with
   ExifTool that LensMake/LensModel changed and the files open in a raw converter. Keep it off
   for irreplaceable shots, and do not combine it with FTP auto-upload until that interaction
   is tested.

Report any hang, crash, wrong label or unexpected file with the camera state and the step;
each one is something this battery could not reveal.

## 7. First boot, series and merge on a camera

2026-12-23, one Nikon Z 7II, C 1.62 before the update.

| Step | Result |
| --- | --- |
| Host `1.70-r5` installed over C 1.62 through the camera's own firmware update | The camera starts and behaves normally in a quick check by its owner |
| Module of this branch on a CFexpress card (`Z72APP.BIN`, 1,009,164 bytes, SHA-256 `468e7c2fd188915f87c463643be258b80bf8f206b87e74d194ffda197c4f857b`, read back from the card after copying) with the v0.41.0 `Z72SLV.BIN` | The camera starts and **Custom firmware version** shows `v0.41.0`, `Host: 1.70-r5`, `BIN: CFB` |

![Custom firmware version screen on the camera](images/first-boot-r5-cfb.jpg)

The branch keeps the upstream version number, so the screen alone does not tell this module
from the v0.41.0 release; the checksum of the file on the card does.

2026-12-24, same camera, on a tripod indoors: 14 mm, f/8, 2 s, ISO 64, sixteen shots, interval 0.
The module was the build of section 3 with SHA-256 `9ff979f3...be7b`.

| Step | Result |
| --- | --- |
| Pixel-shift series of sixteen shots | Sixteen packed 14-bit NEFs, tagged as one series. The desktop alignment puts every frame within 0.2 px of its planned position (0.09 px RMS per axis) |
| In-camera merge to the standard DNG | 16512 x 11008, 1,090,586,624 bytes. The pixels are identical to those of the same code run on a computer with the same NEFs |
| Result screen | "Saved, some frames misplaced": a false notice, corrected since (PRIOR_ART.md, F18). One frame was merged 0.45 px off by the measured shift, which is no longer applied (F23) |
| The same series merged again on the camera with the corrected module (SHA-256 `441e2249...071f`, read back from the card) | 1,090,586,624 bytes. The whole file is identical to the one the same code makes on a computer from the same NEFs. The sixteen NEFs are unchanged after both merges |

This covers the update, the load of three builds from CFexpress, one series and one merge format. The advanced
formats, TIF, NEFX, JPEG, the 4, 8 and 32-shot series, `lens_exif`, repeated power cycles and
long use are **not tested on a camera yet**. One session on one body does not show that the
module is safe: the warnings and the order of steps in section 6 still apply.
