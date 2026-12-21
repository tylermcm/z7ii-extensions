# Burst rate on the Z 7II: what limits it (research notes)

December 2026. Desk research and firmware reading only; nothing here has been
measured on a camera yet. Round 2 (below) found the code that requests the
burst period. The [frame timing logger](frame-timing.md) is the
next step; the [burst period test](burst-period-test.md) is prepared for
after it.

## Stock rates (Nikon, Z 7II)

| Release | Silent off | Silent on |
| --- | --- | --- |
| C H extended, 12-bit / JPEG | 10 fps (9 fps with AF-area modes other than Single-point) | 8 fps |
| C H extended, 14-bit | 9 fps | 6.5 fps |
| C H | 5.5 fps (5 fps 14-bit) | 4 fps (3.5 fps 14-bit) |

Nikon's guide lists AE and AF as continuous in both C H and C H extended. The
"exposure locked at the first frame" behaviour belongs to the original Z 7
before firmware 2.00. Sources: Nikon Z7II/Z6II Technical Guide (Setting)
pp. 32–34; online manual, Continuous shooting.

## Where the time could go

- **Sensor readout.** Full resolution, electronic: about 65.6 ms (Thom Hogan,
  Z 7 and Z 7II); about 50 ms has been reported for 12-bit on the original
  Z 7 (forum-level). Silent 12-bit runs at 8 fps (125 ms), well above the
  readout time, so readout alone does not set the silent rate.
- **Mechanical shutter.** Very likely the same unit as the Z 6II (identical
  specification; third-party parts listings fit Z5/Z6/Z7/Z6II/Z7II), which
  runs at 14 fps. No Nikon Z body exceeds about 14 fps mechanical, including
  the Z6III, whose readout is about 14 ms. So about 14 fps looks like the
  mechanism's ceiling as Nikon drives it, and the Z 7II at 10 fps is not
  shutter-bound.
- **Processing.** 45.7 MP × 10 fps ≈ 457 MP/s, more than the Z 6II's
  24.5 MP × 14 fps ≈ 343 MP/s on the same dual EXPEED 6. A shared processing
  ceiling is plausible.
- **Card.** One tester measured about 285–341 MB/s writing CFexpress in the
  camera, with many cards at the same rate (camera-bound). 12-bit lossless RAW
  at 10 fps is about 370 MB/s, so long bursts already lean on the 77-frame
  buffer.

Estimate for full resolution, mechanical: readout (about 50–66 ms) plus the
non-readout part of the Z 6II's cycle (about 21 ms) gives a floor of about
71–87 ms, or 11.5–14 fps, if processing and the card kept up. They probably
don't, which the logger should show.

## Reduced resolution

- The video readout already gives low-resolution frames fast: RAW video in
  this repository records FX 4K as 3826 × 2158 RAW12 at up to 30 fps and
  FX 1080p as 2070 × 1166 at up to 60 fps. Open Gate records the 3:2 frame
  at 2058 × 1372, 25p. Nikon's own Split-Second Shots save about 2 MP JPEGs
  at 120 fps for up to 3 s.
- Frame sizes suggest 1080p is a 4× reduction of the whole sensor on both
  axes, and 4K a 2× reduction of about 93% of its width. Reviews describe FX 4K
  as line skipping. Whether any pixels are added (binned) is not public; an
  aliasing and noise test on RAW video frames would settle it.
- A low-resolution burst with the mechanical shutter would need the stills
  path to read the sensor in a video-style mode, which means undocumented
  sensor programming, for at most about 14 fps. Its one advantage over the
  silent video path would be the mechanical shutter's fast travel (about 4 ms
  on the Z 7, Kasson): no rolling-shutter skew, and flash still works.

## Firmware reading, round 1 (C 1.70 master `478caf02…dbbe`)

- No table of burst periods or rates was found: not as milliseconds,
  microseconds or fps × 10, in the master, slave, EX or VR members. A table of
  periods next to 1/8000…1/3 values is the shutter-speed table. (Round 2:
  the periods are instruction immediates, which this search could not see.)
- Nikon's drive mode is looked up from release mode and continuous mode in a
  five-entry table at `0x119EB1F4`: S `0x0001`, C L `0x8010`, C H `0x0002`,
  self-timer `0x8011`, C H extended `0x8019`. These match PTP still capture
  mode codes; the code that compares against them is menu and PTP handling.
- The native microsecond clock (`0x103A30F1`) reads the CPU's 48 MHz
  counter.

## Round 2, 2026-12-20: the period request

Firmware reading only (C 1.70 masters, Z 7II `478caf02…dbbe` and Z 6II
`bb836131…f5d4`, both based at `0x10020000`). Every address below was
disassembled and checked a second time. Nothing has run on a camera.
"Observed" means read in the code; "inference" means interpreted.

### What paces C H extended

Earlier rounds found no burst table because the periods are instruction
immediates, not data. Three functions are involved.

1. **Rate selector** `0x1035A712`. Observed: it returns a rate index from
   release mode (state `+0x22`), continuous mode (`+0x25`), a flag at
   `+0x2f`, a flag at `+0x64` and two properties (`0x1625`, `0x1669`) that
   set an extra condition. In the C H extended branch it ends in one of four
   `movs r4,#index` instructions. A property `0x200` overrides the result
   with index 2. Inference, from the exact fit with Nikon's rates: `+0x2f`
   is 14-bit, `+0x64` is silent photography, the property condition is the
   Single-point AF case.
2. **Interval function** `0x1035A7D2`. Observed: a `tbb` switch over index
   0–13; each case loads `r4` with `movs`/`movw`. Property `0x494` == 1
   returns 0. Inference: the values are milliseconds.
3. **Wait** `0x103ECCAC`. Observed: it reads the microsecond clock, takes
   the time since a stored frame timestamp, divides by 1000, adds a field
   (`[r4+0x18]`) and a fixed 2 (`adds r1,r1,#2` at `0x103ECCFE`), and, if
   two stored periods are longer, arms one-shot timers (events `0x3C` and
   `0x3D`) for the rest. Inference: those two stored periods are the ones
   from step 2.

The caller `0x1022B520` stores the results in the release state at
`0xB23F7E64`: period at `+0x48`, clamped index at `+0x4c`, period of the
clamped index at `+0x50`. The clamp (`0x1035A7AE`) limits C L to the user's
C L speed.

Interval function, Z 7II (index → ms):

| Index | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9 | 10 | 11 | 12 | 13 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| ms | 1000 | 500 | 333 | 250 (286 silent 14-bit) | 200 | 182 | 154 | 125 | 111 | 100 | 90 | 83 | 76 | 71 |

C H extended, index chosen by the selector:

| Setting | Z 7II site | Z 7II | Z 6II site | Z 6II |
| --- | --- | --- | --- | --- |
| 12-bit, Single-point | `0x1035A78A` `09 24` | 9 → 100 ms (10 fps) | `0x10356A50` `0d 24` | 13 → 71 ms (14 fps) |
| 12-bit, other AF areas | `0x1035A798` `08 24` | 8 → 111 ms (9 fps) | `0x10356A58` `0b 24` | 11 → 83 ms (12 fps) |
| 14-bit, Single-point | `0x1035A798` `08 24` | 8 → 111 ms (9 fps) | `0x10356A70` `09 24` | 9 → 100 ms (10 fps) |
| 14-bit, other AF areas | `0x1035A7AA` `07 24` | 7 → 125 ms (8 fps) | `0x10356A74` `08 24` | 8 → 111 ms (9 fps) |
| Silent, 12-bit | `0x1035A7AA` `07 24` | 7 → 125 ms (8 fps) | `0x10356A58` `0b 24` | 11 → 83 ms (12 fps) |
| Silent, 14-bit | `0x1035A792` `06 24` | 6 → 154 ms (6.5 fps) | `0x10356A6A` `07 24` | 7 → 125 ms (8 fps) |

Every value matches Nikon's published rates for both bodies, and C H
(indices 3–5) gives 5.5 / 5 / 4 / 3.5 fps on the Z 7II, also as published.

The two bodies run the same pacing code. Their interval functions differ
only in index 3, 4 and 6 (Z 6II: no 286 case and no 14-bit argument, 222 or 200 for index 4, 142
for index 6); indices 7–13 are identical. The wait function is the same in
both (the bytes `89 1c 57 18 b8 42` occur once in each, `0x103ECCFE` and
`0x103EDE5A`). **The 10 against 14 fps difference is the selector constant**,
not readout or shutter code: the Z 7II's own interval function already maps
index 13 to 71 ms.

Best current explanation: C H extended asks for a fixed period per setting,
and the camera waits out what is left of it after each frame. Open question:
whether this is the only gate. Readout (about 50–66 ms), the image pipeline,
the buffer or AF may also hold the next release; then a shorter period helps
only until one of them becomes the limit. The firmware reading cannot show
which; the frame timing logger can.

`extensions/tools/decode_burst_periods.py` re-derives both tables above from
the original update package (either body), checking every instruction.

### Ruled out

- The combined drive-mode code (`0x104D1E8B`, table `0x119EB1F4`) does not
  pace anything. Its only four callers (`0x104D1EF0`, `0x104D1F40`,
  `0x104D1F7C`, `0x104D1FE6`) are PTP property handlers
  (`movw r0,#0x5013`). The record order is `0001`, `0002`, `8010`, `8011`,
  `8019`; with property `0x20A` = 0 C L, 1 C H, 2 C H extended
  (`release_mode/settings.c`), that is S, C H, C L, self-timer,
  C H extended.
- "No stored period, so the pace is event-driven": wrong, the periods are
  immediates. (No float32 or float64 rates or periods exist in the master or
  slave; that search was correct but looked in the wrong place.)
- "The silent rate is the sensor frame length alone": the selector requests
  125 and 154 ms for silent explicitly. The sensor may still need about that
  long; see the leads below.
- The `FastContStillInterval` request (bit `0x10`, name decoder
  `0x1034C95C`, dispatcher `0x1034CA9E`) and its per-mode flag tables
  (`0x119CEBCC` "Still", `0x119CF04C` "StillSilent") hold flags only. The
  whole 6,912-byte block is byte-identical in the Z 6II master, so it cannot
  cause the rate difference. Its neighbours are live-view/still transitions.
- A 55 ms timer in the capture sequence task (`0x10397C8C`, `movs r0,#0x37`
  × 1000) is not a burst rate.

### Leads (observed code, role not established)

- Capture sequence task `capseq`, initialised at `0x10397B5C` (alarms
  CSEQAL01–03, callbacks `0x10397AF7` / `0x10397AE5` / `0x10397ADB`). About
  90 of 154 calls to the microsecond clock sit in `0x10393B76–0x1039A39C`.
- Sensor timing (observed arithmetic, inferred meaning): `0x10304A5E`
  stores HMAX × VMAX / 72 at `0xB2B36684` (the frame period in µs Open Gate
  already reads); `0x10304A70` stores (VMAX − c6) × HMAX / 72 at
  `0xB2B36688`, so the difference may be the readout time. For still rows,
  `0x10304D22` has a branch (flag ctx `+0x6c`) giving
  VMAX = 2 × c6 + 2 ms of lines. Whether silent stills take it is unknown.
- The per-mode sensor timing records live in resource 80, which is not in the
  update package; they can only be read from a running camera.
- Not re-checked: the lens-class timing sub-index (`0x10305DD8`), the NEF
  encoder queue post (`0x103B57BC`), published readout figures (Horshack's
  database: Z 7II stills 65.58 ms, 4K60 14.95 ms, 1080p120 7.01 ms) and the
  claim that FX 1080p is a 3× sensor reduction plus a 0.75× scale rather than
  4×.

### Candidate parameters

Z 7II C 1.70, file offset = address − `0x10020000`. The master is read-only;
a module would hook, not patch.

| Lever | Where | Stock | Effect if it is the only gate |
| --- | --- | --- | --- |
| Interval function | hook `0x1035A7D3` | index → ms as above | any period, also below 71 ms |
| Selector result | `0x1035A78A` (and `0x1035A798`, `0x1035A7AA`, `0x1035A792`) | 9 / 8 / 7 / 6 | index 11 → 12 fps, 13 → 14 fps |
| Wait margin | `0x103ECCFE` `adds r1,r1,#2` | 2 ms | up to 2 ms per frame |
| Overrides | property `0x200` (forces index 2), `0x494` (period 0) | — | not decoded |

Callers to keep consistent: `0x1022B572`, `0x1022B58A`, `0x1022B598` and
`0x1022CD54` / `0x1022CD84` (a release record that is then timestamped).

How to test, in order:

1. **Measure.** Run the frame timing logger unchanged (bursts 1–10). If the
   RAW interval sits a few ms above the requested period in every burst, the
   period is the gate. If it is longer and tracks bit depth, something else is.
2. **Log the request.** A measurement build that also records state `+0x4c`
   and `+0x50` at `0xB23F7E64` at each RAW notice, so measured and requested
   periods sit side by side.
3. **Guarded experiment.** A separate test build that hooks only `0x1035A7D3`
   and, in C H extended 12-bit Single-point only, returns 90 ms (index 10)
   instead of 100 ms. Install only after the same checks as the other hooks
   (`tools/inline_hooks.py`: the stock prologue `2de9f041` must be present),
   pass every other case to Nikon's function unchanged, and change one step at
   a time. Mechanical shutter first, short bursts, logger on. Stop at the
   first sign of a missed frame, a stalled burst or a shutter error.
   Prepared: [burst period test](burst-period-test.md)
   (`build_modules.py --frame-timing --burst-period 90`, then 83, 76, 71),
   which partly does step 2: state `+0x48`, `+0x4c`, `+0x50` sampled at the
   full press and at its release (not at each RAW notice), and one `period`
   record per call; no sensor period words. Reading for it (2026-12-21): index 9 has
   no source but the C H extended 12-bit Single-point branch; the interval
   function has two more callers through the clamp wrapper `0x1035A87C`
   (`0x1031F0BA`, which divides 1,000,000 by the period, and the capture
   sequence at `0x10398E5C`) and two through the selector wrapper
   (`0x1032A106`, `0x103F5820`).

Risk, inference: the Z 6II drives what is very likely the same shutter at
71 ms, but the Z 7II reads out more lines; asking for a period shorter than
readout plus shutter cycle could make frames overlap. The logger must show
the margin before any period below about 90 ms is tried.

### Reduced resolution

Nothing in the period path depends on resolution: the selector uses only
drive mode, bit depth, silent and AF area. A faster low-resolution stills
burst therefore needs a different sensor readout, not a different period.
The practical route is the movie path this repository already drives: Open
Gate's custom sensor window (selector-2 window packets through the native
transport), the RAW video frame ring and the card writer, with a stills
trigger and DNG output. That is electronic shutter only (rolling skew of a
video readout, no flash). FX 1080p RAW already records at up to 59.94p and
FX 4K at up to 29.97p. Open Gate's 1840-row window has only been tried at
25p; whether it fits a 50/59.94p frame is a lead to check (sensor mode 9,
`0xB2B36684` and `0xB2B36688` give the period and, if the reading above is
right, the readout).

### Next steps

1. Run the frame timing logger on a camera (docs/frame-timing.md) and
   compare each burst's RAW interval with the requested period.
2. Add the requested index and period (state `+0x4c`, `+0x50`) and the
   sensor period words (`0xB2B36684`, `0xB2B36688`) to the logger.
3. Trace the consumers of timer events `0x3C` / `0x3D` and decode
   `[r4+0x18]` in the wait function, to see which other events gate the next
   release.
4. Decode properties `0x1625`, `0x1669`, `0x200` and `0x494`.
5. Only then: the guarded 90 ms experiment above, as a separate build
   ([burst period test](burst-period-test.md), built and emulator-checked,
   not yet run on a camera).
6. For reduced resolution: Open Gate's window at 50/59.94p as a movie-path
   test, then a stills trigger.

## Sources

- Nikon online manual and Technical Guide, Z7II/Z6II.
- Thom Hogan, sensor readout speeds (zsystemuser.com).
- Jim Kasson, Z 7 silent shutter and shutter transit times (blog.kasson.com).
- DPReview Z 7II and Z 7 reviews (video readout).
- Alik Griffin, Z 6II/Z 7II card write speeds (alikgriffin.com).
- Nikon Z6III, Z5II and Zf specifications (mechanical rates).
- Horshack, rolling shutter database (horshack-dpreview.github.io), not re-checked.
