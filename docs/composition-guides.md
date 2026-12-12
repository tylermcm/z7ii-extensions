# Composition guides (framing grid values) / 构图参考线

Nikon Z 7II C 1.70 · 2026-12-11 · tracks
[nikon-z7-extensions issue #7](https://github.com/tylermcm/nikon-z7-extensions/issues/7)
(phi grid, golden spiral and triangles, dynamic symmetry, leading lines,
head/lead room, rotation/mirroring, opacity, Fn preview).

## 1. Survey: how the Z 7II draws grids and what can draw curves

### 1.1 The framing grid is a hardware line pattern, not pixels

`plugins/framing_grid/grid.c` never draws. It edits Nikon's own display
packet in place (`observe_packet`, display queue commands `0x42061004` and,
on the secondary channel, `0x42060004` LCD / `0x42062004` EVF). Each packet
holds up to five `{type, descriptor}` entries; type 4 is the grid descriptor.
`grid_transform` rewrites only these 16-bit fields of the 48-byte descriptor:

| Offset | Meaning (as used since v0.1.0-preview.1, camera-tested) |
| --- | --- |
| `0x14`, `0x18` / `0x22`, `0x26` | viewport left/right, top/bottom (kept) |
| `0x16`, `0x1a` | first horizontal line top/bottom (thickness = difference) |
| `0x20`, `0x24` | first vertical line left/right |
| `0x10`, `0x1c` | vertical / horizontal step between lines |
| byte `0x12`, `0x1e` | number of horizontal / vertical lines (stock 4x4 = 3) |

So one descriptor is "N equally spaced full-length horizontal lines plus M
equally spaced full-length vertical lines". The WonderLantern z7-qemu research
notes (`z7ii-qemu/docs/research-notes.md`, "Independent LCD-grid extension")
found the same thing on the original Z7: repeated rectangles in display
registers 1600..1618 with an enable gate at 1620, separate from OpenVG. The
same renderer serves LCD and EVF (both commands are rewritten), and Nikon's
d12 switch (property `0x112d`) and layer 4 visibility (`0x1063644b(1,4,on)`)
show or hide it.

Consequence: any style with equally spaced straight H/V lines is cheap and
works on LCD and EVF (2x2, 3x3, 4x4, 6x6, golden ratio = first line at 0.382,
second at 0.618 because the spacing is symmetric). Unequal spacing within one
axis, diagonals and curves cannot be expressed in this descriptor.

### 1.2 OpenVG exists in C 1.70 and the module already calls it

C 1.70 has the same DMP OpenVG 1.1 implementation as the original Z7. Its
export table is at `0x1239AE28`: 111 `{name, Thumb address}` pairs, names in
`0x1209B...` (dumped with a private script, `survey/vgtable.py` in the
build folder). The entries the guides use:

| Name | C 1.70 | Name | C 1.70 |
| --- | --- | --- | --- |
| vgGetError | 0x10643295 | vgCreatePath | 0x10643acf |
| vgFinish | 0x106432cb | vgDestroyPath | 0x10643b23 |
| vgSetf | 0x106433af | vgAppendPathData | 0x10643b8d |
| vgSeti | 0x106433cb | vgDrawPath | 0x10643cbb |
| vgSetfv | 0x106433e7 | vgCreatePaint | 0x10643cf9 |
| vgSetiv | 0x10643407 | vgDestroyPaint | 0x10643d13 |
| vgGetf | 0x10643427 | vgSetPaint | 0x10643d2b |
| vgGeti | 0x10643441 | vgGetPaint | 0x10643d47 |
| vgGetVectorSize | 0x1064345b | vgSetParameteri | 0x10643557 |
| vgGetfv | 0x10643475 | vgSetParameterfv | 0x106435fb |
| vgGetiv | 0x10643495 | | |

Evidence that module code may call them directly, in the graphics task:

- `plugins/composition_reference/overlay.c` (camera-tested since
  v0.1.0-preview.33) already calls `vgGeti 0x10643441`, `vgGetiv 0x10643495`,
  `vgSetiv 0x10643407` and `vgSeti 0x106433cb` for `VG_SCISSOR_RECTS (0x1106)`
  and `VG_SCISSORING (0x1131)` from its `draw_content` hook, then Nikon's image
  primitive `0x105a9911` and `0x105a8b43`.
- `0x105a8b43` is `b.w 0x106432ca` (vgFinish) and `0x106449af` returns the
  current OpenVG context (it sets the context's surface-touched flag), so the
  graphics task is itself the OpenVG renderer; there is no separate render
  queue between the module and OpenVG as on the original Z7 (its
  `NATIVE_RENDER_LOCK`). `0x105a8b47` is the queued variant that posts
  `0x42010011` back to that task.
- Nikon's own primitives at `0x105a90b0..0x105a9190` (filled rectangles) do
  `vgSeti(VG_MATRIX_MODE, PATH_USER_TO_SURFACE)`, `vgCreatePath(0, F, 1.0, 0,
  0, 0, 0xfff)`, `vgCreatePaint`, `vgSetParameteri(paint, 0x1a00, 0x1b00)`,
  `vgSetParameterfv(paint, 0x1a01, 4, rgba)`, `vguRect`, `vgSetPaint`,
  `vgDrawPath(path, FILL)`, `vgDestroyPath`, `vgSetPaint(0, FILL)` per call.
  They do not load a matrix, so a path drawn in the same coordinates as
  Nikon's clear rectangles lands where Nikon's widgets land.
- Blending: the reference image's per-pixel alpha (10% to 100%) is visible on
  the camera, so the GUI layer is alpha-composited over live view. A stroked
  path with a translucent paint therefore gives adjustable opacity.

### 1.3 How the other overlays draw

| Feature | Method |
| --- | --- |
| Framing grid | hardware line descriptor (above) |
| Composition reference | OpenVG image under Nikon's widgets: intercepts the graphics clear `0x42010017` on the LCD target (2) and scratch target (1), runs Nikon's clear, then draws the texture scissored to the cleared rectangle |
| Virtual horizon (new_horizon) | CPU pixels written into the native OSD (`0xb181d384`, uncached alias via `0x103c5a7b`) from inline hooks on Nikon's horizon paint/clear, with a pixel backup for restore |
| Histogram / waveform | Nikon's histogram widget objects and data buffers |

### 1.4 Chosen design for curves and diagonals

Guides are drawn exactly like the composition reference: underneath Nikon's
widgets, into every rectangle Nikon clears in photo live view on the rear
monitor. Nikon clears before it repaints, so

- no erase pass is needed (the original Z7's transparent-stroke erase and its
  icon notches do not apply): a region Nikon clears gets the guide again, or
  not, and Nikon's widgets are painted on top;
- a full-layer repaint (menu, playback, DISP change) simply repaints the guide
  if it is still wanted;
- changing the wanted guide in live view (Custom DISP page with its own grid,
  for example) asks Nikon for a full clear plus redraw, the same request the
  composition reference uses for its toggle (`0x105a9669`, `0x10554cf9`).
- The composition reference has priority on a clear it owns; it calls the
  guide stroke after its texture, so the guide stays above the reference.

Limits found in the survey:

- LCD only. The EVF GUI target is not identified on the Z 7II (the
  composition reference is LCD-only for the same reason), so guide values show
  nothing in the EVF. The straight grids still use the hardware grid on both.
- The emulator (z7ii-qemu) has no shooting screen or LCD scanout yet, so
  guides cannot be captured on live view there; the menu is captured, and the
  guide geometry is rendered offline from the exact table the module uses.

## 2. Values

**Custom Settings > d13 Framing grid display** (stock d12). One row, more
values; the page scrolls (7 visible, as Nikon's own long lists):

| Value | Stored | Drawn by | Where |
| --- | --- | --- | --- |
| Off | 0 | - | - |
| 2x2 (center cross) | 4 | Nikon line grid | LCD, EVF |
| 3x3 | 2 | Nikon line grid | LCD, EVF |
| 4x4 | 1 | Nikon line grid | LCD, EVF |
| 6x6 (new) | 6 | Nikon line grid, 5 lines each way | LCD, EVF |
| Golden ratio (phi grid) | 3 | Nikon line grid, 0.382 / 0.618 | LCD, EVF |
| Golden spiral, upper left / upper right / lower left / lower right (new) | 11 / 10 / 9 / 8 | OpenVG stroke | LCD |
| Golden triangles, descending / ascending (new) | 12 / 13 | OpenVG stroke | LCD |
| Dynamic symmetry (new) | 14 | OpenVG stroke | LCD |

- 2x2 already is the center cross and Golden ratio already is the phi grid
  (lines at 1/(1+phi) and phi/(1+phi)), so no duplicate values were added.
- The value is saved in `EXTENSIONS/GRIDDEV.CFG` as before (old files load
  unchanged; 5 and 7 stay invalid). Line grids turn Nikon's d12 switch on;
  Off and the guides turn it off, so a guide never sits on top of Nikon's
  4x4. The guides do not depend on that switch at start-up.
- The Custom Settings list shows the selected guide in the d13 row's value
  column (Nikon's own value would read OFF, its stored switch): SUL, SUR,
  SLL, SLR (golden spiral corner), Tr\\ / Tr/ (golden triangles, descending /
  ascending diagonal), Dyn (dynamic symmetry). Three characters, measured in
  the emulator at 54-56 px against Nikon's OFF at 56 px in the 80 px value
  box (four characters fill the box edge to edge). Off and line grids keep
  Nikon's value (OFF / ON). How: the module points the row at its own
  dynamic text slot 288 whenever the d13 value is saved and at start-up
  (Nikon builds the list widgets from the row words when the list is shown
  again), and puts the slot back into the row's value widget after Nikon's
  list paint, which sets the stock value by control ID 0x1c12
  (`sdk/menu/stock_value.h`, `z72_menu_resources.stock_value`). Nikon's
  changed-item star follows its stored switch, so a guide shows no star.
  Not covered: My Menu (not checked whether it shows values; it would show
  Nikon's OFF).
- Custom DISP pages (Display 1-4 > Framing grid) gain 6x6 (value 6 in their
  3-bit field; Follow keeps 5). They cannot store a guide; a page set to
  Follow d13 shows the d13 guide, a page with its own grid shows none.
- Reset custom settings returns a guide to Off (line grids keep upstream
  behavior: Nikon's own reset turns d12 off).
- Labels of the new guide values are English in all languages for now (the
  Chinese UI faces were not checked for the needed glyphs); 6x6 is plain text.
- If the C 1.70 OpenVG export table does not match, the guide values are not
  offered (6 values) and nothing is drawn.

Guide geometry (`tools/z72_guide_paths.py` writes
`plugins/framing_grid/guide_assets.h`; the module has no division or floating
point, it maps the table with a multiply and a shift and mirrors it):

- Golden spiral: quarter-circle arcs (one cubic each) through 10 nested golden
  squares cut left, top, right, bottom, stretched from phi:1 to the 3:2 frame,
  plus the first 7 square dividers (the first two are the 0.618 lines). The
  unmirrored spiral converges at (0.725, 0.725), lower right; mirrors give the
  other corners.
- Golden triangles: one diagonal and the perpendiculars to it from the other
  two corners (feet at 30.8% and 69.2% along a 3:2 diagonal).
- Dynamic symmetry: both diagonals and the four reciprocals (perpendicular to
  a diagonal through a corner, meeting the long side at 320 px of 720).
- Stroke: 2 px, light gray (216,216,216), opaque, butt caps, round joins,
  source-over, path and paint created once and kept in Nikon's context.

## 3. How a guide is drawn (rear monitor, photo live view)

`plugins/framing_grid/guides.c`:

1. GUI task (`update_live`): the wanted guide is the d13 guide if guides are
   available, photo live view is on the rear monitor
   (`z72_f2_photo_context`), and the Custom DISP page follows d13.
2. Graphics task (`draw_content`, before the composition reference): for a
   Nikon clear `0x42010017` on target 2 (any rectangle) or target 1 (full
   rectangle only), it runs Nikon's clear with a deferred completion, sets the
   scissor to the cleared rectangle (intersected with Nikon's scissor if
   scissoring is on), strokes the cached path, `vgFinish`, restores the
   scissor and every OpenVG state it touched, then completes Nikon's message.
3. While the composition reference shows or hides its image it owns the clear
   (`composition_owns_clear`) and calls `z72_guide_underlay` after its
   texture, so the guide stays above the reference.
4. When the wanted guide differs from the one last painted over the whole
   layer (changed in live view, or turned off), it asks once for Nikon's full
   clear and redraw (`0x105a9669` full rectangle, `0x10554cf9`). Entering live
   view it waits 20 GUI passes first, since Nikon's own full repaint normally
   paints it.
5. After a capture Nikon can blank the layer without a clear (original Z7
   lesson). The GUI task reads 4 to 6 anchor pixels on the guide in the active
   rear OSD (`0xb181d384`); once it has seen them painted, all of them
   transparent asks for one repaint. If the layer cannot be read it never
   asks, so it cannot loop.

Because nothing is erased by hand there are no notches in Nikon's icons, and
menus, playback and DISP changes just repaint (the guide comes back with the
first live view clear). The stroke runs per cleared rectangle; with the cached
path one stroke is about 20 OpenVG state calls plus the draw.

## 4. Evidence and checks (2026-12-11)

- `tests/test_framing_guides.py` (12 compiled ARM/Unicorn tests, synthetic
  OpenVG stand-ins): 6x6 descriptor (first line 120, step 120, 5 lines on a
  720 px viewport), 2x2/3x3/4x4/golden unchanged, guides leave Nikon's
  descriptor alone, accepted stored values, paths equal the generator and
  mirror exactly (+-1/16 px), generated header current, export-table gate,
  clear -> native clear -> scissored stroke -> finish -> completion with all
  state restored, scissor intersection, no guide outside live view or on a
  page with its own grid, scratch target full clears only, path cache, reset.
- Emulator (assisted r5 host, LOADED 11 / module 0): d13 page lists the 13
  values with 7 visible and scrolls to Dynamic symmetry; Custom DISP Framing
  grid lists 6x6. The emulator has no shooting screen, so the guides were not
  seen on live view. An emulator-only probe build (`-DZ72_GUIDE_PROBE=8`)
  stroked the spiral through the firmware's own OpenVG 13 times in menus:
  no fault, no failure count, and `vgGetError` read back 0 (VG_NO_ERROR) after
  the stroke, so the path format (S_32, scale 1/16, move/line/cubic) and the
  call sequence are accepted by C 1.70. Nothing became visible there (menu
  frames are drawn on the temporary target 1 behind an opaque background).
- Upstream `cargo test --locked --offline --manifest-path tools/build-master/Cargo.toml`:
  3 passed, 1 fixture test ignored. `tests/test_menu_placement.py` 13 pass,
  `tests/test_native_options.py` 7 pass, `tests/test_framing_guides.py` 12 pass,
  `tools/z72_guide_paths.py --check` current.
- Final module (code of 6cb0acf), LLVM 20.1.2 via Zig 0.15.2: `Z72APP.BIN`
  671,144 bytes, BSS 6,165,820, SHA-256
  `dfc00f09de24257e0d6ed3a2f80fae492be81c7f1b822461ae679252dd558faa`.
- Private evidence: `WonderLanternZ7/.private/builds/20261211-z7ii-grids/claude-01/`
  (`final/d13`, `final/disp`, `final/sheets/*.png`, `geometry/` offline renders
  of every value from the module's tables, `probe-08d` probe counters,
  `survey/` OpenVG table and disassembly notes, test logs).

### d13 row value (2026-12-12)

- `tests/test_framing_grid_value.py` (8 compiled ARM/Unicorn tests): labels
  per guide, none for Off/line grids, row words to slot and back to stock,
  paint after Nikon only for a row built for the slot, page without the row
  or widgets, unallocated slot keeps Nikon's row, every saved change (pick,
  Reset custom settings) refreshes the rows, failed card write does not.
- Emulator (in-memory settings card in the private driver): each guide
  picked in turn shows its label; leaving and re-entering the list keeps it;
  Golden ratio, 3x3, 2x2 show ON and Off shows OFF; power-on with
  GRIDDEV.CFG = Dynamic symmetry shows Dyn; Reset custom settings from SLR
  saves Off and shows OFF (module reset only: Nikon's own Yes handler
  faults in the assisted emulator and was skipped there). Evidence:
  `WonderLanternZ7/.private/builds/20261212-z7ii-d13label/`.

## 5. Needs the camera

- Guides visible on the rear monitor in photo live view, correct way up, under
  Nikon's widgets, on every native DISP page; gone in menus/playback/EVF.
- Partial redraws (exposure changes, AF point moves) keep the guide intact;
  after a capture the guide returns (anchor check) without flicker loops.
- Switching guide/Off in d13 and Custom DISP pages with own grid vs Follow.
- d13 row value column with each guide (SUL ... Dyn), after power cycle and
  Reset custom settings; d13 in My Menu.
- With the composition reference shown: guide above the reference.
- 6x6 lines on LCD and EVF (hardware line count 5 is new on this body).
- Live view smoothness with a guide (cost of a stroke per cleared rectangle).

## 6. Not done: design notes

- **Opacity.** Cheap: the paint alpha (`FLOAT_ONE` in `guides.c`) is the only
  change, the GUI layer is alpha-blended over live view (the composition
  reference's 10-100% levels prove it). Needs a Nikon-like place for the
  setting: a second value row would break "one Framing grid row"; the natural
  spot is a Custom DISP-like page or the composition reference's Opacity
  list. Store it in the upper bits of GRIDDEV.CFG (values >= 16 are free).
- **Fn preview.** Reuse the composition reference's f2 action pattern
  (`z72_f2_action`, toggle / show while held) to force `wanted` on or to cycle
  guides; f2 roles are active only while the native assignment is None.
- **EVF.** Needs the EVF GUI target id and its 1280 x 960 layer geometry on
  the Z 7II (the original Z7 found the EVF record by its descriptor and size).
  Until then guides are LCD only.
- **Headroom / lead room.** Straight horizontal bands near the top third and
  side margins: expressible as more guide assets (a few line segments), or as
  hardware lines if they are evenly spaced. Subject-aware lead room needs AF
  coordinates (issue #7 later part) and must not change AF or capture.
- **Leading lines / vanishing point.** A movable point with rays to the
  corners (or a fan of lines) is a path rebuilt from an AF-point position;
  same renderer, a per-position cache key instead of a fixed table.
- **Rotation.** The four spiral mirrors cover rotation for a landscape frame;
  portrait orientation would swap axes (`lcd_orientation.h` has the rotate
  helper used by the portrait display) and rebuild the 3:2 assets as 2:3.
