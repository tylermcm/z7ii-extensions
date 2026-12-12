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
`0x1209B...` (`tools/` script in the private build folder:
`vgtable.py`). The entries the guides use:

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

Framing grid display (d13, stock d12) keeps one row with more values. Straight
grids use Nikon's hardware grid (LCD and EVF), the others are OpenVG strokes
(LCD only). Custom DISP pages offer the straight grids (their stored grid
field has 3 bits); a page set to Follow shows the d13 guide.

See section 3 (added with stage 2/3 commits) for the list and storage.
