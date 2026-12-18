# Burst rate on the Z 7II: what limits it (research notes)

December 2026. Desk research and firmware reading only; nothing here has been
measured on a camera yet. The [frame timing logger](frame-timing.md) is the
next step.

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

## Firmware reading so far (C 1.70 master `478caf02…dbbe`)

- No table of burst periods or rates was found: not as milliseconds,
  microseconds or fps × 10, in the master, slave, EX or VR members. A table of
  periods next to 1/8000…1/3 values is the shutter-speed table.
- Nikon's drive mode is looked up from release mode and continuous mode in a
  five-entry table at `0x119EB1F4`: S `0x0001`, C L `0x8010`, C H `0x0002`,
  self-timer `0x8011`, C H extended `0x8019`. These match PTP still capture
  mode codes; the code that compares against them is menu and PTP handling.
- The native microsecond clock (`0x103A30F1`) reads the CPU's 48 MHz
  counter.

## Sources

- Nikon online manual and Technical Guide, Z7II/Z6II.
- Thom Hogan, sensor readout speeds (zsystemuser.com).
- Jim Kasson, Z 7 silent shutter and shutter transit times (blog.kasson.com).
- DPReview Z 7II and Z 7 reviews (video readout).
- Alik Griffin, Z 6II/Z 7II card write speeds (alikgriffin.com).
- Nikon Z6III, Z5II and Zf specifications (mechanical rates).
