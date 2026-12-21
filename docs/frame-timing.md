# Frame timing logger (measurement module)

A separate `Z72APP.BIN` for the Nikon Z 7II C 1.70 that measures continuous
shooting. It is not a feature and has no menu row. It records, with Nikon's
own microsecond clock, every shutter-button edge and every photo pipeline
event during a burst. Setup Menu → **Export log** writes the measurements
to the module card. Swap your normal module back afterwards.

## Why

Nikon lists C H (extended) at 10 fps with the mechanical shutter and 8 fps
with silent photography, both 12-bit. The full-resolution sensor readout is
about 66 ms (about 50 ms has been reported for 12-bit on the original Z 7),
and the same shutter unit runs at 14 fps in the Z 6II. So neither the sensor
nor the shutter obviously sets the 100 ms cycle. These measurements show which
stage does:

| If the log shows | Then the pace is set by |
| --- | --- |
| The RAW-ready interval is the same to within a few µs at 12-bit and 14-bit, JPEG and RAW | a fixed timer or table in the firmware, which may be adjustable |
| The interval tracks bit depth or file type | readout or processing |
| Image notices fall further behind RAW notices as the burst goes on, then the rate drops | the processing pipeline |
| Card writer busy time approaches the burst length before the rate drops | the card |
| The rate changes between Single-point and other AF-area modes with identical images | the AF scheduler |

Since this module was built, the firmware reading found the period the camera
requests for each setting (see [burst rate research](burst-rate-research.md),
round 2). The test is now sharper: compare each burst's `raw` interval with
the requested period in the shot list. A mean a few ms above it in every
burst means that timer is the gate; a longer interval that tracks bit depth
means readout or processing gates first.

The [burst period test](burst-period-test.md) is this module with one
experimental change (C H extended 12-bit Single-point asks for 90, 83, 76 or
71 ms instead of 100 ms), built with `--burst-period`. Run this plain logger
first.

## What it records

Six hook points, each passing the event on to Nikon's handler unchanged:

| Source | Hook | What it marks |
| --- | --- | --- |
| `shutter` | shutter input task | half-press, full press, AF-ON, and their release |
| `raw` | RAW notice from the RAW task (call site checked) | sensor data ready for each frame |
| `photo` | other photo notices | the rest of the per-photo event stream |
| `stream` | capture stream events | capture start and finish |
| `image` | image notice `041f0002` | the processed image handed on, with its DCF ID |
| `file` | file notices | file records |
| `peer` | card task events | card task requests |
| `card_in` / `card_out` | card writer dispatch | entry and exit of each card write pass |

Only shutter edges are recorded outside a burst. Everything else is recorded
from the first press until 5 s after the last release. At each burst's full
press it stores the most recent settings snapshot: release mode, continuous
mode, silent photography, self-timer, AF activation, VR mode and Nikon's
combined drive mode (`32793` = `0x8019` = C H extended). Bit depth, image
quality, AF-area mode and shutter type are not read; note them per burst.

The buffer holds 49,152 events. How many frames that covers depends on how
many events each frame produces, which is one of the things this measures;
the shot list above is well within it. When full, it stops and counts what it
dropped (`dropped=` in the log). Power off to clear it.

## Safety

- It changes no camera setting and writes to the card only when you choose
  Export log, using the existing exporter.
- It takes the same four RAM hook slots as shutter sound and pre-capture,
  after the same checks that each holds Nikon's own handler. A slot that does
  not pass is left alone and reported as `missing` in the log. That is why
  this module is built alone and never combined with the normal feature set.
- The RAW call-site guard, the photo handler prologue, the clock and the drive
  mode getter were checked against the decoded C 1.70 master
  (`478caf02…dbbe`).
- `extensions/tools/test_frame_timing.py` runs the compiled module in Unicorn:
  hook installation, pass-through to Nikon's handlers, session gating, burst
  numbering, the summary arithmetic, the widest log lines, clock wrap-around
  and a full buffer. It does not run Nikon's firmware, so it cannot show how
  the camera behaves. That is what this module is for.
- Not yet run on a camera. Use a spare card if you have one.

## Build

Needs Clang 19 or newer and `ld.lld` (the normal build already needs `#embed`).

```
python extensions/build_modules.py --frame-timing --output FT/Z72APP.BIN
```

On the fork merged with upstream v0.39.4 it builds 121,300 bytes, SHA-256
`d916c4deeb249232cd2622425701e6eacab0ea7fa60dd4ff0668e06a95f52771` (Clang 20).
The version page shows `v0.39.4-ft1`. The normal build is unchanged by the
logger (`5ba77520…78ef`). The first logger build, on v0.39.0, was 110,612 bytes
(`744ad42f…0432`).

To run the emulator checks: `pip install unicorn`, then
`python extensions/tools/test_frame_timing.py`.

## Camera procedure

1. On the card that supplies the module (SD has priority), rename your current
   `Z72APP.BIN` to `Z72APP.NORMAL` and copy the measurement module in as
   `Z72APP.BIN`. Remove `Z72SLV.BIN` for the test.
2. Power on. Setup Menu → Custom firmware version must show `v0.39.4-ft1`.
3. Common settings for every burst: photo mode M, 1/1000 s, fixed ISO, a lit
   scene, VR off, Image review off. Use a fast CFexpress card in slot 1.
4. Shoot the bursts below in order. Hold the shutter about 3 s per burst
   unless noted. Write down anything that differs.
5. Setup Menu → **Export log**. Then power off, remove the card and copy
   `EXTENSIONS\Z72DGnnn.LOG` from it.
6. Rename `Z72APP.NORMAL` back to `Z72APP.BIN` (and restore `Z72SLV.BIN`).

| Burst | Release | Silent | Image | AF | Notes | Requested period |
| --- | --- | --- | --- | --- | --- | --- |
| 1 | C H extended | off | RAW 12-bit lossless | AF-C Single-point | Nikon: 10 fps | 100 ms |
| 2 | C H extended | off | RAW 14-bit lossless | AF-C Single-point | Nikon: 9 fps | 111 ms |
| 3 | C H extended | off | RAW 12-bit lossless | AF-C Wide-area L | Nikon: about 9 fps | 111 ms |
| 4 | C H extended | off | JPEG fine L | AF-C Single-point | | 100 ms if JPEG counts as 12-bit |
| 5 | C H extended | off | RAW 12-bit lossless | MF | | 100 or 111 ms (unknown) |
| 6 | C H extended | on | RAW 12-bit lossless | AF-C Single-point | Nikon: 8 fps | 125 ms |
| 7 | C H extended | on | RAW 14-bit lossless | AF-C Single-point | Nikon: 6.5 fps | 154 ms |
| 8 | C H | off | RAW 12-bit lossless | AF-C Single-point | Nikon: 5.5 fps | 182 ms |
| 9 | C H extended | off | RAW 12-bit lossless | AF-C Single-point | Shutter type: electronic front-curtain | 100 ms |
| 10 | C H extended | off | RAW 12-bit lossless | AF-C Single-point | Hold until the rate drops (buffer full) | 100 ms |

Requested period: what the rate selector and interval function ask for,
read from the firmware, not measured. Which flag means 14-bit, silent or
Single-point AF is inferred from the fit with Nikon's rates; MF is not
decoded.

## Reading the log

The `[frame_timing]` section starts with which hooks were installed, the
record count and the burst count. Then, per burst:

```
burst1=start_us=… release_mode=… continuous_mode=… silent=… … drive_mode=32793 card_busy_us=…
k=raw:041a000f n=31 first_us=… span_us=… mean_us=… min_us=… max_us=…
```

- `burstN` is the Nth full press since power-on. `start_us` is the time of
  the press. `card_busy_us` is the total time the card writer ran.
- Each `k` line is one event type: how many, the first one after the press
  (`first_us`; for `raw` this is the release lag), and the mean, minimum
  and maximum interval between consecutive events.
- `r=` lines are every record: `time_us,source,event,argument,aux,burst`.
  For `raw` and `photo`, `aux` is the return address of the caller. For
  `image`, it is the DCF ID.

## After the test: searching the firmware

`extensions/tools/find_interval_constants.py` takes measured intervals in
microseconds and searches all five members of the original C 1.70 package
for them, in the units firmware tends to use (µs, ms, 48 MHz counter ticks,
fps × 10 and others), as data words, MOVW immediates and Thumb-2 encoded
immediates. It ranks places where several intervals appear together.

```
python extensions/tools/find_interval_constants.py Z7_2_0170.bin 100000 111111 125000
```

Checked on the C 1.70 master: its instruction decoder agrees with Capstone on
6,000 sampled instructions, and 100000/125000 µs find the shutter-speed table
at `0x119EAE08`. Hits are leads to read, not answers. Needs `numpy`.

It does not find the burst periods themselves: they are 8- and 16-bit
`movs`/`movw` immediates inside a `tbb` switch. `extensions/tools/decode_burst_periods.py`
reads those directly from either original C 1.70 package (Z 7II or Z 6II)
and prints the index → ms table and the period requested per C H extended
setting:

```
python extensions/tools/decode_burst_periods.py Z7_2_0170.bin
```
