# Top display histogram: camera test (MAIN half)

This is a separate test `Z72APP.BIN` for the Nikon Z 7II C 1.70 (host
`1.70-r5`). It has the normal v0.39.4 feature set plus the MAIN-side half of a
live histogram on the top display. The version string is `v0.39.4-tdh1`.
Design and evidence are in
[top-display-histogram-plan.md](top-display-histogram-plan.md), section 8.

**This build does not change what the top display shows.** The top-display
MCU draws the histogram, and that needs a patched MCU firmware. Flashing the
MCU is NO-GO (plan section 4), so it is not part of this test. With the stock
MCU, the extra bytes this module puts into the top-display frame are ignored.
The test shows that the module half is safe and works:

- the hook runs on Nikon's send path,
- the frame carries the bins,
- extra sends happen,
- nothing else changes.

**Experimental.** The build has run in Unicorn and in the z7ii-qemu emulator,
but **not yet on a camera**.

## Build

```
python3 extensions/build_modules.py --top-display-test --output Z72APP.BIN
```

The prepared copy is in `/home/user/top-display-test/`, with `Z72APP.BIN`
and `SHA256SUMS`. Check the hash before copying:
`sha256sum -c SHA256SUMS`.

Without `--top-display-test`, the build is the normal v0.39.4 module, byte for
byte (`5ba77520…78ef`).

## Menu

The row is in the Setup menu, below Export log: **Top display histogram (test)**.

| Value | What runs |
| --- | --- |
| OFF (default) | Nothing. No Nikon code is patched. |
| ON | Bins from the live-view histogram go into every top-display frame. While the bins change, an extra frame is requested at most twice a second. With no live source (menus, playback, standby, movie), no extra frames are sent. |
| ON - test pattern | A moving ramp replaces the live bins, so the path can be checked without live view. Extra frames are requested twice a second while the row is set to this value. |

The setting is kept in `B:\EXTENSIONS\TDHIST.CFG` on the card. Switching to
OFF puts Nikon's code back.

## Before you start

1. **Use a spare card**, or a known-good copy of your normal card. If the
   camera misbehaves, the fix is to boot without this module (see
   [Recovery](#recovery)), and a spare card makes that a card swap.
2. On the card that supplies the module (SD has priority), rename your current
   `Z72APP.BIN` to `Z72APP.NORMAL`. Copy the test module in as `Z72APP.BIN`.
3. **Move `Z72SLV.BIN` off the card** (or rename it to `Z72SLV.NORMAL`). No
   companion is built for this test. AF features that would use the second
   processor then run on the main one, as when only the main module loads.
   This matches [frame-timing.md](frame-timing.md).
4. Fully charge the battery. Have a second battery ready if you can.
5. Power on. **Setup Menu → Custom firmware version must show
   `v0.39.4-tdh1`.** If it shows anything else, the wrong file is loading.
   Stop and check the card.

## What to watch on the top display (every step)

The top display must look **exactly as on a stock camera**:

- [ ] shutter speed, aperture, ISO and exposure compensation are correct, and
      update at once when you turn a dial;
- [ ] battery level, shots remaining and the card icon are correct;
- [ ] release mode, white balance and the other indicators you normally see
      are correct;
- [ ] the panel does not flicker, blink or blank, and shows no stray pixels;
- [ ] it turns off and on with the camera, as usual;
- [ ] the backlight button works.

**Any flicker, blank panel, wrong or frozen value, or delay = STOP.** Set the
row to OFF, Export log, and write down what you saw and what you were doing.
If the menu is not reachable, use [Recovery](#recovery).

Also check, at every step, that live view, AF, shooting, menus, playback and
the rear screen and EVF behave as normal.

## Test sequence

Run Setup → **Export log** at the end of each step, before the next one. Each
export writes a new `EXTENSIONS\Z72DGnnn.LOG`. Note which `nnn` belongs to
which step.

1. **Baseline, row OFF.** Use the camera for a minute: half-press, a few shots,
   menu, playback. Export log.
2. **ON - test pattern.** Watch the top display for two minutes, using the
   checklist above. Turn every dial, and change ISO and exposure compensation.
   Export log.
3. **ON, rear LCD, live-view histogram page on** (press DISP until the
   histogram page shows). Then:
   - half-press and AF;
   - turn the dials;
   - single shots;
   - a 3-second burst in C-H and in C-H extended;
   - 10 seconds of continuous half-press.

   Export log.
4. **ON, rear histogram page off**, then **ON in the EVF**: the same actions as
   step 3. Export log after each. This exercises the independent sampler.
   Watch `independent_fail` and `independent_blocked`.
5. **ON, other states:**
   - live view on and off (the monitor mode button);
   - eye sensor EVF and LCD switching;
   - menus for a minute;
   - playback for a minute;
   - let the camera go to standby (meter off) and wake it with a half-press;
   - a **movie** clip of about 10 seconds (no histogram source in movie mode is
     expected; check that the top display stays correct);
   - **power off and on** with the row still ON. The hooks are installed again
     at boot.

   Export log.
6. **Back to OFF.** Use the camera for a minute. Export log. `state` must show
   `restored`.

## Reading the log (section `top_display_histogram`)

Send back every `Z72DGnnn.LOG`, together with your notes on what you saw.
These are the main keys:

| Key | Expected |
| --- | --- |
| `state` | `active` (hooks and forced sends), `hook only (no forced sends)`, or `restored` after OFF |
| `top_frames` | grows while ON. In test-pattern mode it is about 2 per second, plus Nikon's own sends |
| `frames_modified` | close to `top_frames` while bins are fresh |
| `skip_no_fresh_bins` | frames sent without bins (no live source) |
| `skip_spare_nonzero` | **must stay 0** (otherwise Nikon wrote a byte we thought was free) |
| `force_requested` / `force_acknowledged` / `force_marked_dirty` / `frames_after_force` | requests, requests that reached Nikon's send pass, requests that marked the model, and frames that followed |
| `force_skip_no_bins` / `force_skip_unchanged` | requests not made because there was no source, or the bins were already sent |
| `force_skip_capture` / `force_skip_late_capture` / `force_skip_queue_busy` | requests dropped for capture (before and at the batch) or because Nikon's EX queue still held a frame |
| `hh_published` | live bins from the rear histogram page |
| `independent_ok` / `_fail` / `_empty` / `_blocked` | the sampler that works without the rear page (EVF) |
| `last_channel` | expected `8` (seen in the emulator) |
| `last_bins` | the 32 bin bytes last prepared (two 4-bit bins per byte) |

If `frames_after_force` stays 0 while `force_requested` grows, the extra
sends do not happen on the camera. The bins then only ride on Nikon's own
sends (after a setting changes). If `force_skip_queue_busy` grows together
with `force_acknowledged`, Nikon's queue is usually still holding a frame at
that point. Both are results, not faults.

## Removing the test

1. Set the row to OFF (optional, because removing the file is enough).
2. Power off. Delete the test `Z72APP.BIN`, and rename `Z72APP.NORMAL` back to
   `Z72APP.BIN`.
3. Put `Z72SLV.BIN` back.
4. Delete `EXTENSIONS\TDHIST.CFG`. The normal module does not read it, but
   this keeps the card clean.
5. Power on. Custom firmware version must show `v0.39.4`.

## Recovery

The setting is saved on the card. With ON or test pattern, the hooks are
installed again at every boot. If the camera hangs, crashes, or the top
display misbehaves so that you cannot reach the menu:

1. **Pull the battery** (a hang may not respond to the power switch).
2. Remove the card that holds `Z72APP.BIN`, and insert a card with no module,
   or none at all. Power on: the camera runs stock Nikon firmware. No Nikon
   firmware was changed by this test. The module only patches RAM while it
   runs.
3. On a computer, either delete `EXTENSIONS\TDHIST.CFG` (the row then starts
   OFF), or apply the [Removing the test](#removing-the-test) steps.
4. If the camera froze, put the test card back with the row OFF (that is,
   `TDHIST.CFG` deleted) and Export log soon after the restart. The export
   also reports saved crash records.
