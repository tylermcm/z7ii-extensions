# Live histogram on the Z 7II top display

Research and prep only. Nothing in this document is flashed. No update container is written for use. The only thing meant to run on a camera is the MAIN card-module test build of section 8, with the stock top-display MCU. Every address was checked by survey work in disassembly or emulation of the owner's own firmware; claims are marked [C] confirmed or [I] inferred. Firmware byte values and rendered panel images are kept in private scratch and are never committed (section 7).

Firmware under study: MAIN `eg1840_mas_01700` (Z 7II C 1.70), companion top-display MCU `ex1840` version string 01.30.00. The top (shoulder) LCD is driven only by the MCU.

## 0. Summary

The Z 7II top LCD is the same panel as the original Z7's: 128x96 pixels, 1 bit per pixel, row-major, MSB first, 16 bytes per row, 1536 bytes [C]. It is driven only by the MCU `ex1840`. MAIN never sends pixels; it sends a 112-byte status snapshot in a tag-4 SPI frame [C].

`ex1840` is nearly identical to the Z7's `ex1610` (same renderer architecture at new addresses), so the Z7 splash technique ports over. A proof-of-concept patch, built in memory only, renders a full-screen splash and a 32-bar histogram page through the real `ex1840` renderer in Unicorn, with 16/16 lab checks passing [C].

A *live* histogram needs two things the Z7 splash work never had to solve:

1. a data path that puts histogram bins into the frame MAIN sends, and
2. a forced redraw, because `ex1840` recomposes only when one of its 65 validated fields changes.

**State of proof (corrected).** Only the MCU side is proven in emulation. The MCU renderer and the change-driven redraw run in Unicorn [C]. The MAIN-to-MCU data path and the send cadence are **not proven at all**: no module hook has run in QEMU, and the only MAIN-generated frame captured so far is a single boot frame that renders blank, produced with a frame-faking test peer [C]. Do not read this plan as "both problems solved in emulation" (an earlier draft said so; it was wrong).

The remaining blocker before any flash is the sector-0 brick question the Z7 assessment left open: which flash block indices MAIN's EX updater sends. Flashing is **NO-GO** until that is resolved. See section 4.

## 1. Emulation first (repo: `z7ii-qemu`)

Goal: see the top panel in the emulator with stock content, then with patched content, without touching a camera. Two independent surfaces are used:

- **Unicorn `ex1840` replay** (primary, for renderer work). The real `ex1840` image is loaded, its own startup table is run, then receive -> publish -> compositor -> framebuffer. Pixel-exact for the renderer and the validator. Caveat: peripherals are mapped as RAM, so this proves pixel output and redraw logic only, not panel transfer time, RTOS stack use, or task reentrancy.
- **`z7ii-qemu` passive observer** (for MAIN-side frames). A ~20-line C observer (ported from the WonderLantern PR #5 observer) watches SPI0 and prints the tag-4 frame MAIN emits; the frame is piped into the Unicorn replay.

### Milestones (dependency order)

Repo column: EX = Unicorn `ex1840` lab; QEMU = `z7ii-qemu`.

| # | Milestone | Repo | Proves | State |
|---|---|---|---|---|
| M1 | Build `z7ii-qemu`; confirm MAIN emits a tag-4 snapshot | QEMU | With the EX test peer enabled, MAIN emits one tag-4 SPI0 frame (channel 8, length 112, tag 4) early in boot; without the peer, no SPI0 traffic | [C] scratch |
| M2 | Port the passive shoulder observer | QEMU | The observer runs on the `nikon-z7ii-boot` profile and prints one shoulder-frame line; this is the owner-pushable upstream contribution | [C] scratch |
| M3 | Run the real `ex1840` renderer on a snapshot (handler mode) | EX | A valid synthetic snapshot renders a correct 128x96 status screen through the full display task with the 65-field validator and the change-driven redraw | [C] scratch |
| M4 | Run the patched image in replay; prove trigger-off equivalence | EX | With the trigger absent, the patched image's output equals stock over the random valid state set; splash/histogram pages match references; only sectors 5-6 change; the resealed CRC gate passes; the boot marker is unchanged | [C] scratch, but see M4a |
| M4a | Re-run trigger-off equivalence with a corrected test matrix | EX | Equivalence holds over states with snapshot byte 4 = 0..255, random non-zero values in every spare byte, and the magic signature absent (the old M4 built every state with all spare bytes = 0, so it never exercised the fallback against real noise) | [I] not done |
| M5 | Synthetic-frame injector + patched-image mode in the QEMU harness | QEMU | The harness writes a shoulder PNG beside the GPU PNGs and accepts an injected 112-byte payload, so renderer work proceeds without the MAIN data path | [I] ~1 day |
| M5a | Module hook fires in QEMU and the frame carries the bins | QEMU | The hook at the send BL actually runs in the emulator and the outgoing tag-4 frame carries the histogram bins in the spare bytes. This is the first proof of the MAIN data path. | [C] emulator: done with `v0.39.4-tdh1` (section 8, z7ii-qemu `.local/tdh/on02`, `live02`); the EX manager wake is a stand-in (HLE call) |
| M6 | Drive real MAIN-generated frames | QEMU+EX | Capture MAIN's tag-4 frames at the SPI0 FIFO-writer loop (a data watchpoint on the FIFO register is unusable: it retriggers on the same instruction with unchanged registers) and replay them through the `ex1840` lab. Today the assisted boot sends one blank frame and the countdown setters caused no resend, so a live stream needs the shooting application running or forced sends | [I] blocked on M5a + data path |
| M7 | Z 7II interactive browser panel | QEMU | A Z 7II top-panel view in the interactive server (today Z7-only). Not required for histogram development | [I] several days |

## 2. Data path (MAIN card module -> snapshot frame)

### What stays stock

The frame framing: channel 8, 256-byte SPI0 frame, u16le length 112, tag 4 at payload byte 0, the checksum, the trailer [C]. No frame-length, tag, or checksum change is proposed. MAIN's packer at `0x1043028E` builds the tag-4 snapshot from a model record into buffer `0xB25DB134`, with a record-to-snapshot map byte-identical to the Z7's [C]. The model record is at `0xB18A890C` [C code match; I that this is the record reaching the packer as msg+4]. The MCU receiver accepts only tag 1 (20 bytes) and tag 4 (112 bytes) [C], so a new tag is a non-starter without an MCU change.

### Spare bytes (the only safe payload area)

MAIN's packer clears the snapshot with a memset and then writes only the mapped fields. 44 snapshot bytes are therefore always left zero, and `ex1840` neither validates nor draws them [C, read hook over 300 composes — but see the open read-set item below]. The always-zero bytes are:

```
0x01-0x03, 0x07, 0x09, 0x0B, 0x15-0x17, 0x23,
0x26-0x2B, 0x33-0x37, 0x3B-0x3F, 0x42-0x47, 0x53-0x57, 0x5F-0x63, 0x6E-0x6F
```

Histogram bins go in these bytes. 64 bins x 4 bits = 32 bytes fits exactly in `0x26-0x2B + 0x33-0x37 + 0x3B-0x3F + 0x42-0x47 + 0x53-0x57 + 0x5F-0x63` [I, arithmetic on the confirmed spare list]. The PoC uses 16 of these for 32 bins at 4 bits.

**Forbidden bytes (do not use as spare).**

| Byte | Why |
|---|---|
| 0x04 | MAIN copies record byte 0 into it (map row 00->04). Not spare. Was the old trigger byte; see below. |
| 0x08 | Live, computed panel setting. MAIN interpolates it from property 0xD0 via a 14-entry piecewise-linear lookup and writes it to the record (field updater `0x1077E4A0`); the display task passes its nibbles to `0x0802DEB8` on every change [C]. The old Z7 inventory wrongly listed record 0x03 -> snapshot 0x08 as a spare byte. It is not spare on the Z 7II. |
| 0x0A | Panel mode selector (0 compare+redraw, 1 fill, 2 fill, 3 checkerboard) [C]. |

### Trigger / page selector (critique fix 1)

The trigger must be a value **stock MAIN can never produce**, checked by the MCU hook. Do not put it in snapshot byte 4: that byte is MAIN-owned (it is record byte 0, written on every send), so a stock camera could in principle place `0x48` or `0x5A` there and, with a patched MCU and no module, show the histogram or splash page in place of the status screen, hiding battery, card and error indicators.

Use a **multi-byte magic signature in always-zero bytes `0x01`, `0x02`, `0x03`**: e.g. `0x01='H'`, `0x02='G'`, `0x03=page-id`. Stock MAIN can never produce this because:

- `0x01-0x03` are not in the record-to-snapshot map, so the packer never writes them [C]; and
- the packer's memset clears them to zero before the mapped fields are written [C].

So any non-zero value in `0x01-0x03` can only have come from the module's own hook. The MCU compositor hook requires all three signature bytes to match before it draws a custom page; otherwise it replays the stock compositor prologue. This makes the "module absent -> stock display" guarantee rest on bytes stock MAIN provably never sets, instead of on a byte MAIN owns. M4a re-proves the guarantee against this design.

### Format / bins / bit depth / rate

| Parameter | PoC | Target | Note |
|---|---|---|---|
| Bins | 32 | 64 | panel is 128 px wide, so 64 bins x ~2 px is a natural fit |
| Bit depth | 4 | 4 | |
| Bytes used | 16 | 32 | spare-byte runs above |
| Update rate | — | 2-4 Hz default | see rate feasibility below |

### Hook point

MAIN's packer entry `0x1043028E` does not fit the SDK inline-call entry form (its prologue is a narrow `push {r4-r6,lr}`; the SDK's `narrow_prologue` requires `push.w` / `push+mov` / `b.w`) [C]. The usable hook is the **BL at `0x10205532`** (the EX dispatcher `0x102054FE` calling the send queue `0x10205698`), a real BL inside the SDK patchable window `0x10000000`-`0x10900000` [C].

In the hook, identify the snapshot send by the out-struct, not by a wire channel. The out-struct is `{buf, len, route=[+8] byte, tag=[+0xC] word}`. Filter:

```
out->buf == 0xB25DB134 && out->len == 0x70 && out[8] == 1 && out[0xC] == 4
```

(The channel argument the queue receives is `msg` byte 0, a *logical* channel — the Z7 capture showed it as 3 — not the wire channel 8. For forced sends use the logical channel observed in QEMU, not 8.) When the filter matches, write the bins and the magic signature into the spare bytes, then call the original [I, recommended path]. Do not change frame length or tag.

### Forcing sends (critique fix 2 — mandatory, not optional)

MAIN builds a tag-4 frame **only when a record field changes**; the field updaters (e.g. `0x1077E4A0`, `0x1077E5C2`) compare against the old value and return the change flag [C]. There is no timer path to the packer [I]. A hook-on-send alone would therefore give an essentially static histogram: new bins would reach the panel only when a dial or setting changes. **A forced send is required.**

**Superseded for the camera test (section 8):** the test build does not call the queue at all. It marks the top-display model dirty inside Nikon's own send pass, on the EX manager's own task, and requests that pass with Nikon's own update event [C code path; I on camera]. The paragraph below is the earlier baseline, kept for reference.

Baseline design: the module queues **its own** tag-4 frame — a module-owned buffer copied from `0xB25DB134` plus the bins — through the queue `0x10205698` at 2-4 Hz (<=5 Hz) from a known task context. The patched `ex1840` must also recompose when the histogram bytes change (redraw hook, section 3), because stock `ex1840` redraws only on validated-field changes.

Open items on forced sends (all must be closed in emulation before any flash):

- **Task safety.** Prove the module's queue call does not interleave badly with the `EXMCUSRV` task's own sends. Only send path is dispatcher `0x102054FE` -> queue `0x10205698`.
- **Buffer-pointer-not-copy (open).** The queue hands a buffer *pointer*, not a copy, to the route driver: it stores the buffer pointer into the fragment descriptor and calls `[drv+0xC]`. Trace route-1 driver `[+0xC]`/`[+0x10]` (reached from `0x1022D644`) to learn whether it copies the 256-byte frame or holds the pointer until the SPI transfer completes. If it holds the pointer, each forced frame in flight needs its own stable buffer.
- **Drop counting (fixed misreading).** The counter at `0xB1887BEC` is **reset to 0 on every successful send**, so it counts only *consecutive* failures and cannot measure drops over time. Do not use it as a drop meter. Measure drops with the module's own counter in the hook.
- Option (b), "toggle a harmless field to trigger a stock send", is dropped unless a specific field is identified that is both MAIN-idle and MCU-harmless. The MAIN updaters overwrite and change-compare their fields, so a module toggle fights MAIN.

### Division of labour

MAIN computes the histogram (it already samples a 256-bin histogram cheaply via native `0x1063D397`); the MCU only unpacks bins and draws bars. The MCU has no view of the image and no spare cycles to compute a histogram, so "MCU computes it" is not an option.

### Histogram source gating (critique fix 3)

The existing MAIN histogram sampler runs only in a narrow condition. `histogram_horizon`'s `update_if_due()` returns early when the shooting mode word is non-zero, when there is no live-view page, and unless the rear-LCD native histogram page (page 3) or its overlay (pages 0/3) is visible; sampling is further gated on the display-update tick advancing and on the output changing [C]. So in EVF shooting with the rear page off, in movie mode, and in menus — exactly when a top-panel histogram is most useful — the module would have **no fresh bins**.

New milestone (not yet checked): find a histogram source independent of the rear-LCD page — e.g. call `0x1063D397` from a timer or from the `after_live` hook regardless of page — and prove it returns valid data while the EVF is the active output. Until then, the module only has live bins on photo-mode live-view histogram pages.

### Numbers-only path with no MCU flash [C]

A card module alone, with stock `ex1840`, can only show numbers in Nikon's existing digit/icon slots using valid field values (e.g. a clipping percentage in a digit slot). This is the already-proven, zero-brick-risk path: `shoulder_countdown` drives the panel from MAIN via native setters, camera-verified at 15 s and 30 s [C]. No bars are possible this way.

## 3. The `ex1840` patch

### Hook points and code cave

| Hook | Address | Action |
|---|---|---|
| Compositor | `0x0802D198` | replace the 6-byte prologue with a `b.w` to the cave, +1 halfword pad [C] |
| Redraw compare | `0x0802C328` | replace the 4-byte prologue with a `b.w` to a second island in the cave [C] |
| Cave | `0x08054000` (sector 6) | the Z7 cave `0x08050000` holds data on the Z 7II [C]. The free zero gap runs `0x08053134`-`0x0807FFF0`; keep the cave in sector 6 (<=`0x0805FFFF`) so sector 7 (version marker `0x0807FFF0`, footer `0x0807FF80`) stays stock [C] |

### Drawing logic

The compositor hook reads the magic signature first (section 2). If the signature matches and the page id selects the histogram page, draw bars from the packed spare bytes via an offset table in the cave. If the signature is absent, replay the stock compositor prologue and jump back into the stock compositor, so the panel draws exactly the stock status screen. Trigger-off equivalence is the safety property re-proven by M4a.

Stack note: the histogram path pushes more registers than the stock path. Find the display task's stack size from its RTOS task-create call and check the hook's worst-case stack use against it before trusting M3/M4 beyond pixel output [I, not done].

### What stays visible (critique fix 4)

In the PoC the histogram page replaces the whole screen, drawing none of the stock content (battery warning, card/error, shots remaining). That is not acceptable for a shipped feature: a user could miss a low-battery or card-error warning. Required behaviour:

- the histogram page composes the stock status first and overwrites only a sub-rectangle with bars, **or** keeps a status strip with battery / card / shots-remaining; and
- the page falls back to the stock status screen whenever a validated error or warning field is set.

Which approach is chosen affects what the module must pass (it may need to also forward the few status fields it wants kept). Open design item.

### Validator and read set

`ex1840` validates the same 65 fields as the Z7 at the same offsets; only offsets `0x39` (now 0-2) and `0x66` (now 0-9) allow one more value [C]. The signature bytes and the histogram bytes are outside the validated set [C], so the frame passes the validator unchanged.

**Open read-set item.** "Never read" was measured only during compositor runs and validator probes. Other MCU code — the command handler, power/backlight, the tag-1 consumer, and the panel mode 1-3 branches — was not covered. A byte that some other task interprets could change MCU behaviour outside the display. Before any flash, run an offset/literal scan for every reader of the three state buffers (`0x20013FC6`, `0x20018AD4`, the prev-copy) across the whole image, and log reads of the spare offsets in a full display-task run including mode paths 1-3 and the panel converter.

### Rate feasibility (critique fix 6)

Each update is a full recompose plus a panel-stream transfer (converter `0x0802D3E8`, flush `0x0802D9A4`). Neither the panel SPI clock nor the LCD pixel-response time is known, and reflective mono LCDs often smear at 5-10 Hz, especially in the cold. **Default to 2-4 Hz**, measure redraw duration from the panel SPI configuration, and send only when the downsampled bins actually change so the panel is not redrawn needlessly.

## 4. Flash path and brick routes

### Wire format (MAIN -> MCU snapshot frame) [C]

256-byte frame on SPI0: byte 0 channel, byte 1 route, u16le length (112) at +2, two opaque u16 words at +4/+6, payload at +8..+119, two framing bytes near the end, whole-frame checksum constraint. Payload byte 0 is the tag; the MCU accepts tag 1 (20-byte) and tag 4 (112-byte) only.

### Container and boot [C unless noted]

| Item | Z 7II (`ex1840`) |
|---|---|
| Container | component-only `EX1840??.BIN`, member size `0x80002`, CRC-16/XMODEM over the whole member = 0 |
| Image CRC / signature | none found in `ex1840` (a scan for CRC polynomials and the STM32 CRC peripheral found only a peripheral-range table, not a verify — a scan, not a proof) |
| Boot gate | `0x08000E2C` compares a 9-byte marker at `0x080037F0` vs `0x0807FFF0`; on mismatch or erased marker it copies the flasher `0x08000F7C` -> `0x2003C000` and jumps to the RAM flasher |
| App-driven flasher entry | `0x08000E88`, called from the app command handler `0x0804296E` |
| Flasher | relocated copy of `ex1610`'s (~0.948 similar); program-block routine `0x08001354`, sector-erase helper `0x080013E0` erasing on block indices 0/0x80/0x100/0x180/0x200/0x400/0x800/0xC00; commit erases sector 7 and writes the footer at `0x0807FF80` |
| Sector map | STM32F2/F4 512 KiB (4x16K, 1x64K, 3x128K) |
| MAIN marker | MAIN C 1.70 contains the string `EX1840??.BIN`, so an EX-only card update probably works as on the Z7 [I] |

### Why "only sectors 5-6 differ" is not a brick-risk argument (critique fix 5)

The EX update **streams the whole `0x80002` image** during a flash. Whether sectors 0-4 are rewritten depends on which block indices MAIN's updater sends, not on which bytes the patch changed. "Only sectors 5-6 differ from stock" therefore says nothing about brick risk. The deciding question is the block range MAIN sends.

Three further facts sharpen the risk:

- **Marker-written-last (unknown).** Sector 7 is erased at block `0xC00`, which also covers the footer/marker block. If the image's last block writes the marker before commit, an interrupted flash can look valid to the boot gate while the app is corrupt. Whether the marker is written strictly last is not established in the flasher's command sequence.
- **No watchdog (confirmed).** `ex1840` has no IWDG/WWDG literal. NMI is a spin; the HardFault/MemManage handlers save state into a RAM block but it was not traced whether they reset. A patched app that hangs or faults *with a valid marker* may loop forever with no flasher entry — the boot gate re-enters the flasher only on a bad/erased marker, otherwise entry is app-driven.
- **MCU's other duties unmapped**, and the **Z 7II MAIN update gates not yet traced** (Z7 had accept `0x101B5ECC`, battery gate `0x101F3EDC`, commit `0x101B6E4E` with whole-file CRC-16 = 0, EX stage `0x101B7294`; none re-traced on `eg1840`).

### Go / no-go checklist

All must be green before any real flash. Today items 1, 7, 8 are red.

| # | Item | Status |
|---|---|---|
| 1 | Sector-0 block range: confirmed EXMCUFUP does NOT rewrite sector 0 (the flasher/bootloader), OR a verified recovery path exists | **RED** — unanswered, deciding gate |
| 2 | Marker written strictly last, proven in the flasher command sequence | RED — not established |
| 3 | Resealed member: size `0x80002`, whole-member CRC-16/XMODEM = 0, only sectors 5-6 changed, version marker and footer byte-identical to stock | GREEN [C, lab] (does not by itself bound brick risk — see above) |
| 4 | Boot gate 9-byte marker compare unaffected | GREEN [C] |
| 5 | Trigger-off output byte-identical to stock over the corrected state matrix (M4a) and over real captured tag-4 frames | AMBER — proven in Unicorn only, and the corrected matrix (M4a) is not yet run |
| 6 | Fault handlers' end state traced (reset or spin) and a way for MAIN to force the MCU back into its flasher if the app is wedged | RED — not traced |
| 7 | Patched-code runtime behaviour under the real MCU scheduler proven safe | RED — needs option B (full MCU emulation) |
| 8 | MCU recovery on an app fault known | RED — unanswered |
| 9 | MAIN accept/commit/EX-stage path on `eg1840` re-traced; whole-file CRC-16 reseal confirmed; battery gate present | AMBER — not traced on `eg1840` |
| 10 | Nikon's official C 1.70 package does not silently re-flash EX when the version string is unchanged at 01.30.00 (the patch keeps that version) | RED — not checked |

### How to answer the gating questions

Only two routes answer items 1/6/7/8:

- a **logic-analyser capture of a stock EX update** on a real camera (reads the actual block indices and the commit order), or
- **option B: a faithful MCU-flasher responder in QEMU** — a Cortex-M4 core with an STM32 flash-interface model (estimated weeks).

**Recommendation: do not flash while items 1, 2, 6, 7, 8, 10 are open. All histogram work to date stays in emulation.**

## 5. Owner-facing toggle and the stock-module-absent case

Add the top-display histogram as a module feature (pattern of `histogram_horizon`'s menu): rows Off (default) / Histogram / (later) Waveform, Custom page. When on, the module downsamples the 256-bin histogram and writes the bins + the magic signature into the snapshot via the `0x10205532` hook, plus forced sends at 2-4 Hz. Off writes nothing, so the compositor hook falls through to stock drawing.

Critical safety property: when the magic signature is absent — whenever the module is not installed, not loaded, or the feature is Off — the patched `ex1840` draws the normal status screen. This is proven in the PoC for the old byte-4 trigger over 300 all-zero-spare states; it must be re-proven for the signature design and against real frames in M4a before it can be relied on.

## 6. Open questions (carried forward)

- [RED] Sector-0 / block-range brick question (section 4, item 1). Deciding gate for any flash.
- [RED] Is the version marker written strictly last? No watchdog, so a hung patched app may be unrecoverable (section 4).
- [I] MAIN data path and send cadence unproven on hardware: the hook at `0x10205532` has never run in QEMU (M5a); the camera test build (section 8) is the first run. Forced sends use Nikon's own send pass (hook B, section 8); traced in code, untested on the camera.
- [I] Buffer-pointer-not-copy: does the route-1 driver copy the frame or hold the pointer until SPI completes?
- [I] Histogram source gating: the independent sampler path (section 8) is untested with the rear LCD page off or in the EVF; movie and menus have no source.
- [I] Read-set only covers the compositor and validator; other MCU tasks not scanned for readers of the spare bytes.
- [I] Panel refresh rate and smear at the chosen update rate unmeasured.
- [I] Where MAIN's tag-5 (240-byte) frames go (likely a different peer, not the top display).
- [I] MAIN accept/commit/EX-stage gates on `eg1840` not traced.

## 7. Prior Z7 research and private artifacts

The original-Z7 shoulder research this plan builds on lives in the Z7 extensions repo (not reproduced here):

- https://github.com/tylermcm/nikon-z7-extensions/blob/main/notes/SHOULDER_FLASH_ASSESSMENT.md
- https://github.com/tylermcm/nikon-z7-extensions/blob/main/notes/SPLASH_RESEARCH_2026-12-09.md

All emulation artifacts — firmware images decrypted from the owner's own update packages, the Unicorn lab scripts, the patched-image report, the QEMU observer patch, the packer maps, and any rendered panel images — are kept in private session scratch and are **never committed** and never flashed. They are not listed by path here because they are not part of this repo.

MAIN-side references used by the module (already in this repo): `histogram_horizon` (the 256-bin sampler) and `shoulder_countdown` (the proven numbers-only panel setters).

## 8. Camera test build: MAIN half on a stock MCU (`--top-display-test`)

`python3 extensions/build_modules.py --top-display-test --output Z72APP.BIN` builds the normal feature set plus plugin `extensions/plugins/top_display_histogram` (version string `v0.39.4-tdh1`). Without the flag the normal build is byte-identical to v0.39.4 (`5ba77520...`, checked by `extensions/tools/test_top_display_histogram.py`). Shared files change only behind `Z72_TOP_DISPLAY_TEST` (the `histogram_horizon` sample offer and the menu placement entry).

**Purpose.** No EX flash (flashing stays NO-GO, section 4). With the stock `ex1840` the spare bytes are ignored, so the camera test can only prove the MAIN half: the hook runs on the real send path, the snapshot gets the bins and signature, extra sends happen at the chosen rate, the stock top display keeps showing correct information, and live view, shooting, menus, sleep/wake and power-off are unaffected. Everything is counted in Setup > Export log, section `top_display_histogram`.

### Menu

Setup menu, below Export log: **Top display histogram (test)**: OFF (default) / ON / ON - test pattern. Saved in `TDHIST.CFG` (magic `TDH1`). OFF at boot means no Nikon code is patched at all. Switching to ON installs the hooks from the module's own task; switching back to OFF restores both call sites to Nikon's BL (the SDK restore keeps the branch island, so a call already inside the hook finishes safely). The hooks also pass through while OFF, as a second line of defence. Install-on-ON / restore-on-OFF was chosen over install-at-boot because a camera with the row OFF then runs stock code at both sites, and the restore path is the same one `flexible_color` and `shoulder_countdown` already use.

### Snapshot byte layout (what the module writes) [C, Unicorn test against Nikon's real packer]

| Snapshot offset | Value |
|---|---|
| `0x01`, `0x02`, `0x03` | `'H'` (0x48), `'G'` (0x47), page `1` (histogram) |
| `0x26-0x2B, 0x33-0x37, 0x3B-0x3F, 0x42-0x47, 0x53-0x57, 0x5F-0x63` (32 bytes, in this order) | byte *j* = bin 2*j* in the high nibble, bin 2*j*+1 in the low nibble; 64 bins of 0..15 |
| every other byte | untouched |

This is exactly `pack_bins` / `unpack_bins` / `has_signature` of z7ii-qemu `tools/z72_shoulder_patch.py` (`BIN_BYTES`, `SIGNATURE_BYTES`); the Unicorn test cross-checks the module output with that decoder when the z7ii-qemu checkout is present. The remaining 9 spare bytes (`0x07, 0x09, 0x0B, 0x15-0x17, 0x23, 0x6E, 0x6F`) stay zero. If any of the 35 target bytes is not zero when the hook runs (stock MAIN never writes them), the frame is sent unchanged and counted as `skip_spare_nonzero`.

Bins: 256 native bins summed in groups of 4, scaled like `histogram_horizon` (the peak, capped at 4x the mean of the non-empty groups), rounded to 0..15. Test pattern: bin *i* = ((*i* + phase) mod 64) / 4, phase +1 every 250 ms (a ramp moving one bin per step). Live bins older than 1.5 s (test pattern: 1 s) are not sent; the frame goes out stock and counts as `skip_no_fresh_bins`.

### Hook A: the send [C]

- Site `0x10205532`: `bl 0x10205698` inside the EX send `0x102054FE`, after the channel object filled the out-struct on the stack. Island `0x100FFD68`.
- Out-struct `{buf, len, route byte at +8, tag word at +0xC}`. Filter: `buf == 0xB25DB134 && len == 0x70 && route == 1 && tag == 4`, and snapshot byte 0 == 4. Unique: the snapshot base `0xB25DB120` has a single literal in the master (`0x1043058C`, shared by the three packers: tag 1 at +0 len 0x14, tag 4 at +0x14 len 0x70, tag 5 at +0x84 len 0xF0). Nikon's real tag-4 packer `0x1043028E`, run in Unicorn on 50 random records, always produces `{0xB25DB134, 0x70, 1, 4}` with all 44 spare bytes zero, and the patched site delivers that frame to the hook with only the layout bytes changed.
- The queue argument `r0` is the channel byte the EX send reads (`ldrb r6,[r1]`). For the tag-4 frame it is 8 in the emulator (z7ii-qemu M5a runs `on02`, `live02`) [C emulator, I on camera]; it is not the model-table channel 4. Logged as `last_channel`.
- The queue keeps a pointer, not a copy [C]. `0x10205698` builds a 0x18-byte descriptor whose buffer field is `[out]`, and hands it to the route-1 object `0xB1887B68` (ops table ROM `0x12421AFC`): `+0x8` reserves a slot under the lock, `+0xC` copies only the descriptor into the busy list. The link task `0x1020B7E8` takes the next descriptor through `0x102054EE`, which first removes the previous one (`0x10205640`) and then peeks (`0x1020545C`). It then copies `[descriptor+8]` (the snapshot `0xB25DB134`) into its TX frame at +8 (`0x1020BDB6`) and stores the checksum `0xFF - sum` at `[frame+0xFF]` (`0x1020BD96`). So the hook's writes happen before their own frame is enqueued and cannot tear it. A later pack can overlap the link task's copy of an older tag-4 descriptor that is still queued, though: the packer memsets the snapshot first, and it shares no lock with the link task. That race exists in stock. The forced sends must not make it more likely, so hook B skips its mark while the route-1 busy list is non-empty (below).

### Hook B and forced sends [C code path, I on camera]

Traced in the master:

- `0x106D0A52` is the EX manager's event-batch dispatcher (argument = received event flags). Bit 6 (0x40) calls `0x106D208C`, which, once per batch, clears every model's dirty word (`0x1061D45E` -> service vtable +0x10 = `0x1052E4DC`), sets the batch flag `0xB1886278`, then processes only the pending slots of `0xB25D8974 + 4*i + 0xC4` (the slots Nikon's setter `0x106CF611` fills before it posts 0x40 on `0xB25D8720`).
- At the end of the batch, if `0xB1886278` is set, it is cleared and the send pass runs: `0x106D0C3A: bl 0x1061D462` -> service vtable +0x14 = `0x1052E62A`, which sends every model whose dirty word (model entry +4; entries 0x28 bytes at `[service+0xAC]`, count `[service+0xB0]`) is non-zero.
- The top-display model is the entry with update hook `0x1077E90F` (+0x18) and getter `0x1077EA01` (+0x24), channel 4 (stock table at `0x12441F10`).

Hook B is an inline call hook on `0x106D0C3A` (island `0x100FFD70`). When a resend was requested and the row is not OFF, it marks the top-display model dirty, then calls Nikon's send pass. It does not mark the model when:

- the model is already dirty (`force_already_dirty`);
- capture started or the camera is powering off since the request (`force_skip_late_capture`, a re-check of the same bytes the request checked);
- Nikon's route-1 EX queue still holds a descriptor (`force_skip_queue_busy`). The check is `0x10205632(1)`, which goes through `[route object + 0x1C]` = thunk `0x1022D7C8` to `0x1022D83E(0xB1887B68)`. That function takes the queue lock (`[obj+0x34]`) and returns 1 unless the busy list (`[obj+0x30]`, count at +8) is empty [C]. Stock calls `0x10205632` for routes 0..2 on this same task right after every queue call (`0x1020553A`). The emulator never saw the list busy at batch time (`force_skip_queue_busy = 0` in `on02`). The resend therefore runs on the EX manager's own task, through Nikon's own send pass, dispatcher, packer and queue, with the current record: no displayed state changes and no foreign-task queue call. The request is the module task posting flag 0x40 on `0xB25D8720` (`0x1061D3B6`), as Nikon's setter does from any task (camera-proven by `shoulder_countdown`); with no pending slot that batch only clears the dirty words and runs the send pass. Rate: at most 2 Hz (`Z72_TDH_RATE_HZ`, 1..4 at build time). No request is made while `z72_photo_capture_idle()` is false (capture, burst, card write of the capture), while powering off, when there are no fresh bins for the current mode (`force_skip_no_bins`: menus, playback, standby, movie, no live view), or when the fresh bins equal the last bins sent (`force_skip_unchanged`). With ON and no source, the module therefore causes no extra EX or MCU traffic. In stock MCU mode 3 the handler flushes the panel on every frame, so this matters there. In test-pattern mode the ramp changes every 250 ms, so requests run at the full 2 Hz.

Not proven: that `0x106D0A52` is run with the flags of `0xB25D8720` on the camera (the EX manager task does not run in the QEMU assisted state), and that the extra batch interleaves harmlessly with the EX link state machine's own model service `0x1052EB8A` (the same interleaving exists whenever Nikon's setters post 0x40). The export shows it: `force_requested`, `force_acknowledged` (the send pass consumed a request), `force_marked_dirty`, `force_already_dirty`, `frames_after_force` (a top-display frame followed the mark). If hook B cannot be installed the build runs hook-only (`state = hook only (no forced sends)`): bins ride on Nikon's own sends.

### Histogram sources [C code; I whether the independent path returns data in EVF]

1. `histogram_horizon`: after each successful `0x1063D397` sample it offers the 256 bins (`hh_offers`, `hh_published`). This needs the rear-LCD histogram page (section 2).
2. Independent: when (1) has not published for 600 ms, the module's own `after_live` (GUI task, the same task and hook point as `histogram_horizon`) calls `0x1063D397` at most 4 times per second, under `histogram_horizon`'s sampler preconditions minus the page, widget and mask checks (photo live view only). `0x1063D397` -> `0x10266278` reads Nikon's statistics under a semaphore with a one-tick timeout. Counted as `independent_ok`, `independent_fail` (the native call returned 0), `independent_empty`, `independent_blocked` (preconditions false). If it never succeeds in EVF the log says so; no data is invented.

### Export log keys

`mode, state, hooks, forced_send_hz, hook_calls, top_frames, other_frames, frames_modified, skip_off, skip_tag, skip_no_fresh_bins, skip_spare_nonzero, force_requested, force_skip_capture, force_skip_power, force_unconsumed, force_acknowledged, force_marked_dirty, force_already_dirty, force_model_missing, frames_after_force, send_pass_calls, hh_offers, hh_published, independent_ok, independent_fail, independent_empty, independent_blocked, pattern_frames, install_attempts, restores, force_skip_no_bins, force_skip_unchanged, force_skip_late_capture, force_skip_queue_busy, last_channel, last_source, last_sent_source, last_bins_fnv, last_sent_fnv, last_bins (32 bytes hex, the snapshot bin bytes in layout order), last_bins_age_ms`.

The test build's export buffer is 64 KB (`Z72_DIAGNOSTIC_LOG_BYTES`, test defines only), up from 16 KB. The exporter writes no file at all on overflow, and this section (about 1.1 KB) comes late in the full feature set.

### Tests

- `python3 extensions/tools/test_top_display_histogram.py [--firmware eg1840_mas_01700]`: Unicorn run of the compiled module: OFF pass-through, only the allowed offsets change, signature, bin packing against an independent decoder and z7ii-qemu's, foreign frames untouched, non-zero target bytes refused, stale bins refused, test pattern, hook B dirty mark and pass-through and its gates (already dirty, queue busy, late capture or power-off, OFF, model missing), request event and its gates (no fresh bins, unchanged bins, capture), export section; with the firmware also the stock site words, zero islands, the single snapshot literal, Nikon's real packer through the patched BL, and the stock model table; finally the normal build hash.
- `tests/test_top_display_histogram_layout.py`: layout constant vs plan, not in the normal feature set, shared-file guards.
- The SDK's build-time hook check (`extensions/tools/inline_hooks.py`) runs on the test build: no site or island overlaps another feature.
- z7ii-qemu milestone M5a (runs in its ignored `.local/tdh/`): the build loads on the r5 host and reads `TDHIST.CFG`, and both hooks install. In test-pattern mode every forced batch gives exactly one valid tag-4 frame, and only `0x01-0x03`, the 32 bin bytes and the wire checksum differ from stock (`on02`). With ON and no live view, no forced sends are made (`force_skip_no_bins`) and every frame is stock (`live02`). OFF restores both sites. The emulator has three stand-ins: the capture-idle byte, an HLE call of `0x106D0A52(0x40)` for the EX manager task, and OFF set through GDB.

### Status (2026-12-22)

- Built: `v0.39.4-tdh1`, 928,296 bytes, sha256 `b59d0a2d6fecb4a46a52dffaf157b9e322a2ac051607f5b6263e00e32b0f7971`. The normal build is unchanged (`5ba77520…78ef`).
- Review fixes are in. Forced sends happen only with fresh, changed bins; hook B skips while the EX queue is busy and re-checks capture; the export buffer is 64 KB; the owner guide has recovery steps.
- Proven: Unicorn and emulator (above). **Not proven:** anything on the camera. That includes whether the real EX manager task runs the 0x40 batch, whether capture-idle reads true at idle, the live sources (rear page and EVF), interleaving with the EX link state machine, menu save of `TDHIST.CFG`, and the rendering of the Setup page.
- Next: the owner runs the camera procedure in [top-display-histogram-test.md](top-display-histogram-test.md) on a stock MCU and sends the export logs back. MCU flashing stays NO-GO (section 4).
