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
