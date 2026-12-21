# Burst period test (experimental)

A separate test `Z72APP.BIN` for the Nikon Z 7II C 1.70. It is the
[frame timing logger](frame-timing.md) plus one change: in C H extended with
12-bit RAW and Single-point AF, the camera asks for a shorter burst period
than Nikon's 100 ms. Every burst is measured by the logger in the same module.
It is a test build for one owner's camera, not a feature, and has no menu row.

**Experimental. Nothing in this build has run on a camera yet.** Read the
risks below before you use it.

## What it changes

The [firmware reading](burst-rate-research.md) (round 2) found that C H
extended asks for a fixed period per setting and waits out the rest of it
after each frame. A rate selector (`0x1035A712`) picks an index; an interval
function (`0x1035A7D2`) maps the index to milliseconds. For 12-bit,
Single-point AF, silent photography off, the selector picks index 9, which is
100 ms (10 fps). The Z 6II runs the same code and picks index 13 (71 ms,
14 fps) for the same setting. The Z 7II's own interval function already maps
index 13 to 71 ms.

This build hooks the entry of the interval function. It calls Nikon's own
function first. Only if the index is 9, Nikon's result is exactly 100 ms,
and the 14-bit and silent flags passed to the function are clear does it
return the test period instead. Every other call returns Nikon's value
unchanged.

| Build | C H extended, 12-bit, Single-point | Rate |
| --- | --- | --- |
| stock | 100 ms | 10 fps |
| `--burst-period 90` | 90 ms (Nikon's index 10) | about 11 fps |
| `--burst-period 83` | 83 ms (index 11) | about 12 fps |
| `--burst-period 76` | 76 ms (index 12) | about 13 fps |
| `--burst-period 71` | 71 ms (index 13, the Z 6II's value) | about 14 fps |

All four values are periods Nikon's own interval function already contains.

What stays as Nikon made it: 14-bit, other AF-area modes, silent
photography, C H, C L, single frame, self-timer and movie. Index 9 has no
other source (checked in the code): the selector returns it only in its
C H extended branch (release mode 1, continuous mode 2) with 14-bit and
silent off and the Single-point condition set; the C L clamp
(`0x1035A7AE`) only lowers C L results, to index 4 at most; property `0x200`
forces index 2. Every caller of the interval function (`0x1022B598`,
`0x1022CD84` and the tail branches at `0x1035A866` and `0x1035A894`) passes
the selector's or the clamp's result. So no extra drive-mode check is
needed, and none is read on the release path; the 14-bit and silent flags
are checked again anyway.

Not established: whether JPEG and MF use index 9 (the shot list notes them as
unknown), and whether electronic front-curtain shutter uses it (the selector
does not read the shutter type, so it probably does). The `period` records in
the log show it for each burst.

Two other callers use the same period: `0x1031F0BA` divides 1,000,000 by it,
and the capture sequence (`0x10398E5C`) stores it. They see the test period
too. What they do with it is not decoded (see Risks).

## Why 90 ms first

Whether the period is the only gate is the open question. Readout (about
50–66 ms), the image pipeline, the card, the buffer or AF may hold the next
release first. 90 ms is the smallest step Nikon's own table offers, still
well above the estimated readout, and a step at which a problem shows as a
slightly late frame rather than a stalled burst. The logger shows whether the
measured RAW interval follows the request. Only then the next step.

## Step ladder

90 → 83 → 76 → 71. Go one step at a time, each with a fresh log. Stop at the
first problem and go back to the last good step or to the normal module.

Before going to the next step, check in the log and the pictures from the
current one, in this order:

- **The hook is on and the request changed.** Check this first; without it
  nothing else in the log means anything. The header must say
  `hook_period=on`. For the 12-bit Single-point burst (log `burst1`, see
  the numbering note in the procedure), `release_index=9` and
  `release_period_ms` = `release_clamped_ms` = the test period. `release_…`
  is sampled after the burst and is the value to trust; `press_…` is
  sampled at the full press and may still hold the previous setting's value
  (or 0 on the first burst), because when Nikon recomputes these words
  relative to the full press is not established. The `period` lines, where
  present, show `argument` 9 and aux `0064` then the test period in hex
  (90 = `005a`, 83 = `0053`, 76 = `004c`, 71 = `0047`). With
  `hook_period=missing` or `mismatch`, or a release period that is still
  100, the run is invalid: the camera ran stock. Go back to the normal
  module and report it; conclude nothing about what gates the rate.
- **Interval tracks the request.** Only after the check above:
  `k=raw:041a000f` `mean_us` in that burst. Three outcomes:
  - *Success:* the mean is a few ms above the test period, and `min_us` is
    not below it. The next step may follow.
  - *Period is not the gate:* the request shows the test period but the
    mean stays near 100 ms (as in the baseline). Something else gates the
    rate. Stop: the test has answered the question.
  - *Partial:* the mean falls between the test period and 100 ms. Another
    stage gates at about that value. Stop; do not step down further.
- **No errors.** No error message, no blinking card light that does not
  stop, no frame missing from the DCF numbering, `max_us` without
  outliers of several hundred ms in the middle of a burst.
- **Buffer.** Burst 10 (hold until the rate drops): the rate falls when the
  buffer fills, then recovers to the card's pace. Card writes finish and
  every file opens.
- **AF.** AF-C Single-point still tracks a moving subject; a burst that
  starts sharp stays sharp.
- **Images.** Look at full size for banding, dark or bright bands across
  the frame, a partial frame or a frame with the shutter in it (shadow at
  an edge), and exposure jumps between frames.
- **Shutter sound.** An even rhythm. A frame that sounds different, a
  double click or a stutter means stop.

## Build

Needs Clang 19 or newer and `ld.lld`, as the normal build.

```
python extensions/build_modules.py --frame-timing --burst-period 90 --output BP90/Z72APP.BIN
```

`--burst-period` takes 90, 83, 76 or 71 and needs `--frame-timing`. Without
it, `--frame-timing` builds the plain logger, unchanged. The version page
shows `v0.39.4-ft1-bp90` (or `-bp83`, `-bp76`, `-bp71`).

Fork merged with upstream v0.39.4, Clang 20:

| Build | Bytes | SHA-256 |
| --- | --- | --- |
| `--frame-timing --burst-period 90` | 122,344 | `2a709ea6020954ab98bcee8e0a78f961e42e8fefc8ee022db8a6a9024c5e0c8e` |
| `--frame-timing --burst-period 83` | 122,344 | `280b469019e82971c6ea7366f49ab3e1968b19b832775f372aba882677951636` |
| `--frame-timing --burst-period 76` | 122,344 | `0c66c4f0849737d5729f4092c1c39f8d58a8f56c441d6d4cc984540eaaaf9765` |
| `--frame-timing --burst-period 71` | 122,344 | `1df95130bb8196aa6f65f48c7c7bd2a0d2d78d66c7336009a7a7e768a808c85d` |
| `--frame-timing` (plain logger) | 121,300 | `d916c4de…2771`, unchanged |
| normal build | | `5ba77520…78ef`, unchanged |

## Safety checks in the build

- The hook goes through the SDK's inline hook installer, as the other entry
  hooks do (`z72_inline_entry_install`): both cores parked, the entry word
  `2de9f041` (`push.w {r4-r8,lr}`) and the next word (`movs r4,#0;
  mov r6,r2`) checked, an eight-byte branch island at `0x100FFF30` that must
  be zero. The island is zero in the stock master and used by no other hook
  in the repository, so this hook could later sit beside the normal feature
  set; the emulator test runs the build-time overlap check against it.
- Before installing, the module hashes Nikon's selector, C L clamp,
  interval function and both tail wrappers (`0x1035A712`–`0x1035A895`) and
  the shared epilogue (`0x1035A14A`) and compares them with the stock
  C 1.70 master. Any difference: no hook, and `hook_period=mismatch` in the
  log. Nothing else is written.
- It installs once, at startup with the logger's other hooks. If the
  installer is busy then, it tries again outside a burst, at most 40 times.
- Nikon's original runs on every call, through a trampoline that replays the
  overwritten `push.w` and jumps back into Nikon's code.
- `extensions/tools/test_frame_timing.py` runs the compiled module in
  Unicorn. Without firmware: the callback against a stub of Nikon's
  function (every index, 14-bit and silent combination; index 9 with values
  other than 100), the refused install, the log lines and the widest burst
  line. With the stock master (`--firmware eg1840_mas_01700` or
  `Z72_FIRMWARE`): Nikon's real interval function for indices 0–13 against
  the callback, property `0x494` both ways, the hash guard (and that one
  changed byte fails it), and the hook placed as the installer places it,
  driven through Nikon's real selector and clamp for 32 drive, bit-depth,
  silent and AF-area settings. Only C H extended 12-bit Single-point
  changes. The emulator does not run the camera, so none of this shows how
  the camera behaves at the shorter period.

## Camera procedure

0. **Baseline first.** Run the plain logger (`v0.39.4-ft1`) with the
   procedure in [frame-timing.md](frame-timing.md) and keep that log. Go on
   to bp90 only if its 12-bit Single-point burst shows a RAW mean a few ms
   above 100 ms, and 12-bit and 14-bit are clearly different (about 100 vs
   111 ms). Without that baseline, "the interval stayed near 100 ms" cannot
   be compared with stock.
1. Use a spare card if you have one. On the card that supplies the module
   (SD has priority), rename your current `Z72APP.BIN` to `Z72APP.NORMAL`
   and copy the test module in as `Z72APP.BIN`. Move `Z72SLV.BIN` to your
   computer for the test (keep the copy; it goes back in step 6).
2. Power on. Setup Menu → Custom firmware version must show
   `v0.39.4-ft1-bp90` (or the step you are on). If it shows anything else,
   stop.
3. Settings as in [frame-timing.md](frame-timing.md): photo mode M,
   1/1000 s, fixed ISO, a lit scene, VR off, Image review off, a fast
   CFexpress card in slot 1, mechanical shutter.
4. Shoot this subset of the logger's shot list, about 3 s per burst unless
   noted. Write down anything that differs.

   | Burst | Release | Image | AF | Expected request |
   | --- | --- | --- | --- | --- |
   | 1 | C H extended | RAW 12-bit lossless | AF-C Single-point | test period |
   | 2 | C H extended | RAW 14-bit lossless | AF-C Single-point | 111 ms, unchanged |
   | 3 | C H extended | RAW 12-bit lossless | AF-C Wide-area L | 111 ms, unchanged |
   | 4 | C H extended | JPEG fine L | AF-C Single-point | test period if JPEG counts as 12-bit |
   | 10 | C H extended | RAW 12-bit lossless | AF-C Single-point | test period; hold until the rate drops |

   Burst 9 (electronic front-curtain) only after burst 1 and 10 look right.
   Silent photography is not changed by this build.

   **Numbering in the log.** The logger numbers bursts by full press:
   `burstN` is the Nth full press since power-on, not the row number above.
   Shot in the order 1, 2, 3, 4, 10 (then 9), they appear as `burst1` to
   `burst5` (then `burst6`). Write down the order you shot, and make no
   other full presses (a test press shifts every number after it). Records
   made during a half-press or AF-ON before a full press carry the previous
   burst's number (0 before the first full press, which is never
   summarized), so a `period` call made at half-press may be missing from
   that burst's `k=period` line. If a burst has no `period` lines, rely on
   `release_period_ms` / `release_clamped_ms`.
5. Setup Menu → **Export log**. Power off, remove the card and copy
   `EXTENSIONS\Z72DGnnn.LOG` (`Z72EXT\Z72DGnnn.LOG` on a FAT32 card, see the
   [quick start](quick-start.md)).
6. Rename `Z72APP.NORMAL` back to `Z72APP.BIN` (and restore `Z72SLV.BIN`).

## Reading the log

The logger's lines are described in [frame-timing.md](frame-timing.md).
This build adds:

```
hook_period=on
burst_period_target_ms=90
burst_period_case=index 9 (C H extended, 12-bit, Single-point, not silent): Nikon 100 ms
burst1=… drive_mode=32793 press_period_ms=… press_index=… press_clamped_ms=… release_period_ms=… release_index=… release_clamped_ms=… card_busy_us=…
k=period:1022b59d n=… 
r=…,period,1022b59d,00000009,0064005a,1
```

- `hook_period`: `on` (installed), `missing` (not installed, the installer
  stayed busy) or `mismatch` (the firmware is not the stock C 1.70 master;
  no change was made). With anything but `on` the camera behaves as stock.
- `period` records: one per call of the interval function during a burst
  session. `event` is the caller's return address, `argument` the index,
  `aux` Nikon's period in the upper half and the returned period in the
  lower half, both in ms, hex.
- `press_…` / `release_…`: Nikon's release state at `0xB23F7E64`, read at
  the full press and at its release: period of the selected index (`+0x48`),
  clamped index (`+0x4c`), its period (`+0x50`). Read only.

## Risks

- **Experimental.** The change is one returned value, but the firmware was
  designed and tested by Nikon with 100 ms in this case. It may misbehave:
  dropped or corrupt frames, a stalled burst, AF or exposure errors, a
  freeze. If the camera stops responding, remove the battery, wait a few
  seconds, put it back, and restore the normal module.
- **The shutter.** Nikon rates the Z 7II's mechanical shutter for 10 fps.
  The Z 6II drives what is very likely the same-specification unit at
  14 fps, but that is Nikon's choice for that body, not a rating for this
  one. Faster bursts add wear and stress and may shorten the shutter's life.
  This is at the owner's risk.
- **Readout.** The Z 7II reads out more lines than the Z 6II. A period
  shorter than readout plus shutter cycle could make exposures overlap. That
  is why the ladder starts at 90 ms and every step is measured.
- **Undecoded consumers of the period.** `0x1031F0BA` (1,000,000 / period)
  and the capture sequence (`0x10398E5C`) also receive the test period.
  What they derive from it, for example a capture-sequence timer, is not
  decoded and may behave differently at the shorter period.
- **Stack.** Every call of the interval function now runs the hook first,
  which uses roughly 70–100 bytes more stack on the calling task than stock
  (callback, logger record, clock read). The stack margins of those tasks
  are not known.
- **Hang at power-on.** If the camera does not start with the test module,
  remove the battery and the module card. Then either start without the
  card, or on a computer rename `Z72APP.NORMAL` back to `Z72APP.BIN` (see
  How to remove).
- **Warranty and support.** Running unofficial code on the camera is outside
  anything Nikon supports.
- The module writes nothing to the camera's settings or firmware. The hook
  exists only in memory while the module runs.

## How to remove

Power off. On the module card, delete the test `Z72APP.BIN` and rename
`Z72APP.NORMAL` back to `Z72APP.BIN` (restore `Z72SLV.BIN`). Power on:
the version page shows your normal version. The hook lives only in memory,
so nothing of the test remains after power-off. As with any module, removing
`Z72APP.BIN` altogether gives the camera's original behaviour
([quick start](quick-start.md)).
