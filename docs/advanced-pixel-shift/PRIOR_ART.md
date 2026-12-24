# Prior art study: raw processing, alignment and DNG projects

## 1. Purpose and method

This document records a source-level study of ten external projects that
touch the advanced pixel-shift pipeline for the Nikon Z 7II: NEF decoding,
noise modelling, frame alignment, multi-frame merging, highlight handling,
DNG writing with OpcodeList3 lens opcodes, and camera-side module constraints.
For each project it lists the relevant components, checks them against the
Z 7II and against the constraints of the camera core, verifies the licence,
and decides whether to reuse, adapt, reimplement independently, or use as a
reference only.

Method:

- Each project was cloned shallowly (or downloaded) into a scratch directory
  outside this repository and treated as untrusted data. No build script from
  any external tree was run. The source was read directly, not only the
  documentation.
- References below are given as `path:lines @commit`, relative to the
  examined project's root.
- Licences were checked in the LICENSE/COPYING files and in the file headers;
  per-file exceptions are noted.
- This repository was compared, read only, as the working tree of branch
  `advanced-pixel-shift` on 2026-12-13: HEAD
  `4d1558e23b929945ded8f81fe7008ad1f67144ea` plus uncommitted changes by
  other work in progress (24 files, among them `advanced.h`, `job.c`,
  `output.c`, `core/ps_align.c`, `core/ps_core.h`, `core/ps_merge.c`,
  `tools/z7ii_pixelshift/src/main.c`, `nef_io.c` and
  `CAMERA_INTEGRATION.md`). Line numbers in this repository refer to that
  working tree, not to the commit (for example `ADV_WHITE` uses at
  `advanced.h:215, 365` exist only in the working tree), and will drift as
  that work is committed. Paths in this
  repository are given without a prefix (for example
  `extensions/plugins/pixel_merge/core/ps_merge.c`), and `core/` means
  `extensions/plugins/pixel_merge/core/`.
- A few numeric checks were made with small throwaway programs outside the
  repository: a row and channel scan of the CC0 raw.pixls.us Z 7II frame
  `Z72_0031.NEF` (packed 14-bit, ISO 100), and a randomized comparison of the
  integer affine solver against a double-precision LDLT oracle. The existing
  `build/test_nef_io` was also run, with its work directory outside the tree,
  against Homebrew LibRaw 0.22.3. Nothing in the repository was changed by
  these checks.
- An adversarial second pass re-fetched every external project at the
  commits below (the DNG SDK zip by its sha256) and re-opened the cited
  lines for at least three references per project and for every reference
  in section 4, re-read every LICENSE file cited, re-ran `test_nef_io`
  (all tests passed, 0 mismatches on both CC0 NEFs), re-measured the
  maximum DN and the PDAF row phases, and ran `core/ps_lens.c` on the real
  NikonNEFInfo blocks. Corrections from that pass are already folded into
  the text. The integer solver figures in F4 and F5 were not re-run.

Camera core constraints that drive the decisions (`ps_core`): freestanding C,
integer only, no float, no runtime divide, no libc, no mutable statics, a
single Cortex-A9 core without NEON, a small memory pool and band/tile
streaming over 45.7 MP x 4..32 frames. The module licence is MIT. The desktop
tool `tools/z7ii_pixelshift` is C with CMake on macOS and may use desktop
libraries.

Examined versions:

| Project | Version examined |
|---|---|
| RawTherapee | `ed85e6628fdc7a7ef305cb8c32c7075f70111abf` (sparse: `rtengine/`, LICENSE) |
| LibRaw | `c0775147f3f6b8f5d92b62daec04f195c227740b` |
| darktable | `6e7cc710098016bc26b0e3a987fda97864bc2540`, with rawspeed `b94b92bf65996b7364b1f62950578fefea1fd299` and the LibRaw submodule `70513b5fd839614626f665265487e6856bed3c92` |
| OpenCV | `6d24c76749657d234964e39dd9a0bee852177e31` (5.x), opencv_contrib `0a2b6ca6e8a1f8a40a6a6af0387635bb8e03c4e5` |
| Eigen | `e420eca03301b7217f73cef3d0952502b7ad3ac9` (master, gitlab.com/libeigen/eigen) |
| Adobe DNG SDK | 1.7.1 build 2835 (2026-12-08), zip `dng_sdk_1_7_1_2835_20261208.zip`, sha256 `4bd01a0346ab1cd41f971e644b94a94e4119311a7a7dea5568e3a258526294f3`. The GitHub URL `Adobe-DNG-SDK/Adobe-DNG-SDK` does not exist; the official download behind adobe.com/go/dng_sdk was used. No git commit. |
| ExifTool | `a0eb57a5eb9f043bd67530fec6efece88931bb64` (13.68, Nikon.pm 4.60) |
| Aspeculum | `85d2f4433de3f5c3cb86f401778d45a24a6393db` (single commit, 2026-12-11) |

## 2. Summary

| Project | Licence | Code usable in the MIT camera module? | Decision |
|---|---|---|---|
| RawTherapee | GPL-3.0-or-later (dcraw.cc under the dcraw licence) | No | Independent reimplementation of frame brightness equalisation, PRNU noise term and PDAF row handling; reference for decoding and DNG reading |
| LibRaw | LGPL-2.1 or CDDL-1.0 | No (format facts and the Adobe-derived matrix only) | Reference and validation oracle; ColorMatrix values reused as factual data |
| darktable + rawspeed | GPL-3.0-or-later; rawspeed LGPL-2.1-or-later | No | Reference and oracle; independent reimplementation of clip handling and NoiseProfile writing; adaptation of the clipped-sample merge policy |
| OpenCV (+ contrib) | Apache-2.0, with BSD-3 headers on several files | No (notices would have to travel; all float C++) | Adaptation of DIS mean normalisation, LK oscillation damping and a per-frame gain idea; ECC as desktop oracle |
| Eigen | MPL-2.0 (per-file exceptions: Apache-2.0, BSD-3, MINPACK) | No (file-level copyleft; C++ float) | Adaptation of Umeyama demeaning; reference/oracle for the solver and the structure tensor |
| Adobe DNG SDK | DNG SDK License Agreement (permissive, not MIT); DNG spec patent licence | No (notices and Adobe terms would travel) | Reference; `dng_validate` as conformance oracle |
| ExifTool | Same terms as Perl (Artistic or GPL); GPL-3 LICENSE file | No | Reference and validation oracle for NEF metadata and lens blocks |
| Aspeculum | MIT | Yes, but there is no code | Reference only for camera-side constraints and recovery facts |
| WonderLantern Z 5 | MIT with Commons Clause and extra terms | No | Ideas only, written independently: resend a lost position, report a failed series |
| z5-sapp-rescue | MIT for the documents and offline tools | No camera-side program is published | Reference only; not usable on a Z 7II today |

No external code is present in the repository today. A grep for OpenCV,
Intel License and Willow Garage notices finds nothing, and the existing
decoders and DNG writer are independent reimplementations that agree with the
references (section 4).

## 3. Projects

### 3.1 RawTherapee

Licence. GPL-3.0-or-later: LICENSE is the GPL v3 text and every examined
`rtengine` header says "version 3 of the License, or (at your option) any
later version" (`pixelshift.cc`, `amaze_demosaic_RT.cc`, `CA_correct_RT.cc`,
`green_equil_RT.cc`, `cfa_linedn_RT.cc`, `rcd_demosaic.cc`,
`lmmse_demosaic.cc`, `rawimagesource.cc`, `demosaic_algos.cc`,
`dual_demosaic_RT.cc`, `pdaflinesfilter.cc`, `rtlensfun.cc`,
`lensmetadata.cc`). Per-file exceptions:

- `rtengine/dcraw.cc` carries Dave Coffin's dcraw licence (GPL v2 or later
  redistribution, Foveon functions RESTRICTED), `dcraw.cc:43-58`.
- The DCB section of `demosaic_algos.cc` (from line 955) only claims "open
  source (BSD licence)" without a licence text; it is a modified copy, so any
  use should go back to the original DCB by Jacek Gozdz.
- The IGV section of `demosaic_algos.cc:206-212` is GPL v3 only.
- `ashift_nmsimplex.c` is MIT but not relevant here.
- `camconst.json` has no separate licence; its matrices are numeric facts from
  Adobe DNG and LibRaw.

None of this code can go into `ps_core`. Clean-room reimplementation from
the algorithm description is possible; numeric facts (noise constants, PDAF
period) should be cited.

Components (all `@ed85e66`):

- **Pixel-shift merge with motion detection.** `rtengine/pixelshift.cc:45-79`
  (greenDiff, nonGreenDiffCross), `282-302` (calcFrameBrightnessFactor),
  `316-409` (demosaic of the selected frame for motion areas), `419-437`
  (constants: stddevFactor 25, prnu 0.01, threshold 3+9*0.99), `438-595`
  (per-ISO read noise and e-/DN tables), `611-639` (model selection),
  `641-652` (scaling to 65535, read noise squared),
  `661-756` (per-frame, per-channel brightness histograms and medians),
  `826-875` (per-pixel green and red/blue tests), `880-921` (Gaussian blur,
  3x3 box sum, threshold), `927-932` (hole fill), `945-1003` (soft blend into
  the demosaiced frame); `rtengine/rawimage.cc:1353-1357` (frame order);
  `rtengine/params/raw.cc:154-169` (defaults: equalBright off, blur on,
  sigma 1, smooth 0.7, hole fill on).
  - Handles 4-frame, 1-px pixel shift only. Motion test per pixel on two
    greens from different frames at one scene site:
    `(a-b)^2*e^2 <= 25*(avg_e + nRead^2 + (0.01*avg_e)^2)`, i.e. shot noise,
    read noise and a 1 % PRNU term. Optional per-frame, per-channel
    brightness equalisation by histogram median ratio.
  - Z 7II: the same-site pairs are what this project's veto uses. RT has no Nikon noise
    data, and the code is float, OpenMP and `std::stack` based. The model
    shape (shot + read + PRNU), the median equalisation (a u32 histogram) and
    an integer flood fill are all integer-friendly.
  - Decision: **independent reimplementation** of brightness equalisation and
    the PRNU term (see findings F2, F3).
- **PDAF line filter.** `rtengine/pdaflinesfilter.cc:209-258` (`markLine`:
  marks runs of green PDAF pixels brighter than their 4 diagonal greens as
  bad), `261-303` (`mark`: walks the pattern and tests rows y-1, y, y+1),
  `134-162` (row blend weights); `rtengine/camconst.json:2110-2115` ("Nikon Z 7":
  `pdaf_pattern [0,12]`, `pdaf_offset 29`), `2117-2120` ("Nikon Z 7_2": matrix
  only, no PDAF entry); call sites `rtengine/rawimagesource.cc:1654-1666`,
  `1746-1747`.
  - Z 7II: on `Z72_0031.NEF` (ISO 100) a row scan found a period-12 gain
    excess on G sites at raw row y = 5 (mod 12), +0.23 % against the mean of
    rows y±2 (about 1.29 M samples per phase), and +0.25 % on R rows 2 and 8
    (mod 12); other phases are within ±0.07 %. An independent re-scan
    (LibRaw `unprocessed_raw` dump, samples 1300-15000 DN, about 1.7 M per
    phase) gives G +0.17 % at y = 5, R +0.24/+0.25 % at y = 2/8, G +0.09 %
    at y = 8 and |G| <= 0.06 % elsewhere, and the same pattern on the
    lossless `Z72_0027.NEF`, so the phases are confirmed and the size
    depends on the sample mask. This fits period 12 and
    29 mod 12 = 5 if RT counts in uncropped rows (not verified). `ps_core`
    has no PDAF handling.
  - Decision: **independent reimplementation**, after more measurement
    (finding F6).
- **Nikon decoding and camera constants.** `rtengine/dcraw.cc:1252-1349`
  (nikon_load_raw), `5693-5694` (MakerNote 0x3d black:
  `cblack[c^c>>1] = v>>(14-bps)`), `7275-7310` (NEF loader selection),
  `11728-11742` (nikon_14bit_load_raw, 16-byte-aligned rows), `8924-8925`
  (adobe_coeff "Nikon Z 7" = 13705,-6004,-1400,...);
  `rtengine/rawimage.cc:615-700` (LibRaw first, dcraw fallback), `1035-1263`
  (camconst overrides).
  - Z 7II: agrees with `tools/z7ii_pixelshift/src/nef_io.c` (black order
    402-407, lossless tree and seeds 445-450 and 545-561, packed14 pitch).
    RT camconst "Nikon Z 7_2" has -1401 for element 2 (Adobe source) against
    this project's -1400: a 1e-4 difference with no effect. RT gives the original Z 7 a
    different matrix (10405,...), so this project's matrix is the Z 7_2 one.
  - Decision: **reference/validation only**.
- **DNG OpcodeList3 reader.** `rtengine/lensmetadata.cc:702-998`
  (DNGMetadataLensCorrection; parse 765-842 reads only
  `Exif.SubImage1.OpcodeList3` and only opcodes 1 and 3), `1002-1041`
  (factory: no Nikon makernote path).
  - Z 7II: this project's DNG writes OpcodeList3 in IFD0 (`core/ps_dng.h:20`,
    `core/ps_dng.c:258-261`) with FixVignetteRadial (3) and WarpRectilinear2
    (14). RawTherapee therefore applies neither (finding F12).
  - Decision: **reference/validation only**. Moving the image into a SubIFD
    only for RT is not recommended.
- **Demosaicers** (AMaZE `amaze_demosaic_RT.cc:48-1610`, RCD
  `rcd_demosaic.cc:53-348`, LMMSE `lmmse_demosaic.cc:42-830`, DCB
  `demosaic_algos.cc:955-1559`, dual `dual_demosaic_RT.cc:41-141`). Float,
  divide-heavy, SSE/OpenMP. Possible only as a better motion-area fallback;
  an integer RCD-style demosaic needs reciprocal tables and a 9-px halo.
  Decision: **independent reimplementation**, optional and low priority,
  only if the existing evaluation shows a large gain.
- **Automatic raw CA correction.** `rtengine/CA_correct_RT.cc:120-240`,
  `659-830`; `rawimagesource.cc:1763-1770` (pixel shift: fit on frame 0,
  same parameters for frames 1-3). This project's pipeline corrects lateral CA through
  the DNG opcode route. Decision: **reference only**; the "fit once, apply to
  all frames" rule is the point to keep if raw CA correction is ever added.
- **Green equilibration and CFA line denoise.** `green_equil_RT.cc:37-252`,
  `cfa_linedn_RT.cc:41-340`. On `Z72_0031.NEF` the G1/G2 ratio stays within
  ±0.2 % from 256 to 4096 DN (within -0.4 % below 200 DN), so the
  `(g1+g2)/2` guide and same-site G1/G2 comparisons are safe. Decision:
  **not useful**.

### 3.2 LibRaw

Licence. LGPL-2.1 or CDDL-1.0 at the user's choice (COPYRIGHT,
LICENSE.LGPL, LICENSE.CDDL). COPYRIGHT also lists dcraw-derived code (LibRaw
states it does not use dcraw's RESTRICTED code), DCB/FBDD (BSD-3), the X3F
library (BSD-style) and parts of Adobe DNG SDK 1.4 (MIT). The Nikon code
examined comes from dcraw and is covered by LibRaw's LGPL/CDDL terms. No
LibRaw code may be copied into the MIT core; format facts (Huffman counts and
symbols, tag numbers, offsets, matrix coefficients) can be used with
citation, as the project already does. Dynamic linking of the system LibRaw
into the desktop tool's optional paths is fine under LGPL-2.1.

Components (all `@c0775147`):

- **14-bit lossless NEF decoder.** `src/decoders/decoders_dcraw.cpp:867-947`
  (tree table 869-886, ver0/ver1/vpred 893-904, decode loop 912-940). Tree 5
  for ver0 0x46 and 14-bit; columns 0/1 predicted from vpred, the rest from
  hpred; out-of-range values only warn (`derror`) and decoding continues.
  This project's decoders (`tools/z7ii_pixelshift/src/nef_io.c:550-758`,
  `extensions/plugins/pixel_merge/output.c:262-372`) use the same table,
  seeds and prediction, and stop on the first out-of-range sample (safer).
  `test_nef_io` reports 0 mismatches of 45,749,760 samples on
  `Z72_0027.NEF` (lossless). Decision: **reference/validation only**.
- **Linearisation curve.** `src/decoders/decoders_dcraw.cpp:835-865`, called
  from `src/utils/open.cpp:688-689`. No curve is read when ver0 == 0x46, so
  the curve is the identity for Z 7II lossless and packed files, matching this project's
  decoders. The lossy mode (ver0 0x44, split tree at meta_offset+562,
  `decoders_dcraw.cpp:899-905, 916-921`) is not supported by this project and is
  refused. Decision: **reference only**.
- **Packed 14-bit loader and selection.**
  `src/decoders/decoders_libraw.cpp:212-219, 241-282`;
  `src/utils/open.cpp:760-783` (exact `NIKON_14BIT_SIZE` match for 'Z*'
  models); `src/metadata/tiff.cpp:2242-2316`, `643-655`. Bit layout identical
  to `nef_io.c:586-597` and `extensions/sdk/core/nef_file.c:179-190`;
  `Z72_0031` (packed14): 0 mismatches. The desktop reader accepts a strip of
  at least `row_bytes*h` (`nef_io.c:477`), while LibRaw and the camera glue
  (`extensions/sdk/core/nef_file.c:116-120`) require an exact size.
  Decision: **reference/validation only**.
- **MakerNote metadata.** `src/metadata/nikon.cpp:323-330` (0x0c WB in
  R,B,G,G order), `579-586` (0x3d black, RGGB), `587-593` (0x45 crop kept as
  inset crop), `706-713` (0x93), `1070-1073` (0x0e22);
  `src/utils/open.cpp:1238-1252` (12-bit Nikon: black/4);
  `src/metadata/identify.cpp:1259-1264`. Matches `nef_io.c:395-426` and
  `output.c:84-125`. 12-bit files are refused (`nef_io.c:472`), so the /4
  rule is never needed. Decision: **reference/validation only**.
- **ColorMatrix.** `src/tables/colordata.cpp:1073-1074`
  ({13705,-6004,-1400,-5464,13568,2062,-940,1706,7618}, comment
  "'Z 7'(v.2), 'Z 7_2'"), prefix matching `1930-1956`, header `20-21` (all
  matrices from Adobe DNG Converter). This project's ColorMatrix1 is identical
  (`test_nef_io`: 0 differences) and `core/ps_dng.c:255` writes
  CalibrationIlluminant1 = 21 (D65), correct for this matrix. Decision:
  **direct reuse** of the numeric values as factual data, already done with
  attribution.
- **NikonNEFInfo 0xc7d5.** Not parsed anywhere in LibRaw (no match for
  `c7d5`, `NEFInfo`, `vignett`, `distortion`). Decision: **not useful**; use
  ExifTool for validation.
- **LensData 0x0098.** `src/metadata/nikon.cpp:788-830, 858-872, 117-160`.
  LibRaw's offsets plus 4 equal the ExifTool offsets in
  `LENS_METADATA.md`. This project's code does not use LensData. Decision: **reference
  only**; the decryption tables must not be copied.
- **Nikon 0x0056 BurstTable.** `src/metadata/nikon.cpp:600-650`,
  `libraw/libraw_types.h:538-542`. Consistent with
  `extensions/plugins/pixel_merge/gallery.c:53-66`. Decision: **reference
  only**.
- **Pentax pixel-shift shot selection and Sony ARW (test harness only).**
  `src/metadata/tiff.cpp:2020-2060`, `src/decoders/unpack.cpp:33`,
  `src/utils/open.cpp:1146-1170`, `src/decoders/decoders_libraw.cpp:55-135`;
  `src/metadata/sony.cpp:2258-2268` (0x787f goes to `linear_max`, not
  `maximum`). `tools/z7ii_pixelshift/src/wrap.c:45-151` handles Pentax shot
  selection correctly and measures the frame order instead of trusting
  LibRaw's fixed table. For Sony, `wrap.c:137` uses `color.maximum` and
  ignores `linear_max` (finding F14). Decision: **reference only**.

### 3.3 darktable (with rawspeed)

Licence. darktable is GPL-3.0-or-later (LICENSE; headers of
`src/iop/rawprepare.c`, `src/iop/demosaicing/rcd.c`, `amaze.cc`; `rcd.c` also
notes "Original code from LuisSR/RCD-Demosaicing, Licensed under the GNU GPL
version 3"; `src/common/hdr_alignment.cc` is "Copyright (C) 2026 darktable
developers"). rawspeed is LGPL-2.1-or-later (LICENSE, `NefDecoder.cpp`
header). `data/noiseprofiles.json` has no separate licence and is GPL-3 as
part of the tree; rawspeed `data/cameras.xml` is LGPL. No code or whole data
tables should be copied; individual numeric facts can be cited and
re-measured.

Components (darktable `@6e7cc71`, rawspeed `@b94b92b`):

- **Z 7_2 noise profiles.** `data/noiseprofiles.json:5428-5467` (Z 7_2,
  ISO 31..102400, a[R,G,B], b[R,G,B]); Z 7 entry `5388-5425`;
  `tools/noise/noiseprofile.c:223-305` (one-level Haar, HH band, MAD/0.6745);
  `tools/noise/darktable-gen-noiseprofile:149, 160-185`;
  `src/common/noiseprofiles.c:377-392`. The profiles are measured after
  demosaic, WB and colour conversion, so absolute a and b are not raw-DN
  alpha and beta, but the ratio `(b/a)*(15520-1008)` is invariant under
  linear processing. Green beta/alpha in DN: 6.3 at ISO 64, 6.5 at 100, 9.1
  at 320, 4.1 at 400 (dual-gain step), 4.6 at 1600, 7.4 at 6400, 10.9 at
  12800, 30.9 at 102400. a/a(ISO 100) is close to ISO/100 for ISO >= 100;
  ISO 31-64 are flat. Decision: **reference/validation only** (finding F7).
- **rawspeed Z 7_2 camera entry.** `data/cameras.xml:4129-4200`: 14-bit black
  1008, white 15520; 12-bit black 251, white 3880; crop 0,0,0,0 (full
  8288x5520); CFA RGGB; ColorMatrix equal to ours. The white level does not
  match this project's 16383 (finding F1). Decision: **reference only** (facts).
- **rawspeed NEF decoder.**
  `src/librawspeed/decoders/NefDecoder.cpp:108-140, 211-312, 621-667`;
  `src/librawspeed/decompressors/NikonDecompressor.cpp:380-446` (v0 70:
  identity curve, no split; v0 68 with v1 64: the Z 7 lossy curve and split
  at offset 562), `493-516` (tree 5), `518-560`. Agrees with `nef_io.c` for
  the supported modes. rawspeed's seed order differs from dcraw and ours,
  but all four Z 7II seeds are 0x0800 (`exiftool` on `Z72_0027.NEF` 0x0096:
  `46 30 00 08 00 08 00 08 00 08`). Decision: **reference/validation only**.
- **Highlight handling.** `src/imageio/imageio_rawspeed.cc:249`,
  `src/imageio/imageio_libraw.c:680-694`, `src/common/exif.cc:1052-1070`
  (LinearResponseLimit), `src/iop/highlights.c:56, 1339-1340`
  (`clip = MIN(clip, linear_response_limit)`),
  `src/iop/hlreconstruct/opposed.c:14-40` and `_process_linear_opposed`
  (from line 82). Directly relevant to this project's LinearRaw DNG (finding F1).
  Decision: **independent reimplementation** of clip awareness and
  metadata, not a port of `opposed.c`.
- **DNG opcode reader.** `src/common/exif.cc:1677-1720` (SubImage1 or IFD0),
  `src/common/dng_opcode.c:27-29, 45-53, 210-320`,
  `src/iop/lens.cc:2423-2470, 3093-3140`. Parses this project's FixVignetteRadial (id 3)
  and applies it with the same gain sense (r relative to the half-diagonal,
  centre at the image centre, matching this project's cx = cy = 0.5); WarpRectilinear2
  (id 14) is reported unsupported and skipped, as `LENS_METADATA.md:378-397`
  already states. Decision: **reference/validation only**.
- **Nikon embedded lens corrections.** `src/common/exif.cc:1722-1944` (Sony,
  Fuji, Olympus, Panasonic only), `src/common/image.h:159-164`,
  `src/iop/lens.cc:2350-2386`. Nothing parses 0xc7d5. Decision: **not
  useful**.
- **NoiseProfile consumption.** `src/common/exif.cc:1103-1150` reads tag
  51041 (2 or 6 values, R,G,B) and rejects the generic profile. This project's writer
  supports it (`core/ps_dng.c:263`) but it is never enabled (finding F8).
  Decision: **independent reimplementation** (metadata only).
- **Merge HDR DNG and hdr_alignment.**
  `src/control/jobs/control_jobs.c:464-680` (weights, clipped-sample policy at
  640-679), `src/common/hdr_alignment.cc:229-262` (SIFT, ratio 0.75, RANSAC),
  `1154-1240`, `1425-1485` (same-colour tent sampling on the CFA),
  `1487-1522`. Global homography only, float and OpenCV. The policy "use a
  clipped sample only when no unclipped sample exists" is integer-friendly.
  Decision: **adaptation** of the clipped-sample policy; SIFT+RANSAC as an
  optional desktop oracle for the affine fit.
- **Demosaic and rawdenoise.** `src/iop/demosaicing/rcd.c`, `amaze.cc`,
  `ppg.c`, `lmmse.c`; `src/iop/rawdenoise.c:172-207`. Do not apply to
  LinearRaw output. Decision: **not useful** (optionally an RCD single-frame
  visual baseline through darktable-cli).

### 3.4 OpenCV and opencv_contrib

Licence. Top-level LICENSE is Apache-2.0 (COPYRIGHT lists Intel, Willow
Garage, NVIDIA, AMD, the OpenCV Foundation and others). Per-file headers:
`video/src/ecc.cpp`, `lkpyramid.cpp`, `dis_flow.cpp`, `optflowgf.cpp`,
`photo/src/denoising.cpp`, `fast_nlmeans_*.hpp`, `align.cpp` and
`imgproc/src/demosaicing.cpp` keep the BSD-3-style Intel/"License Agreement"
header; `imgproc/src/phasecorr.cpp` is BSD (William Lucas 2008-2011);
`video/src/eccms.cpp` and `photo/src/chromatic_aberration_correction.cpp`
refer to the top-level Apache-2.0 licence. contrib is Apache-2.0;
`superres/src/btv_l1.cpp` has the BSD-style Intel/Willow Garage header.
Copied code would carry its notices (and, for Apache, NOTICE and change
statements) into the MIT module. All relevant code is float C++ with
`cv::Mat`, `parallel_for_` and SIMD, so the path is independent
reimplementation of ideas.

Components (OpenCV `@6d24c76`, contrib `@0a2b6ca`; paths under `modules/`):

- **findTransformECC.** `video/src/ecc.cpp:337-619` (prefilter 442-445,
  gradients 456-457, per-iteration warp of image and gradients 521-538,
  zero-mean 551-556, photometric lambda 596-609), Jacobians `50-190`.
  Gain/offset invariant; several float image copies (about 45 MB per plane at
  4128x2752). Decision: **reference/validation only** on the desktop; the
  per-frame gain idea feeds finding F2.
- **findTransformECCMultiScale.** `video/src/eccms.cpp:12, 520, 682-700,
  825-880`. Same need as this project's thumbnail search + affine fit. Decision:
  **reference only**.
- **phaseCorrelate.** `imgproc/src/phasecorr.cpp:240-320, 322-407`. Float
  DFT, 5x5 centroid too coarse for the 0.05 px target. Decision: **reference
  only**.
- **Pyramidal LK.** `video/src/lkpyramid.cpp:100-106` (int64 accumulation on
  ARM without NEON), `113-114, 181-184, 555-558` (14-bit bilinear weights
  summing exactly), `478-497`, `522-534` (minEig), `777-792` (update,
  convergence, oscillation damping: half step back when delta is about
  -prevDelta), `64, 844` (8-bit only), `1329-1332`. Closest analogue of this project's
  ICA (`psa_match_node`/`psa_warp`); confirms int64 accumulation and exact
  bilinear weights. This project's loop (`core/ps_align.c:984-999`) has no oscillation
  detection. Decision: **adaptation** (finding F11).
- **DIS optical flow.** `video/src/dis_flow.cpp:220-231`, `713-845`
  (mean-normalised sums at 842-844), `1029-1260` (inverse structure tensor
  1196-1203, SSD early stop 1227-1230, reject updates beyond patch size
  1236-1241), densification from `1263`. Structurally close to this project's pass 1.
  With patch 32, n = 1024, so the mean correction is a shift. Decision:
  **adaptation** (finding F2).
- **Farneback.** `video/src/optflowgf.cpp:117, 207, 218, 315`. Decision:
  **not useful**.
- **fastNlMeansDenoisingMulti.** `photo/src/denoising.cpp:244, 308-378`;
  `fast_nlmeans_multi_denoising_invoker.hpp:98-157, 246-274`;
  `fast_nlmeans_denoising_invoker_commons.hpp:125-135, 395-424`. Confirms the
  LUT-plus-shift weight design used in `ps_merge.c`; NL-means mixes
  non-local samples, against the "measured samples only" rule. Decision:
  **reference only**.
- **AlignMTB.** `photo/src/align.cpp:119-165, 167, 212`. Integer bitmaps and
  popcount, gain-invariant integer shifts. Decision: **reference only**;
  consider only if the coarse SAD fails under frame gain differences.
- **Bayer demosaicing.** `imgproc/src/demosaicing.cpp:1039, 1078, 1599-1720,
  1747-1825`; naming in `imgproc/include/opencv2/imgproc.hpp:770-834`.
  OpenCV's legacy `BG` code means an RGGB sensor; use the explicit
  `COLOR_BayerRGGB2BGR*` aliases in any desktop preview. Decision: **not
  useful** for the core.
- **Chromatic aberration correction (5.x).**
  `photo/src/chromatic_aberration_correction.cpp:1-242`. Post-demosaic remap.
  Decision: **not useful**.
- **superres BTV-L1 (contrib).** `superres/src/btv_l1.cpp:226-243, 347-360,
  380-460, 627-661, 730-761`. Full HR buffers, float iterations, a
  sharpening prior and nearest-site placement. Decision: **not useful**.

### 3.5 Eigen

Licence. Mostly MPL-2.0 (LICENSE, COPYING.README, REUSE.toml; 442 of the 465
files in `Eigen/` carry `SPDX-License-Identifier: MPL-2.0`). Exceptions:
`Eigen/src/Core/arch/Default/BFloat16.h` is Apache-2.0; 22 files in `Eigen/`
are BSD-3-Clause (Intel): every `*_LAPACKE.h`, `LAPACKESupport/lapacke.h`,
`Core/products/*_BLAS.h`, `Core/util/BlasTypes.h`, `Assign_MKL.h`,
`MKL_support.h`, `PardisoSupport.h`;
`contrib/Eigen/src/LevenbergMarquardt/*` is "MPL-2.0 AND
LicenseRef-MINPACK" (acknowledgment clause); `contrib/Eigen/Riccati` carries
SciPy/LAPACK BSD notices. At this commit `EIGEN_MPL2_ONLY` appears only in
`CHANGELOG.md:1455`; there is no MPL2-only build guard. MPL-2.0 is per-file
copyleft: copying an Eigen file keeps it MPL. Reimplementing the mathematics
in integer C copies no expression. Unmodified headers could be used by a
desktop test oracle with only MPL-2.0 modules.

Components (all `@e420eca`):

- **SelfAdjointEigenSolver 2x2 direct kernel.**
  `Eigen/src/Eigenvalues/SelfAdjointEigenSolver.h:870-913, 916-1033`. Same
  root formula as this project's integer structure tensor (`core/ps_merge.c:565-571,
  640-660`), the LK Hessian (`core/ps_align.c:594-627`) and the float
  reference (`tools/z7ii_pixelshift/src/reference.c:998-1011`). A randomized
  test of the `lambda_min = (tr - disc)/2` form gave at most 0.8 % relative
  error for lambda_min >= 64 LSB (1.9 M tensors). Decision: **reference only**;
  optionally use `det / lambda_max`.
- **LDLT.** `Eigen/src/Cholesky/LDLT.h:396-512, 770-808`. Not rank-revealing;
  near-singular systems are solved, not refused. This project's `psa_solve3`
  (`core/ps_align.c:1071-1103`, Cramer with Jacobi equilibration, refuses
  `det < m00*m11*m22/4096`) is stricter. A double LDLT written to mirror
  Eigen served as the oracle for findings F4 and F5. Decision: **reference
  only**.
- **HouseholderQR.** `Eigen/src/QR/HouseholderQR.h:377-450, 536-560`;
  `Eigen/src/Householder/Householder.h:124-200`. Relevant for the desktop
  lens calibration, whose `lc_solve` (`tools/z7ii_pixelshift/src/lenscal.c:27-50`)
  uses an absolute 1e-300 pivot threshold. Decision: **independent
  reimplementation** (a small C QR or a relative pivot test; finding F15).
- **makeJacobi.** `Eigen/src/Jacobi/Jacobi.h:89-122`. This project's quantised
  16-direction search (`core/ps_merge.c:650-660`, `mg_cos32` 98-106) is
  cheaper. Decision: **not useful**.
- **Umeyama.** `Eigen/src/Geometry/Umeyama.h:94-171`. Demeaning decouples
  translation from the linear part. This project's `psa_fit_once`
  (`core/ps_align.c:1106-1150`) centres on the frame centre. Decision:
  **adaptation** (finding F5).
- **Levenberg-Marquardt (contrib).**
  `contrib/Eigen/src/LevenbergMarquardt/LevenbergMarquardt.h:1-18`. Extra
  MINPACK obligations, no gain over the existing desktop LM
  (`lenscal.c`, `dist_lm`) and the core Tukey IRLS
  (`core/ps_align.c:1194-1222`; scale 4·median of the 2D residual norm, about
  4.7 sigma per axis, consistent with the usual 4.685). Decision: **not
  useful**.

### 3.6 Adobe DNG SDK 1.7.1

Licence. Code: "DNG SDK License Agreement" (`dng_sdk_1_7_1/LICENSE.txt`):
non-exclusive, worldwide, royalty-free right to use, reproduce, modify,
distribute and sublicense for any purpose; conditions: keep copyright
notices, indemnify Adobe when distributing in a commercial product (s.5), no
use of the Adobe/DNG trademarks (s.6), termination on breach (s.7),
California law. The accompanying Documentation (in the zip only
`documents/dng_validate.pdf` and the ReadMe files) may be copied in limited
number but not modified. The DNG specification is not part of the SDK: the
LICENSE ends by saying it "is not included in the DNG SDK" and points to
Adobe's DNG page for its licensing; the spec page numbers cited below come
from the separately published DNG 1.7.1 specification and were not
re-checked in the adversarial pass. Every `dng_sdk/source` header carries the Adobe
notice; `dng_jpeg_memory_source.cpp/.h`, `dng_deprecated_flags.h` and
`dng_jpeglib.h` have no header. Bundled libjpeg, libjxl (with brotli and
highway) and XMP SDK (with expat and zlib) keep their own licences. The
licence is permissive but not MIT, so SDK code stays out of `ps_core`;
running `dng_validate` for testing is allowed. Separately, the DNG
Specification patent licence (published by Adobe; mirrored in AOSP
`external/dng_sdk/PATENTS`, lines 54-57) requires a Compliant Implementation
to display "This product includes DNG technology under license by Adobe
Systems Incorporated." prominently in its source code and documentation.
The AOSP copy is the older text with the old company name; the existing
notices in this repository use "by Adobe." (finding F9).

Components (all `dng_sdk/source/`, build 2835):

- **FixVignetteRadial (opcode 3).** `dng_lens_correction.cpp:2448-2500`
  (validity: finite terms, centre in [0,1]), `2536-2576`
  (g = 1 + k0 x + ... + k4 x^5, x = r^2), `2615-2680` (56 parameter bytes),
  `2711-2850` (centre as fraction of bounds, r = 1 at the farthest corner of
  the full stage-3 image, pixel-centre half step, 16-bit gain table sized
  from max(g(0), g(1))), `2938-2948`; `dng_reference.cpp:2381-2427,
  2627-2690`; spec pp. 110-111. This project's writer (`core/ps_lens.c:531-536`,
  `core/ps_lens.h:17-19, 101`) matches the layout and formula; the corner
  normalisation makes the same coefficients valid at x1 and x2. Decision:
  **reference/validation only** (finding F13 for the table note).
- **WarpRectilinear2 (14) and WarpRectilinear (1).**
  `dng_lens_correction.h:228-256`; `dng_lens_correction.cpp:319-340,
  490-530, 609-630, 682-702, 1201-1262, 1265-1290, 1690-1760, 1903-1960,
  2006-2013, 2063-2135, 2149-2195, 2201-2216`; spec pp. 106, 120-122. This project's
  serialiser (`core/ps_lens.c:537-551`) writes 176 (N = 1) or 472 (N = 3)
  parameter bytes, matching `ParamBytes`; the Nikon mapping direction
  (ideal to real) and monotonicity/corner checks (`core/ps_lens.c:399-413`)
  agree. The SDK puts the warp centre at W/2 (pixel index as coordinate),
  0.5 px from the geometric centre (W-1)/2; under 1e-4 of the radius.
  Decision: **reference/validation only**.
- **Opcode list framing and versions.** `dng_opcode_list.cpp:108-127,
  131-172` (including the rule that a reader which applied an optional
  WarpRectilinear2 skips an immediately following WarpRectilinear),
  `194-226`, `260-330`; `dng_opcodes.cpp:110-159` (optional opcode newer than
  the reader is skipped; an invalid one still throws, 138-143);
  `dng_image_writer.cpp:7597-7607, 8144-8145, 8246-8318`. This project writes
  DNGVersion 1.4.0.0 and DNGBackwardVersion 1.3.0.0
  (`core/ps_dng.c:221-224`) with all opcodes optional
  (`core/ps_lens.c:161`). Adobe's writer starts at 1.4.0.0 / 1.1.0.0
  (8144-8145), raises DNGVersion to 1.6 only for required 1.6 opcodes
  (`HasDNGOpcode_1_6 (negative, false)`, 8245-8252) and the backward
  version only through `MinVersion (false)`, which ignores optional opcodes
  (8273-8280), or for CFA layout >= 6 (8282-8286). For this project's uncompressed LinearRaw file
  it would therefore write 1.4.0.0 / 1.1.0.0. This project's DNGVersion matches; this project's
  backward version 1.3.0.0 is more conservative (it turns away 1.1/1.2
  readers that could read the file) but is valid. Decision: **reference
  only**.
- **Tag validation.** `dng_ifd.cpp:3512-4600, 1608-1615, 1764-1768,
  1807-1872, 2443-2445, 2517-2529`; `dng_shared.cpp:176-178, 292-301, 679,
  2504, 2588-2667, 4406-4620`; `dng_camera_profile.cpp:265-290, 859-884,
  892-1010`; `dng_exif.cpp:1290-1322, 1959-1964, 2075-2166, 3817-3822`;
  `dng_flags.h:554-556` (max side 65000, 512 MP). Every tag written by
  `core/ps_dng.c:193-299` passes the type, count and value checks; the x2
  image (16512x11008, 181.8 MP) is within limits. Only a LensInfo zero entry
  can warn (finding F10). Decision: **reference only**.
- **Colour tags.** `dng_camera_profile.cpp:265-330, 859-884, 892-1010`;
  `dng_shared.cpp:4430-4620`; `dng_tag_codes.h:354-380`. This project's single
  illuminant profile (ColorMatrix1 D65, illuminant 21, AsShotNeutral =
  reciprocal multipliers, `nef_io.c:1038-1047`, `advanced.h:300-303`) is
  valid; avoid illuminant 255 / IlluminantData, which force backward version
  1.6. Decision: **reference only**.
- **NoiseProfile / BaselineNoise.** `dng_negative.h:74-125, 1682-1700`
  (N(x) = sqrt(S x + O), x in [0,1]); `dng_negative.cpp:940-950`. Decision:
  **independent reimplementation** of the conversion (finding F8).
- **dng_validate.** `dng_validate.cpp:680-1160` (`-v`, `-3`, `-dng`, ...);
  Mac project `dng_sdk/projects/mac/dng_validate.xcodeproj`; it needs full
  Xcode and the XMP SDK and libjxl subprojects, so it is not buildable with
  the Command Line Tools alone. It was not built or run in this study.
  Third-party CMake mirrors and binaries exist but were not examined.
  Decision: **reference/validation only** (opt-in desktop test).

### 3.7 ExifTool

Licence. README lines 171-176 and META.yml line 11: same terms as Perl
(Artistic or GPL); the root LICENSE file is the GPL v3 text. Every
`lib/Image/ExifTool/*.pm` carries the same-terms-as-Perl header (Nikon.pm
14459-14460); no file differs. No code or tables (such as the LensData
decryption tables) may be copied into MIT code; tag offsets and meanings are
facts that can be cited, as `LENS_METADATA.md:320-324` already does.

Components (all `@a0eb57a`):

- **NikonNEFInfo 0xc7d5.** `lib/Image/ExifTool/Exif.pm:4328-4337`;
  `lib/Image/ExifTool/Nikon.pm:12365-12388`. Base at the TIFF header at
  value+10; entry 5 DistortionInfo, entry 6 VignetteInfo. This project's parser
  (`core/ps_lens.c:447-475`) uses the same base and reads the IFD offset
  from the header; it accepts only `II`, enough for Z bodies.
  `nef_io.c:327-337` reads the tag from the raw SubIFD, as Exif.pm says.
  Decision: **reference/validation only**.
- **DistortionInfo.** `Nikon.pm:12390-12423`: 0x04 DistortionCorrection
  (0 No Lens Attached, 1 On (Optional), 2 Off, 3 On (Required)); d1..d3 as
  rational64s at 0x14/0x1c/0x24, matching `core/ps_lens.c:429-445` and
  `core/ps_lens.h:94-97`. ExifTool does not decode the radius at 0x08, the
  degree at 0x10 or e at 0x40. Decision: **reference only** (finding F16).
- **VignetteInfo.** `Nikon.pm:12425-12452`: degree 8 at 0x10, v1..v3 at
  0x24/0x34/0x44, a 4th coefficient "always 0". Matches
  `core/ps_lens.c:415-427`. Decision: **reference only**.
- **LensData 0800 and Z LensIDs.** `Nikon.pm:2880-2890, 5717-5729,
  5810-5878`. No Viltrox entry at this commit (only Laowa 2305 as third
  party), so the 14 mm LensID must come from a real NEF. This project's code matches on
  the Exif LensModel string (`nef_io.h:51-52`). Decision: **not useful**.
- **MakerNote tags used by `nef_io.c`.** `Nikon.pm:1838-1842` (0x0c
  WB_RBLevels; "not sure what the last 2 values are for"), `2150-2155`
  (0x3d), `2177-2182` (0x45), `2669-2674` and `1726-1739` (0x93: 3 Lossless,
  10 Packed 14 bits, 4 Lossy type 2, 13/14 High Efficiency), `2677-2681`
  (0x96), `3281-3292` (0x0e22), `2087-2102`, `2202`. `nef_io.c:395-500`
  matches and accepts only compressions 3 and 10 (`nef_io.h:27`). ExifTool
  does not decode MakerNote 0x0054 (`nef_io.c:222-230, 427-438`). Decision:
  **reference only**.
- **Z 7II tables.** `Nikon.pm:2615-2624, 8717-8860, 9801-10012, 4841/4866`
  (model regex `/^NIKON (Z 7|Z 7_2)\b/`). Confirms the model string. No
  pixel-shift tags exist for the Z 7II. Line 9961 uses `/^NIKON 7/`, which
  never matches the Z 7II (an ExifTool bug, no effect here). Decision:
  **reference only**.
- **Nikon pixel-shift tags on later bodies.** `Nikon.pm:1272-1276,
  1305-1319, 9629-9632, 10327-10329, 12300-12364, 9045/9085`: 4/8/16/32
  shots, delay, interval, PixelShiftActive in 0x56; no per-frame offsets.
  Decision: **reference only** (naming convention).
- **DNG opcode listing and `-validate`.** `Exif.pm:368-393, 4103-4105,
  5800-5815`; `Validate.pm:100-169, 436-470`. Checks headers only, not
  parameters; no warning for OpcodeList3 in IFD0, consistent with
  `LENS_METADATA.md:574, 581`. Decision: **reference/validation only**.

### 3.8 Aspeculum

Licence. MIT ("Copyright (c) 2026 Aspeculum contributors", LICENSE 1-21);
NOTICE.md states no affiliation with Nikon and no firmware; `docs/UPSTREAMS.md:5-11`
states no third-party code; there are no source files and therefore no
per-file exceptions.

Content. One commit, 1,638 lines, all Markdown; `README.md:11` says "Nothing
here runs on a camera yet". It plans a modular extension platform for EXPEED 6
bodies, including a Z 7II C 1.70 port on the same JKWTCN r5 host this
repository builds on. There is no pixel-shift, alignment, noise, demosaic,
DNG or colour code; pixel shift appears only as a planned module
(`docs/PLAN.md:116-125`) and an open memory question
(`docs/spec/module-format.md:147-148, 335`).

Components (all `@85d2f44`):

- **Host study.** `docs/research/z7ii-c170-host.md:1-184` (file size 66 B to
  4 MiB, image+BSS at most 12 MiB, 8 KiB host task stack, SD loaded before
  CFexpress, a failed init leaves the image resident). Cross-checked against
  `host/dual_host.h:5-6`, `extensions/tools/module.py:14, 78`,
  `extensions/sdk/core/native_task.h:24` and `tools/build_slave.py:38`; all
  agree. Decision: **reference only** (finding F17).
- **Rollback study and pre-flash checklist.**
  `docs/research/z7ii-c170-rollback.md:11-24, 126-170`;
  `docs/ports/z7ii-c170-preflash.md:8-12, 46-68, 70-88, 114-135`. Records
  that the camera offered reinstalling stock C 1.70 from the card
  (2026-12-11), that no card or SAPP recovery path is known for the Z 7II,
  card hygiene rules for updates, and package hashes. Decision: **reference
  only** (section 5).
- **Draft `.apm` module format.** `docs/spec/module-format.md:14-27, 40-57,
  109-148, 293-294, 331-350` (2 MiB per-module image+BSS proposal, large
  buffers through a future memory service). Not implemented; the "no big
  BSS" principle already matches the pool-0 arena (`advanced.h:20-34,
  450-464`). Decision: **not useful**.
- **EXPEED 6 survey.** `docs/research/expeed6-bodies.md:19-20, 92-105, 232`:
  `nightglasses/z7ii-qemu` has no licence file and must not be copied;
  `xioi/z6iifw_patch` has two GPL-3.0 files. Relevant to the emulation
  work. Decision: **reference only**.

### 3.9 WonderLantern Z 5 (pixel shift)

Read on 2026-12-23 `@a2ef69a`, after the v0.42.0 merge. Nothing of it was run. Licence:
MIT with the Commons Clause and extra terms (`LICENSE`), so no code can enter this
repository; only general techniques are considered.

- **24-shot mode.** `src/card_module/pxs_capture.inc:506-533`: four sub-pixel phases of
  the four-position square (16 distinct positions) plus one phase shot twice more. The
  16-shot series here already covers the same 16 positions, so 24 shots would add no new
  sample, only about 1.8 dB less noise than 16; 32 shots give 3 dB with even coverage.
  Its "96 MP" is the 2x grid of a 24 MP sensor. Decision: **not useful**.
- **Merge.** Translation only, drizzle with bilinear weights, integer 14-bit means. No
  brightness equalisation, motion handling, noise model or lens correction was found. It
  merges with the measured shifts, because the sensor of the Z 5 did not land where it was
  told (`pxs_hires.inc:231-232`). Decision: **not useful**; the Z 7II
  lands within about 0.1 px of the plan (F18, F23).
- **Capture.** The position command is sent again, up to four times, when the camera
  drops it (`pxs_capture.inc:1331-1365`), and a failed series shows a code with the shot
  number. Decision: **independent reimplementation** (F19, F20).
- **E31.** Their code for a rejected release; one cause was a shot count of zero in the
  remote-control session they shoot through. The capture here does not use that path.

### 3.10 z5-sapp-rescue

Read on 2026-12-23 `@e361fcb`. Its author reports restoring, from a card and without
opening the camera, a Z 5 whose main firmware had been damaged on purpose. The camera-side
program is not published and the result was not checked here.

The method needs an intact boot loader with a card path, the firmware of the sub-processor
that watches the buttons, and addresses and identifiers of that model. None of them is
known for the Z 7II: the boot loader is not part of Nikon's update package, and no member
of the package mentions such a path. The Z 7II also has a second EXPEED 6, which the
method does not cover. Decision: **reference only**; a camera that cannot reach its menus
is a case for service (section 5).

Possible work without any risk for a camera: look in the sub-processor image of the
package for a start-up key combination, and run the update in the emulator to log which
flash ranges it writes.

## 4. Findings that affect the current implementation

Severity is the estimated effect on Z 7II output or camera stability. Items
marked "estimate" come from reading the code, not from a run on real data.

### Confirmed agreement (no action)

- NEF decoding agrees with dcraw/RawTherapee, LibRaw and rawspeed for the
  supported modes: 14-bit lossless (MakerNote 0x96 = 0x46 0x30, tree 5,
  identity curve, seed order) and packed 14-bit (7 bytes per 4 samples, rows
  padded to 16 bytes). `test_nef_io` against LibRaw 0.22.3: 0 mismatches of
  45,749,760 samples on `Z72_0031` (packed) and on `Z72_0027` (lossless),
  0 on the synthetic NEF.
- Black 0x3d (RGGB, 1008), crop 0x45 (16,8 8256x5504), WB 0x0c order
  (R,B,G1,G2), ColorMatrix (13705,...,7618, D65, illuminant 21) and model
  string "NIKON Z 7_2" agree with LibRaw, rawspeed and ExifTool.
- NikonNEFInfo offsets used by `core/ps_lens.c` (d1..d3, v1..v3, vignette
  degree, base) agree with ExifTool. Tested on both CC0 NEFs: the 448-byte
  0xc7d5 value sits in SubIFD1 (`exiftool -v3`), and `ps_lens_shot_parse`
  run on the raw bytes returns d1..d3 and v1..v3 equal to ExifTool's
  RadialDistortionCoefficient1-3 and VignetteCoefficient1-3 (for example
  `Z72_0031`: 0.02218, -0.02517, 0.04790 and 0.10098, -0.05828, 0.41673),
  radius 21.6 mm, e = 0.0610.
- OpcodeList3 framing, FixVignetteRadial and WarpRectilinear2 layouts and
  formulas, DNG versions and the LinearRaw tag set agree with the DNG SDK.
- Structure tensor maths, the LK Hessian inverse and `psa_solve3` show no
  overflow in the tested ranges; the SAD parabola vertex and the bilinear
  weights in `ps_align.c` are correct.
- G1/G2 imbalance on the Z 7II is negligible (within ±0.2 % above 256 DN).

### F1. White level 16383 is above the Z 7II clip point (closed: measured, 16383 is right)

Resolution (2026-12-13): public over-exposed Z 7II NEFs (Imaging Resource gallery and lab
shots, lossless at ISO 31–25600 and packed at ISO 102400) clip at 16383 on all four CFA
sites, and the response is linear within 0.3 % up to about 16000 (RESULTS.md, "Clip
level"). The 15520 of rawspeed and 15311 of LibRaw are conservative; the magenta case below
does not occur. 16383 is now `PS_Z7II_WHITE` (`core/ps_core.h`). What remained, fully
clipped output at 65533–65534 just below WhiteLevel and clipped edges read as motion, is
fixed in `ps_merge`. Skipping clipped samples where unclipped ones exist was measured and
rejected (chart 2 stops over: 46.4 → 22.5 dB), because in an equal-exposure burst those
unclipped samples come from neighbouring scene points. The text below is the original
finding.

Evidence: rawspeed `data/cameras.xml:4129-4164` @b94b92b sets white 15520 for
both 14-bit modes of "NIKON Z 7_2"; LibRaw 0.22.3 `raw-identify` on
`Z72_0031.NEF` reports a linearity limit of 15311 (its generic
`maximum/1.07` rule, LibRaw `src/utils/open.cpp:1295-1300` @70513b5). This
repository assumes 16383: `advanced.h:35` (`ADV_WHITE=16383`, also 215 and
365), `core/ps_core.h:83`, `core/ps_align.c:484` (node clip test
`>= c->white`) and `1501` (default 16383 when no white is given),
`core/ps_merge.c:1505-1508` (scale `65535/(white-black)`),
`output.c:135`, `dng.h:53`. `core/ps_dng.c:228-230, 251-252` then write
WhiteLevel 65535 and LinearResponseLimit 1.

Consequence: a photosite clipped at about 15520 becomes about 61,860 in the
DNG. Converters (for example darktable `src/iop/highlights.c:1339-1340`) do
not treat it as clipped, so blown areas turn magenta after white balance.
`core/ps_merge.c` has no clip or saturation test at all (no match for
`clip` or `satur`), and the alignment node test at `ps_align.c:484` only
fires at 16383, so clipped and unclipped samples are averaged. Neither CC0 Z 7II sample has a pixel above 7985 DN, so the clip
point has not been observed directly.

Action: shoot one deliberately overexposed Z 7II NEF (lossless and packed)
and measure the clip level per channel. Then use that value (about 15520)
for clip tests in alignment and merge, and either map it to 65535 or write
LinearResponseLimit = (Wclip-1008)/(16383-1008), about 0.944. In
`ps_merge`, skip samples at or above Wclip when an unclipped sample of the
same channel exists, keeping saturated output only where every frame is
clipped (the darktable merge-HDR policy, `control_jobs.c:640-679`).

### F2. No per-frame brightness (gain/offset) compensation (closed: measured, gain equalisation added)

Resolution (2026-12-13): `synth`/`eval --gain-jitter` confirmed the estimate. With 3 %
frame gain drift, 4 frames, the coverage fell from 246 to 176 of 255 (`adaptive`, the merge
falling back to the reference) and PSNR by 2.2 dB (`adaptive`) and 4.1 dB (`fast`); the
alignment grid error almost doubled on the image scene. `ps_align` now estimates a gain per
frame and channel, as the median ratio of 64 × 64 px block means to the reference over
well-exposed, unclipped blocks (Q16, one `ps_udiv32` per block), applies a running green gain
in the node search, and `ps_merge` scales the frame rows before robustness, veto and
accumulation. 3 % drift: `adaptive` 48.14 → 50.35 dB (50.37 without drift), coverage back to
246. Histogram quantile ratios (the RawTherapee approach) were measured and rejected: on
aliased detail they read up to 1.4 % without any drift. DIS-style offset/gain normalisation
per ICA patch was measured and rejected too: it changed results without drift (up to
−1.1 dB in moving areas). Offset (black) drift is not corrected (RESULTS.md, "Frame
brightness"). The text below is the original finding.

Evidence: RawTherapee equalises frames by per-channel histogram median ratio
(`pixelshift.cc:282-302, 661-756`); ECC (`ecc.cpp:551-609`) and DIS
(`dis_flow.cpp:842-844`) normalise for gain and offset. A grep for gain,
flicker or illumination in `core/ps_align.c`, `core/ps_merge.c` and
`core/ps_core.h` finds only unrelated comments ("gained ... dB",
"illuminated image" for the dark-row noise fit), no compensation; `mg_veto` (`core/ps_merge.c:796-884`) compares
raw values and accumulation sums raw values. The capture uses the silent
(electronic, rolling) shutter (`ARCHITECTURE.md:35`), so LED or mains
flicker and light changes over a 4 to 32 frame series are plausible.

Estimated effect with defaults `rob_s2 = 12`, `rob_t = 0.12`
(`core/ps_common.c:99-101`) and alpha about 0.55 at ISO 100, in a flat area
at about 12,000 DN:

- merge robustness (`core/ps_merge.c:943-983`): a 1 % gain error gives a
  distance of about 4.8 and R about 0.3; from about 1.5-2 %, R reaches 0 and
  the area silently falls back to the reference frame;
- same-site veto (z^2 = d^2/(2·noise + ...), threshold 5): from about
  2.5-3 % gain error z^2 exceeds 5 and whole pairs are vetoed;
- ICA: `b = sum(g*r)` picks up `(gain-1)*sum(g*I)` plus an offset term.

The synthetic generator (`synth.c`) models neither gain jitter nor flicker,
so the tests cannot see this.

Action: add a synth option for per-frame gains 0.97-1.03 and offsets
±20 DN and measure coverage, PSNR and alignment RMS. If the effect is
confirmed: estimate a per-frame, per-channel Q16 gain from the histogram
median ratio to the reference (or from accepted pass-1 nodes, one
`ps_udiv64` per frame) and apply it before robustness, veto and
accumulation; in `psa_warp`/`psa_delta`, subtract
`(sum(g)*sum(r)) >> 10` for 32x32 patches (DIS-style offset normalisation).

### F3. Noise model has no PRNU term (medium-low, estimate)

Evidence: RawTherapee uses var = shot + read^2 + (0.01·signal)^2
(`pixelshift.cc:45-57, 423`); ours is var = alpha·x + beta. In the same-site
veto the two samples come from different physical pixels, so the denominator
misses 2·(p·x)^2. At p = 1 %, x = 12,000 DN, alpha = 0.55 the expected z^2
is about 3.2, and about 4.4 at ISO 64, close to the threshold of 5. The
consensus fit rejects bins outside 0.7-1.4x the line, so alpha does not
absorb PRNU. The real Z 7II PRNU is unknown.

Action: measure PRNU from pairs of flat frames; add an optional p^2·x^2
term to the veto denominator; add PRNU (0.3-1 %) to `synth.c`.

### F4. Q16 affine slopes limit corner accuracy (closed: slopes Q24, demeaned 2 × 2 solve)

Resolution (2026-12-13): `ps_affine_fit` (`core/ps_align.c`) keeps slopes in Q24 inside
`ps_align` (`ps_field.affine_q16` stays Q16 for reporting) and solves a demeaned 2 × 2 system
equilibrated to 30 bits instead of the 3 × 3 system at 19–20 bits. Against a long-double oracle
(`tests/test_affine_fit.c`, 30,000 whole-frame grids) the corner error went from at most 0.072 px
to at most 0.0029 px, which is the Q8 rounding of the translation (RESULTS.md, "Affine fit
precision"). The text below is the original finding.


Evidence: `core/ps_align.c:28` (format), `1072-1150` (`psa_model`,
`psa_fit_once` with `qo = {9,9,0}`), `1343-1345`. With `psa_solve3`,
`psa_div_shift` and `psa_bits64` copied verbatim (`core/ps_align.c:61-79,
1071-1103`) against a double LDLT oracle on 8256x5504 noiseless node grids
(steps 128 and 512, slopes up to ±1/32, translations up to ±100 px): integer
error up to 13.5 Q8 = 0.053 px against 0.8 Q8 for double. With finer output
(`qo = {17,17,8}`) the same cases drop to 0.6 Q8 = 0.002 px; one Q16 slope
LSB is 0.063 px at the frame edge. This exceeds the 0.03 px floor
(`PSA_TILT_T2`). `field_model` 2 hides it only where nodes have accepted
neighbours.

Action: store and evaluate slopes in Q24 with int64 in `psa_model` (slopes
up to 1/16 fit in int32 at Q24), or keep a higher-precision internal copy and
use Q16 only for reporting.

### F5. Affine fit centred on the frame, not on the node mean (closed: demeaned on the weighted means)

Resolution (2026-12-13): positions and displacements are centred on their weighted means
(rounded, with the exact remainder correction) before the solve, and the translation is moved
back to the model centre in int64. On clustered, sparse and banded node sets (90,000 cases)
the corner error against the oracle went from up to 14–45 px to at most 0.0030 px, and the
unexpected translation-only fallbacks from 8,316 to 0 (RESULTS.md, "Affine fit precision").
The clustered-node test is `tests/test_affine_fit.c`, not `tests/test_core_align.c`. The text
below is the original finding.


Evidence: same code as F4. With nodes in random sub-rectangles: integer error
up to 58 Q8 = 0.23 px (double 1.1 Q8), about 4.5 % of solved cases above
16 Q8, and about 28 % of cases refused as ill-conditioned (fallback to
translation only). Recentring on the weighted node mean before the same
`psa_solve3` (Umeyama-style, `Umeyama.h:94-171`) brings the worst case to
14 Q8, only 13 of 12,435 cases above 16 Q8, and refusals from 5,505 to 2,893.

Action: in `psa_fit_once`, compute the weighted mean of node positions (one
`ps_sdiv64`), accumulate with `X - xb`, `Y - yb`, solve, and convert the
translation back to the centre in int64 before rounding to Q8. Add a
clustered-node case to `tests/test_core_align.c`.

### F6. PDAF rows are not handled (low at base ISO, unverified under flare)

Evidence: RawTherapee knows period 12 for the Z 7 (`camconst.json:2111-2115`)
and filters those rows (`pdaflinesfilter.cc`); it has no Z 7_2 entry. On one
Z 7II frame G at raw row y = 5 (mod 12) reads +0.17 to +0.23 % (depending
on the sample mask) and R rows 2, 8 (mod 12) +0.25 %; the lossless frame
`Z72_0027` shows the same phases. A grep for pdaf or banding in the pixel_merge sources and
docs finds nothing. At base ISO this is well below noise (about 23 DN against
σ√2 of about 105 DN at 10,000 DN); under backlight or flare PDAF pixels can
deviate by several percent, which would show as faint periodic striping and
false vetoes in highlights because the PDAF rows land on different scene rows
in each frame.

Action: measure on more Z 7II NEFs (backlit, high ISO, lossless) before any
code change. If confirmed, apply a per-frame row gain for rows ≡ 5 (mod 12)
estimated against rows y±2 (one integer pass), or lower the accumulation
weight of PDAF-row samples. Keep it off by default until validated.

Status (2026-12-13): documented, no code change. Re-measured on both CC0 NEFs: per raw row
phase (mod 12) and CFA site, the mean of v(y) / ((v(y−2) + v(y+2)) / 2) − 1 over samples of
200–12,000 DN above black where the two neighbours agree within 10 %. The excess is
+0.41–0.46 % on R rows 2 and 8, +0.36–0.37 % on B rows 1 and 9, +0.32–0.33 % on G2 row 5 and
+0.22–0.25 % on G1 rows 2 and 8, against +0.02–0.19 % on the other phases (`Z72_0031` and
`Z72_0027` agree within 0.05 %). That is under 0.5 % of the signal, below the shot noise of
one sample at ISO 100 up to the clip (71 DN against σ ≈ 82 DN at 15,375 DN), and in a
pixel-shift merge the rows fall on different scene
rows in each frame, so it averages down. No backlit or high-ISO Z 7II NEF was available to
check the flare case.

### F7. ISO fallback noise table has the wrong beta scaling (medium for the desktop reference, low for the core)

Evidence: `core/ps_align.c:629-638` (`psa_noise_iso`, now `ps_noise_profile`) and
`tools/z7ii_pixelshift/src/reference.c:317-329` (`rf_iso_model`) use
beta = 9·(ISO/100)^2 DN^2, i.e. beta/alpha = 18·ISO/100 DN. darktable's
Z 7_2 profile gives a green beta/alpha of 4-16 DN from ISO 64 to 51200
(table in 3.3). The table is about right at ISO <= 100 but about 60x too
high at ISO 1600 and about 150x too high at 6400. In the core this matters
only when fewer than 2 bins are usable; the desktop reference always clamps
beta to [0.25, 4]·b_iso (`reference.c:400-401`), a floor of 576 DN^2 at
ISO 1600 against about 16 DN^2 in the synth truth (`synth.c:1069-1071`) and
about 30 DN^2 implied by darktable, which biases reference-versus-core
comparisons at high ISO. Alpha (proportional to ISO) agrees with darktable.

The same ratio gives an ISO 100 beta of about 2.7 DN^2 for the measured
alpha 0.42 on `Z72_0031` (`RESULTS.md:131`), against 16.75 DN^2 returned by
`psa_noise_dark_beta`, which is consistent with the known texture inflation
of the noise estimate. RawTherapee's constants give independent priors for
the real-data sets: A7R III ISO 100 alpha about 0.30 DN and beta about
1.6 DN^2 (this project's fit: 0.35 and 0.75, `RESULTS.md:1140-1142`); for the K-3 III
set (ISO 800) RT borrows K-3 II data (`pixelshift.cc:629-631`, ePerIso 0.35
at 468), giving alpha of roughly 5 DN before level scaling, against this project's
erratic 18.3, 1.67, 7.74 and 12.6. These priors take RT's table e-/DN times
65535/(white-black) (`pixelshift.cc:643-647`) and leave out RT's user
tolerance factor 2^(eperIso-1) (`pixelshift.cc:641`, default eperIso 0, so
x0.5, `params/raw.cc:157`). They are approximate priors, not ground truth.

Action: measure raw-domain alpha(ISO) and beta(ISO) per CFA channel from
Z 7II dark frames and flat-frame pairs; replace the beta ~ ISO^2 rule with
that table (or beta = alpha·r(ISO) with r of 4-16 DN); use darktable's
ratios only as a cross-check (the data file is GPL). Check whether the synth
high-ISO read noise (6 DN at ISO 6400) is too low.

Status (2026-12-13): the core fallback `psa_noise_iso` now uses published Z 7II
measurements (DESIGN.md "Noise profile": α = ISO/228, β from the measured read
noise, 8.2 DN at ISO 1600 and 26 DN at ISO 6400, so β/α of 7-24 DN), also used to
cap the alignment line (RESULTS.md "Alignment noise cap"). The synth noise is unchanged.

Status (2026-12-13, later): the desktop reference `rf_iso_model` now takes the same
profile (`ps_noise_profile`) instead of β ∝ ISO², so the floor of its β clamp at
ISO 1600 is 0.25 × 67.6 = 17 DN² instead of 576 DN² (RESULTS.md "Small fixes"). Still open: a dark-frame and
flat-pair calibration of the camera at hand, PRNU (F3), and the synth high-ISO read noise
(6 DN at ISO 6400 against 26 DN in the profile).

### F8. NoiseProfile (51041) is never written (medium for users of profiled denoise)

Evidence: `core/ps_dng.c:263` writes the tag only when `has_noise_profile`
is set; `nef_io.c:1051` sets it to 0 and the camera glue never sets it. The
DNG keeps Model "NIKON Z 7_2", so darktable applies the single-frame Z 7_2
profile (`exif.cc:1103-1150` reads a NoiseProfile when present), overstating
the merged image's noise variance by roughly the effective frame count.
Today only BaselineNoise = 1/sqrt(frames per output sample) is written
(`tools/z7ii_pixelshift/src/main.c:899-900`, `advanced.h:305-307`).

Action: after the noise-estimate fix lands, write per plane
S = alpha_eff/(W-black) and O = beta_eff/(W-black)^2 in the SDK convention
N(x) = sqrt(S x + O), x in [0,1] (`dng_negative.h:74-125`), where alpha and
beta are in raw DN and alpha_eff, beta_eff are the single-frame values
divided by the effective number of merged samples (or a conservative value).
The linear scale to 65535 in the DNG does not change S and O because x is
normalised. Verify that darktable's profiled denoise
picks it up. A wrong profile is worse than none, so this depends on F7.

### F9. DNG patent-licence notice missing from the new writer (closed: notice added)

Evidence: `dng.h:2` and `advanced.h:2` carry "This product includes DNG
technology under license by Adobe."; `core/ps_dng.c`, `core/ps_dng.h` and
`tools/z7ii_pixelshift` (README and sources) do not.

Action: add the notice to those files and to the desktop tool README.

Status (2026-12-13): done. `core/ps_dng.c`, `core/ps_dng.h`, the desktop sources that write
DNG (`main.c`, `nef_io.c`), the tool's `--license` text and its README carry the sentence
required by the Adobe DNG patent licence, "This product includes DNG technology under
license by Adobe." (wording checked on Adobe's DNG SDK download page).

### F10. LensInfo zero entries (closed: written as 0/0)

Evidence: LensInfo (50736) and LensSpecification (0xA432) are copied from the
NEF unchanged (`core/ps_dng.c:186-191`, `advanced.h:323-327`,
`nef_io.c:1060-1061`); a 0/1 entry makes `dng_exif.cpp:1303-1320` warn "Zero
entry in LensInfo tag--should be undefined". This only concerns lenses whose
NEF carries a zero entry; both CC0 samples have 240/10 700/10 280/100
280/100 (24-70 mm f/2.8, no zero entry).

Action: write a zero numerator as 0/0 in `dng_ent_lens_spec`.

Status (2026-12-13): done; `tests/test_core_common.c` (`test_dng_lens_spec`) checks that
{24, 70, 0/1, 0/0} is written as 240/10, 700/10, 0/0, 0/0 in both LensInfo and
LensSpecification. Output of the CC0 NEFs is unchanged (no zero entry).

### F11. ICA loop has no oscillation handling (closed: tested, no change; periodic scenes remain open)

Evidence: OpenCV LK backs off half a step and stops when delta is about
-prevDelta (`lkpyramid.cpp:788-792`); `core/ps_align.c:984-999` stops only on
|delta| < 4 Q10 or after `ica_iterations = 4`. An oscillating node on
near-Nyquist texture ends on whichever extreme iteration 4 reaches; its
residual-based confidence probably down-weights it.

Action: add a test node with a periodic texture near the green-quad Nyquist
limit; optionally adopt the integer half-step rule
(if |dx+pdx| < 3 and |dy+pdy| < 3 Q10, back off by delta/2 and stop).

Status (2026-12-13): tested, the ICA is not changed. An instrumented copy of the core
counted 2 sign-reversal patterns in 3,299 ICA runs on crossed gratings of 4.2–5.6 px period
(805 runs stopped at the 4-iteration limit, all of them kept); the OpenCV-style half-step
rule triggered on 13 nodes and changed no frame result. Grating nodes pass the texture
test, but the SAD search locks them one period off with full residual confidence; the
robust fit rejects them when other texture is present. `tests/test_ica_oscillation.c`
(ctest) puts the gratings in the centre of a chart burst: 108 of 108 frames aligned, worst
centre error 0.109 px in `fast`, `adaptive` and `handheld`. Open: when the gratings cover
the whole frame, frames are accepted far off (worst 4.6 px `fast`, 8.2 px `adaptive`,
53 px `handheld`, in 4, 7 and 11 of 12 cases). The cause is periodic ambiguity of the SAD
search, not ICA oscillation, and there is no plausibility test against the nominal offset.

### F12. Reader coverage of the lens opcodes (documentation)

- RawTherapee reads OpcodeList3 only from SubIFD1 and knows only opcodes 1
  and 3 (`lensmetadata.cc:775-842` @ed85e66), so it applies neither of this project's
  opcodes; `LENS_METADATA.md:576` still lists RawTherapee as "not checked".
- darktable applies FixVignetteRadial and skips WarpRectilinear2, as
  documented.
- This project writes DNGVersion 1.4.0.0 next to a DNG 1.6 opcode. The SDK shows that
  Adobe's own writer does the same for optional opcodes, so this is
  spec-conformant; no change is required. (Adobe would write
  DNGBackwardVersion 1.1.0.0 where this project writes 1.3.0.0; both are valid.)
- The SDK skip rule (`dng_opcode_list.cpp:138-166`, spec p.121) would allow
  a WarpRectilinear fallback right after WarpRectilinear2 for DNG 1.3-1.5
  readers; the design's choice not to add it (`core/ps_lens.h:35-37`) is
  spec-legal.

Action: record the RawTherapee behaviour in `LENS_METADATA.md` (by the team
that owns it). Do not move the image into a SubIFD for RawTherapee.

### F13. Optional opcodes can still reject the whole file (closed: tested)

Evidence: `dng_opcodes.cpp:138-143` throws a bad-format error even for an
optional opcode with non-finite terms, a centre outside [0,1], an invalid
radius range or a plane count other than 1 or 3. The current writer emits
constant valid centres and ranges and finite coefficients (`lx_bits` returns
0 on overflow). The SDK sizes the 16-bit vignette gain table from
max(g(0), g(1)) only (`dng_lens_correction.cpp:2797-2830`); this project's parser
accepts gains of 1/2 to 64 anywhere (`core/ps_lens.c:385-397`), so a gain
peaking between centre and corner could saturate the table.

Action: unit test that every emitted double is finite and cx, cy are in
[0,1]; consider requiring a monotonic vignette gain or a maximum at an
endpoint.

Status (2026-12-13): `tests/test_lens.c` (`test_opcode_validity`) decodes every
OpcodeList3 the writer emits and checks the SDK conditions (finite terms, centre in [0,1],
plane count, radius range, gain ≥ 1/2): 180 table and fixture lists at 1x and 2x, both CC0
shots and 20,000 random NEFInfo blocks (11,880 accepted), all valid. Interior gain maxima
are counted, not refused: none in the table or the CC0 shots, 1,488 in the random blocks.
The SDK clips such a table at its end-point maximum rather than rejecting the file, so the
parser keeps its 1/2–64 range.

### F14. Desktop and harness hardening (closed)

- `nef_io.c:477` accepts a packed strip of at least `row_bytes*h`; require
  the exact size as LibRaw and the camera glue do.
- `wrap.c:137` uses `color.maximum` as white for Sony ARW; LibRaw stores the
  real level in `linear_max` (`sony.cpp:2258-2268`). Use
  `min(maximum, linear_max[c])` when `linear_max[c] > black`.
- If 12-bit NEFs are ever accepted, divide the 0x3d black by 4
  (`open.cpp:1238-1252`).

Status (2026-12-13): `nef_io.c` now requires the exact packed strip size (`tests/test_nef_io.c`:
+16 and −16 bytes refused, exact accepted). `wrap.c` uses LibRaw's `linear_max[c]` as white
when it lies above black and below `maximum`, except for Nikon, where LibRaw derives
`linear_max` as maximum/1.07 (15311) while the measured clip is 16383 (F1). Measured:
A7R III 15360 (the data still clip at 16383: 22,675 samples at 16383, 2,086 in
15360–16382, so 15360 is Sony's specified linear limit, not an observed clip), K-1 16317,
K-3 III 16375. The 12-bit black stays open (12-bit NEFs are refused).

### F15. Absolute pivot threshold in the desktop lens calibration (closed: relative test)

Evidence: `tools/z7ii_pixelshift/src/lenscal.c:27-50` (`lc_solve`) uses an
absolute 1e-300 pivot test on normal equations (callers at 359, 408, 437,
512, 546, 782), so near-singular fits pass unnoticed.

Action: use a relative threshold (pivot < eps·max|diag|·n) or column
scaling, or a small double QR.

Status (2026-12-13): `lc_solve` refuses a pivot at or below 1e-13 · n · sqrt(a_ii a_jj) of
the input matrix (row exchanges tracked); the elimination is unchanged. `tests/test_lenscal.c`:
a fit scaled by 1e-152 now solves (the old test refused it), a nearly collinear fit
(1e-9) is refused, every other figure is identical; the smallest relative pivot in the
real fits is 8.8e-5.

### F16. DistortionInfo byte 4 values 2 and 3 are untested (closed: Off drops the warp)

Evidence: ExifTool `Nikon.pm:12398-12405`: 2 = Off, and ACR uses the field
to decide whether to apply the built-in profile. `core/ps_lens.c:432`
rejects only 0, and `LENS_METADATA.md:549` states the setting is deliberately
ignored. A shot with auto distortion control Off therefore still gets a
WarpRectilinear2. ExifTool also leaves the meaning of WB_RBLevels values 3
and 4 open (`Nikon.pm:1838-1842`), while `nef_io.c:409-423` treats them as
G1/G2; harmless when they are 1/1.

Action: add tests for byte 4 = 2 and 3 and keep the chosen behaviour
documented.

Status (2026-12-13): decided as ACR does. Byte 4 = 2 (Off) writes no WarpRectilinear2,
neither from the shot nor from the table; 1 and 3 use the coefficients; any other value
makes the block ignored (the table then applies). `tests/test_lens.c` covers 1, 2, 3, 4 and
a repeated entry. Both CC0 NEFs carry 1, so their output is unchanged. WB_RBLevels 3 and 4
are still read as G1/G2.

### F17. Native task stack size is documented as unknown but is 8 KiB (medium for camera stability)

Evidence: `CAMERA_INTEGRATION.md:370` says "The native task stack size is
not known"; `extensions/sdk/core/native_task.h:24` sets
`*(z72_u32 *)(descriptor+8)=8192;`, and `job.c:91-92` starts the merge
worker through `z72_native_task_start`. Aspeculum's host study reads it the
same way (`docs/research/z7ii-c170-host.md:36, 97`). The documented deepest
chain is about 4.5 KB (`merge_write_image` → `merge_write_advanced` →
`ps_align` → `psa_noise_estimate` 1,184 B → ...), leaving about 3.5 KB for the
native file and allocation calls, whose stack use is unmeasured. An overflow
would hang or crash the camera during a merge; removing `Z72APP.BIN` from the
card recovers, but the risk is avoidable.

Action: state 8 KiB in the integration document (owner team); add a build
check that fails when the static `-fstack-usage` chain exceeds about 5 KB;
keep large arrays (such as the two 64-entry int64 noise-fit tables) off the
stack, for example in the pool arena; if possible, paint the worker stack in
the emulator and measure the high-water mark including native calls.

Module size (host limit 4 MiB file, 12 MiB image+BSS; `host/dual_host.h:5-6`,
checked by `extensions/tools/module.py:14, 78-79`) and the output drive
(`output.c:527` is replaced by the source NEF drive at `output.c:545-546`)
were checked and are fine. The cortex-a7 slave and cortex-a9 master targets
(`tools/build_slave.py:38`, `tools/build.py:74`) match `DESIGN.md:21-23`.

### F18. The standard formats do not warn about a displaced frame (high for a displaced series, fixed 2026-12-23)

`output.c`, `merge_align`: each frame started from `merge_nominal` and took the measured
shift only when `merge_select_fit` found it within half a pixel of the nominal one. If the
sensor landed far away, TIF, NEFX, JPEG and DNG are merged at the nominal position, the
result shows ghosts and the menu said it was saved. The advanced formats do report frames
that did not align. Upstream issue 7 describes such series (about three times the expected
shift) with an early version.

Counting the frames that `merge_select_fit` rejects is not usable as a warning: in synthetic
sixteen-shot series with every frame in place it rejects a third of them or more (F23). The fix
is a separate check, `pixel_merge/placement.h`: the reference greens against the frame at the
nominal position and one raw pixel around it, with the same smoothing on both. On synthetic
series from a sample NEF and from the test chart:

| Series | Frames | Reported |
| --- | ---: | ---: |
| In place: noise up to ISO 6400, motion, flicker, clipping, 0.12 px jitter | 108 | 0 |
| Displaced by 1 to 3 px, base ISO | 14 | 14 |
| Exchanged frames, 1 to 2 px, base ISO | 6 | 6 |
| Displaced by 1 to 1.5 px, ISO 400, low-contrast scene | 3 | 0 |

The filter must answer alike on a green site and beside it: a first version that did not
reported good series of straight edges. `tests/test_placement.c` covers edges and stripes at
several angles, noise, a brightness change and displaced frames.

First series on a camera (2026-12-24, sixteen shots, 14 mm, f/8, 2 s, ISO 64, indoors): the
sensor reached all sixteen positions, 0.17 px or less from the plan on each axis (0.09 px RMS) by the
desktop alignment,
and the DNG has the same pixels as the host run of the same code. The notice said 8 of 16,
wrongly: a curtain on the right third of the picture had moved, and three of the eight columns
were enough. Now five are needed. That series gives 16 of 16, and the displaced handheld
series above are still reported, with all eight columns.

It is a notice; the file is saved and its pixels do not change. In a dim or plain scene few
columns can tell, and then a displaced frame is not reported.

### F19. A lost position command ends the series (medium, fixed 2026-12-23)

`capture.c`, `pixel_capture_grid`: outside calibration the first `wait_position` that
failed ended the series. Whether the Z 7II ever drops the command is not known.

Now the position is sent up to three times. Each time the capture waits until the bus is idle
and the sensor is settled, and it stops at once if a reply is pending, if the user ends the
series or if the camera powers off. Calibration rounds keep their own rule, because they
record what the sensor did.

### F20. A failed series shows no message (medium, fixed 2026-12-23)

`capture.c`, `pixel_worker`: a normal series that failed returned to idle. The only trace was
that its NEFs are not tagged, so the merge list does not show them.

Now live view shows the reason and the shot number for ten seconds, in the menu language
(`calibration_hud.h`). Nothing is shown when the user ends the series.
`tools/z7ii_pixelshift/scripts/series_harness` runs whole series of the real `capture.c`
against a simulated sensor, shutter and live view, and covers F19 and F20.

### F21. FX and size L are not checked before a series (low, open)

The help text asks for them, but the series starts without checking, and other areas or
sizes cannot be merged.

### F22. The drift-resistant order is used only with 16 shots (low, open)

`PIXEL_COLUMN_ORDER_SHOTS` limits the column order to 16 shots, where it cut the mean Y
step error from about 0.08 to 0.019 px (`docs/pixel-shift-measurements.md`). To be tried
with 32 on a camera.

### F23. The measured shift of the standard formats comes out short (medium, fixed 2026-12-24)

`alignment.h`, `merge_fit_tile_scaled` solved the shift from gradients of the noisy samples,
which pulls it toward zero. In a synthetic series from a sample NEF at base ISO, a shift of
1 px measured 0.6 to 0.75 px, and at ISO 1600 almost 0. When the short value was still within
half a pixel of the nominal one it replaced it, so a frame that was in place was merged up to
half a pixel off. The advanced formats use another alignment and are not affected.

In the camera series of 2026-12-24 it accepted a value for one frame of fifteen: (-0.06, +0.06) px
where the desktop alignment measures (+0.03, +0.52) and the plan is (0, +0.5). The others used
the plan, which was right to 0.17 px (0.09 px RMS).

Now every frame is merged at its planned position; a frame that is clearly elsewhere can be
reported (F18). Four-shot synthetic series at ISO 64, except the last row:

| Series | PSNR, measured shift | PSNR, planned position | Position error, measured | Position error, planned |
| --- | ---: | ---: | ---: | ---: |
| Test chart, sensor exact | 53.8 dB | 55.2 dB | 0.07 px | 0 px |
| Test chart, 0.1 px jitter | 47.2 dB | 49.2 dB | 0.12 px | 0.11 px |
| Test chart, 0.2 px jitter | 44.4 dB | 44.2 dB | 0.16 px | 0.23 px |
| Photo, sensor exact | 58.6 dB | 58.0 dB | 0.37 px | 0 px |
| Photo, 0.1 px jitter | 58.7 dB | 58.0 dB | 0.37 px | 0.11 px |
| Photo, 0.1 px jitter, almost no noise | 68.8 dB | 72.9 dB | 0.29 px | 0.11 px |

The measured shift scored higher on the noisy photo because its interpolation averages
neighbouring samples: less noise, less detail. With a sensor that misses by 0.2 px or more and
a subject of high contrast the measurement could still help; the camera series does not show
such errors, and calibration (IBIS-calibration.md) is the way to correct them.

## 5. Camera safety notes

The test battery that followed this study (stack, sanitizers and fuzzing, static analysis,
card and power faults, module image and start-up, emulated boot) and the recommended first
use on a camera are in [SAFETY.md](SAFETY.md).

None of the findings above require a firmware flash; every proposed change is
inside the card module or the desktop tool. From the reference material and
the comparison:

- Keep the advanced pixel shift a card module only (`Z72APP.BIN`), with no
  host change. The fallback for a hang or crash inside the module is
  removing it from the card.
- Keep the hash-checked stock C 1.70 package as the way back. Aspeculum
  records that the camera offered the stock C 1.70 update from the card on
  2026-12-11 (`docs/ports/z7ii-c170-preflash.md:8-12`) and that no card or
  SAPP recovery path is known for the Z 7II
  (`docs/research/z7ii-c170-rollback.md`), so a failed flash would likely
  need Nikon service.
- Never leave `Z72APP.BIN`, `Z72SLV.BIN` or a module folder on a card used
  for a firmware update.
- Keep hard rejects, before any merge starts, for NEF modes the decoders do
  not support: lossy (0x93 = 4, ver0 0x44), High Efficiency (13/14) and
  12-bit. Test them on the camera-glue path as well as on the desktop.
- Do not copy from `nightglasses/z7ii-qemu` (no licence) into the emulation
  work.

## 6. Recommended next steps (ordered by value)

1. ~~**Confirm the clip point (F1).**~~ Done 2026-12-13: the clip point is 16383
   (measured), WhiteLevel 65535 and LinearResponseLimit 1 stay, the merge writes exact
   white where every sample clipped, and `tests/test_clip.c` checks that blown highlights
   are 65535 and neutral after WB (RESULTS.md, "Clip level").
2. ~~**Stack budget (F17).**~~ Done 2026-12-13: `scripts/check_stack.sh` bounds the three
   native tasks statically (call graph, recursion and realignment checks, 2,048 B per firmware
   call, 1,024 B margin), `emu/stack_hwm.sh` measures the core on emulated Cortex-A9/A7; the
   noise-fit points moved to the arena and `merge_write_image`'s metadata and TIFF header to
   module statics, so the deepest card read of the merge worker went from 4,400 to 2,160 B of
   module stack (RESULTS.md, "Task stack budget").
3. ~~**Frame brightness robustness (F2).**~~ Done 2026-12-13: gain/offset jitter in
   `synth.c`, failure confirmed, per-frame, per-channel Q16 gain equalisation in both passes;
   the per-patch offset normalisation in the ICA was measured and not kept, and offset drift
   is not corrected (RESULTS.md, "Frame brightness").
4. ~~**Affine fit precision (F4, F5).**~~ Done 2026-12-13: the fit demeans on the
   weighted means and keeps slopes in Q24; `tests/test_affine_fit.c` checks it against a
   double oracle on grid, clustered, sparse and banded node sets (corner error at most
   0.003 px; RESULTS.md, "Affine fit precision").
5. **Noise calibration (F3, F7, then F8).** Dark frames and flat-frame
   pairs per ISO on a Z 7II: raw alpha(ISO), beta(ISO), PRNU. Replace the
   ISO fallback table and the reference beta clamp; add an optional PRNU term
   to the veto; once the noise estimate is fixed, write a merged NoiseProfile.
6. **Conformance gates.** Keep the LibRaw cross-check in `test_nef_io` as a
   required gate with a pinned LibRaw version (no silent skip); add an
   opt-in `dng_validate -v`, `-3` and `-dng` test on x1/x2 outputs, 1- and
   3-plane warps and NoiseProfile on, and `exiftool -validate` plus
   `-DistortionInfo:all -VignetteInfo:all` checks on real Z 7II NEFs for each
   new lens or firmware.
7. ~~**Small fixes.**~~ Done 2026-12-13: DNG patent notice (F9), LensInfo 0/0 (F10),
   opcode validity and gain-shape tests (F13), DistortionCorrection Off drops the warp
   (F16), exact packed strip size and `linear_max` in `wrap.c` (F14), relative pivot in
   `lenscal.c` (F15), ICA oscillation test (F11), the desktop `reference` on the cited
   profile (F7), a series check in the desktop `merge` and a network-free noise-cap test
   (RESULTS.md, "Small fixes"). Found on the way: periodic texture over the whole frame is
   accepted at a wrong period (no check against the nominal offset), see F11.
8. **PDAF rows (F6).** Row excess measured at most 0.46 % on both CC0 NEFs (F6 status).
   Measure on backlit and high-ISO Z 7II NEFs before deciding on a row-gain correction or
   reduced weights.
9. **Documentation.** Record the RawTherapee OpcodeList3 limitation in
   `LENS_METADATA.md` (F12).
10. **Optional, low priority.** An integer RCD-style fallback for motion
    areas, evaluated with the existing motion-region metrics before any
    adoption; desktop cross-checks of `ps_align` against OpenCV ECC or a
    SIFT+RANSAC fit on the CC0 Sony and Pentax sets.
