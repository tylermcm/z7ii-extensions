# Native menu options from the original Z7 line - Z 7II port

Independent owner fork, C 1.70. Source: the owner's original-Z7 WonderLantern
line (`notes/NATIVE_MENU_PLACEMENT.md` on its `main`, f2 roles research and the
unbuilt WIP branch `claude/f2-af-area-roles-wip` f869ce3). Both projects are the
owner's own MIT code; no Z7 address is reused here, every Z 7II binding below
was found in this repository or in the locally verified C 1.70 image.

## Step 1: gap survey (2026-12-11, base `native-placement` 505c672)

| # | Z7 decision | Z 7II before this port | Gap |
| --- | --- | --- | --- |
| 1 | Shooting information: our eight items as a check list inside each Display | Done. `custom_disp/menu.c` view INFORMATION: Display N > Shooting info opens eight rows (Shutter speed, Aperture, ISO, Shooting mode, Release mode, Focus information, Other information, Focal length display), one bit each in the page word (`DISP_DETAILS`). | Look only: rows open an On/Off page instead of Nikon check boxes. Kept (the On/Off page is the Z 7II's camera-tested pattern; no C 1.70 check-box value IDs are known). |
| 2 | Nikon names: Display 1-4, Display 5 = information display | English done (stage 8). Simplified/Traditional Chinese still Standard/Minimal/Composition/Exposure/Information page. | Chinese names. |
| 3 | No Custom-pages master switch; Displays 1-4 default to the stock screens | Row 0 "Custom pages" is a master switch (default on); Displays default to upstream presets (Standard, Minimal, Composition, Exposure), Display 5 excluded by default. | Remove the switch; stock defaults drawn by Nikon. |
| 4 | No separate Reset preset; Nikon's Reset custom settings resets our items | Each Display has a "Reset preset" row (editor row 6). Nikon's Reset custom settings resets stock settings only (stage 2 "Known scope"). | Hook Nikon's Yes; remove Reset preset. |
| 5 | Virtual horizon type: Type A = WonderLantern/Z8 look, Type B = camera's own | Row "Virtual horizon style" (d14) with Type A (centre two-axis, Z50II/Z8 look), Type B (edge scales, upstream), Type C (camera's own, default). | Row name only (Nikon's Z8 name is "Virtual horizon type"). Type A already is the Z8 look. Three values stay: renaming the stock horizon to Type B would remove upstream's edge-scale Type B. |
| 6 | Shutter sound: own Setup row after Beep options, Volume and Type inside, Nikon's beep page untouched | Row "Silent shutter sound" already after Beep options (stage 3), Nikon's beep page untouched; inside: Custom shutter sound (file), Continuous release, Volume, Preview. | Names: row "Shutter sound", file row "Type". |
| 7 | AF-area buttons as f2 roles "AF-area mode" and "AF-area mode + AF-ON" | "AF-area mode" role already inside Nikon's f2 Custom controls for all eight buttons (`af_area_shortcut`, camera-verified upstream 2026-11-13). No "+ AF-ON" role. | "+ AF-ON" role. |

Other Z7 native-look items:

| Item | Z 7II |
| --- | --- |
| Changed-setting "*" | Done natively: Nikon's raised-star code images (stage 2, `custom_menu.c` paint, `changed()` predicates). Better than the Z7's text "*". |
| Pressed look | Done: unique module control IDs (stage 2), so Nikon's pressed colors never land on a stock row. |
| Picture Control / color menu options | The Z7 line has no color menu item: its color work (`color_tint.h`, `color_style_preset.h`, `color_probe_preset.h`, `lcd_color_*_checkpoint.c`) is experimental builds with fixed recipes and no menu, itself derived from this repository's Flexible Color. The Z 7II already has the full Flexible Color Picture Control menu and NP3 catalog (`flexible_color/`). Nothing to port. |
| Z7 d15 Histogram size, d16 Battery percentage | Not ported: the Z 7II has Exposure graph (Histogram/Waveform) inside Custom DISP pages and Battery percentage display in Setup after Battery info, Nikon's own place. |

### Z 7II evidence for the Reset custom settings hook (item 4)

Found in the verified C 1.70 image (`master.bin`, mapped at 0x10020000) and
confirmed in RAM by the assisted r5 emulator (private
`20261211-z7ii-native-options/claude-01/probe-reset-02/probe.json`):

| Binding | Value |
| --- | --- |
| Labels | 0x21A "Reset custom settings", 0x21B "Yes", 0x21C "No" |
| Custom overview header | RAM 0xB1850534 (ROM init 0x123EA4C8): kind 0x1002, rows 0x116E0018, maps 0x1171E4C0, 8 rows; row 0 = 0x21A, control 0x1DFD, OK opens page 0x156 |
| Confirmation header | RAM 0xB185054C (ROM init 0x123EA4E0): kind 0x1028, layout 0x1187C500, title 0x116DD898, rows 0x116E00F8, maps 0x1171E4E0, count 0x20002 |
| Yes / No rows | 0x116E00F8 (0x21B, control 0x1DF9), 0x116E0114 (0x21C, control 0x1DFA) |
| Yes map | 0x116E60D0, 15 events ending 0x31A; OK events 0x257 and 0x27D call 0x106C690B (Yes) |
| No map | 0x116E61C0; 0x257/0x27D call 0x106C6961 |

The confirmation header sits directly before the shared Custom list header
(0xB1850564) in the same initialized block that `custom_menu.c` already guards.

## Step 2: implementation (order 4, 2, 3, 1, 5, 6, 7)

| # | Result | What changed |
| --- | --- | --- |
| 4 | Done | New feature `custom_reset` (`plugins/custom_reset/reset.c`, registered last). `prepare_hooks` checks the confirmation header, both map pointers and that the Yes map's 0x257/0x27D events call 0x106C690B; otherwise Nikon's reset stays untouched and the module still loads. `install_hooks` points the header's map word at a copy whose Yes OK events call a module wrapper: it clears module f2 roles (every `z72_f2_action` target on its own buttons, as Nikon returns f2 to defaults), runs each feature's new `reset_custom` hook, then calls Nikon's Yes handler with the same arguments. Hooks: Virtual horizon type -> Type C, Custom DISP pages -> defaults, Exposure graph -> Histogram, Focal length display -> On, Photo shooting highlights -> Off/248, Reacquire after occlusion -> Off, Double-press ISO shortcut -> Off, Trap focus -> its default, Pre-capture -> Off and default options (switch only while a buffer is configured), Composition reference -> default slot/opacity, no boot overlay. The Custom list repaints values and raised-star codes from the predicates. Setup/Photo-menu items (Shutter sound, Battery percentage, Pixel shift...) are not Custom Settings and are not reset. Reset preset row removed from each Display. |
| 2 | Done | Chinese Display names: 显示 1-5 / 顯示 1-5 (strings present in Nikon's own labels). |
| 3 | Done | DISP root is Display 1-5 (master switch row removed; DISP placement host now has 5 own rows, its boundary follows that count). Defaults: Display 1-4 = the camera's four live-view screens (word values that equal indicators on, simplified, histogram, horizon), Display 5 checked. A Display whose word equals its default is drawn by Nikon: native page N, native widget masks, no module overlays, no white-balance fix-up. The module owns DISP only while any word differs from default (all defaults = native cycle, module inactive). Old records with the master switch off load as defaults; with it on keep their four pages. The d19 row shows "--"; its raised-star code marks a changed Display. |
| 1 | Already done | Eight-item Shooting info inside each Display (unchanged; On/Off pages, not check boxes). |
| 5 | Done (name) | English row/page title "Virtual horizon type". Values stay Type A (Z8 look) / Type B (edge scales) / Type C (camera's own, default). Chinese title unchanged (no verified glyphs for a new name). |
| 6 | Done (names) | English "Shutter sound" row and "Type" file page; Volume, Continuous release, Preview unchanged. Row position (after Beep options) was already placed in stage 3. |
| 7 | Partly (pre-existing) / "+ AF-ON" skipped | "AF-area mode" is already an f2 role on all eight buttons. "AF-area mode + AF-ON" is not added: Z 7II module roles are active only while the native assignment is None (`f2_menu.c` `active_action`), so a role that keeps Nikon's AF-ON needs a new f2 activation path, the native AF-ON property value per button and press/release area restore, none of which this repository has evidence for; QEMU does not deliver f2 button presses. Needs research plus camera. |

Shared-code edits kept small for merging: `features.h` gains one field at the end of `struct z72_feature` (`reset_custom`); `menu_placement.c` changes only the DISP host row count (6 -> 5) and makes the DISP boundary use it. No header/renumber logic and no placement-table entry changed.

## Step 3: fast checks (2026-12-11)

Final module (code of 53b3890..f28bf2b; later commits are tests/docs only), LLVM
20.1.2 via Zig 0.15.2, rebuilt byte-identical: `claude-01/Z72APP.BIN`, 666,268
bytes, SHA-256 `97c8185d0b53d54c77d19d0f8131a7e9bd0098fc369bb69f9f2c60aa000cf20c`.
The unchanged base reproduces the placement build 09ace0b3... exactly.

- New `tests/test_native_options.py`: 7 compiled ARM/Unicorn tests pass (Yes
  wrapper order and argument pass-through, ROM map untouched, f2 roles cleared on
  their own buttons only, unknown header or changed native Yes handler keeps
  Nikon's reset, DISP defaults = camera screens, old master-off record loads as
  defaults, master-on record kept then reset, one changed Display leaves the
  others stock).
- Placement tests: 13 pass. Upstream cargo tests: 3 passed, 1 fixture test ignored.
- Assisted r5 emulator (LOADED 11, module 0 in every run), private evidence under
  `WonderLanternZ7/.private/builds/20261211-z7ii-native-options/claude-01/final/`,
  contact sheets `sheet-1-setup-horizon`, `sheet-2-custom-disp`, `sheet-3-reset`:
  - `setup/`: Shutter sound directly after Beep options, no Silent shutter sound
    row; its page lists Type, Continuous release, Volume, Preview current sound;
    Back returns to the row.
  - `horizon/`: d14 Virtual horizon type after Framing grid display; page title
    Virtual horizon type with Type A/B/C.
  - `editor/`, `info/`, `display5/`: DISP root is Display 1-5, Exposure graph,
    Focal length display (no master row); Display 1 editor has six rows (no Reset
    preset); Shooting info has the eight items; Display 5 opens its On/Off page
    and Back returns to it.
  - `reset-yes/`, `reset-no/`: the confirmation header's map points at the module
    copy, the other 13 Yes events and the No map are stock; OK on Yes stops first
    in the module wrapper, then in Nikon's 0x106C690B (same dispatcher return
    address); OK on No reaches only Nikon's 0x106C6960. After Yes, Nikon's reset
    does not return to the menu task in the emulator; the unmodified baseline
    behaves the same (`reset-baseline-01`), so that is the fixture, not the hook.
    Settings writes are refused in the emulator, so the reset values themselves
    are covered by the ARM tests, not by QEMU.
  - The first frame after opening the DISP root showed the focused row as "D";
    the next capture of the same list renders "Display 1" fully (mid-redraw frame,
    as noted in placement stage 9). One No run failed at emulator boot before the
    module loaded and was re-run.

Not established: anything on the camera. Needs the camera: Displays at default
really are Nikon's own four screens and Display 5 in the cycle, changing one
Display hands DISP to the module with the others still stock; Reset custom
settings resets the module items (and saves them) and Nikon finishes its reset;
Chinese Display names and the renamed rows render; old DISP settings files load
as described. Chinese captures were not taken (no language switch in the driver).

## Review fix: reset save failures

Reset hooks now snapshot all affected module values and f2 assignments before
any write. Every save reports success/failure. A failed reset returns failure
from the Yes callback, keeps the confirmation open for retry, and skips Nikon's
Yes handler. Attempted changes (including the failed operation) are restored in
reverse order, best-effort; a continuing card failure can also prevent rollback.
Pre-capture switch-off and Composition boot-flag cleanup wait until every save
succeeds. Unknown confirmation headers/maps still leave Nikon's reset untouched.

Compiled ARM tests cover first-write failure and retry, mid-f2 failure, a later
feature failure after a real DISP record save, continuing rollback failures,
synchronous re-entry, and exactly one native Yes call on success. These are
software checks; physical reset completion and failure-page behavior remain
camera validation items.

## Review fix: one-word DISP migration

The loader now uses the returned record length. A valid one-word master-on R2
record gets the legacy page words `[1535, 7, 5376, 10495]`; five-word master-on
records retain their explicit pages. Missing/invalid records and master-off
records use the new native defaults. Compiled ARM tests cover both supported
lengths, missing/invalid records, and preservation through edit/save/reload.

Combined review-fix validation: **32 compiled ARM tests pass** (16 placement,
16 native-options); LLVM/Zig rebuild succeeds. Private output:
`WonderLanternZ7/.private/builds/20261211-z7ii-combined-02/Z72APP.BIN`,
668,120 bytes, SHA-256 `37b2a8bfd9df7d207e8fa163460601c77c68330fc0f63e4f7209bfd79a05e2f9`.
Graphify refreshed locally (ignored; two existing parser warnings). No camera/card
or push. A continuing storage failure can prevent best-effort rollback; Nikon's
reset stays blocked and the page remains available for retry.
