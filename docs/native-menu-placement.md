# Native menu placement - independent owner fork

Based on JKWTCN v0.33.0 (3fa532f), MIT. This is independent work, not an
upstream release. Firmware, images, binaries and private evidence are excluded.

## Stage 1: mechanism

`extensions/sdk/menu/menu_placement.c` owns the single policy table. Each root
feature maps to a destination host, stock label anchor and explicit order. Zero
means before stock; `Z72_ANCHOR_END` means after stock. Several anchored blocks
can share a menu. A missing or duplicate anchor keeps the original upstream
host and slot. Source row IDs and registry label allocation stay unchanged.
Native header/map/layout guards remain separate from placement-label matching.

All four hosts copy stock rows/maps intact and bind each added row at its resolved
index. Both legacy refresh entry points resolve the actual destination. Direct
status-cell updates also resolve their parent, covering prepare-style toggles
moved between menus. The original group enum remains the fallback definition.

Checks (2026-12-11): 7 compiled ARM/Unicorn tests pass: original positions/IDs,
multiple blocks/order, cross-host missing and duplicate anchors, unavailable
Custom host, stock row/map preservation, binding/refresh/direct-cell routing.
Synthetic metadata only, no firmware instructions in tests. Run
`python tests/test_menu_placement.py` with clang/lld and Unicorn, or set `Z72_ZIG`.
Upstream `cargo test --locked --offline --manifest-path tools/build-master/Cargo.toml`:
3 passed; 1 firmware-dependent integration test skipped. Full LLVM 20.1.2 module
build passed. Assisted QEMU r5 host accepted stage1.BIN (LOADED 11, module 0),
Setup navigation and Custom DISP submenu opened. These are GUI/module checks;
they do not establish physical boot, installation, capture or recovery.

Private evidence root:
`.private/builds/20261211-z7ii-placement/`.
Stage 1: `stage1-emulator/evidence.json`, `key-09-ok.png` and build module.
Graphify refreshed locally; graph ignored (two existing parser warnings).

## Stage 2: Custom Settings hosts and C 1.70 evidence

All groups share one 61-row native list. Logical a/d/f hosts insert after
stock absolute rows 11/32/51, respectively; stock b/c/e/g stay intact. Added
rows have unique original module IDs, native flags 0x1801/0x1809 and Nikon's
existing row layout. Wrapped enter/paint callbacks set the group title and code
image for those IDs; stock callbacks run first. This avoids reusing a stock
control ID and leaving its pressed colors behind.

C 1.70 bindings independently found in the locally verified master image:

| Binding | Address / evidence |
| --- | --- |
| Shared header | RAM 0xB1850564; initialized descriptor at ROM 0x123EA4F8, kind 0x1200, visible/count 0x8003D |
| Rows / maps | ROM 0x116E0130 / 0x1171E4E8; 61 records of seven words |
| Shared page | RAM 0xB2BBAD00, kind 2, ID 0x157; initializer at 0x12453A80 contains the header pointer at +40 |
| Native callbacks | 0x10968954; enter 0x106BDBE9, paint 0x106BE119 |
| Group-title helper | 0x106BDA8A; enter calls it after mapping a selected control ID to a group. Added IDs supply group 0/3/5 explicitly |
| a12 | row 11, label 0x52C, ID 0x1CC1, Manual focus ring in AF mode |
| d14 | row 32, label 0x708, ID 0x1CCD, View all in continuous mode |
| f12 | row 51, label 0x7F9, ID 0x1E89, Assign MB-N11 buttons |
| Stock label/code/group table | 0x1093B580: triples start (0x21E,0x73D,0x287); d14 is (0x708,0x151B,0x28A) |
| Image atlas | 0x110595DC; 20-byte resource descriptors; 36x36, 8-bit grayscale PNG masks |
| Code widget | paint calls 0x1063466C(pool,row,3), then image setter 0x106361CC; color resolver 0x106CE8BE |

The next free codes are **a13, d15, f13**. Native images a13/*a13 are
0x749/0x78B, a14/*a14 0xB2E/0xB2F; f13..f20 0x773..0x77A and
0x7B5..0x7BC. Native d14/*d14 is 0x151B/0x151C. There are no native d15+
or a15+ images: the complete 5,604-resource atlas was inspected privately.
Those missing codes are composed **at runtime** from Nikon's existing a/d
letter mask and f10..f20 digit masks (including raised-star variants), then
encoded as grayscale PNGs. No Nikon image pixels or compressed data are in
source. Supported ranges: a13-a29, d15-d29, f13-f20. These composed codes are
explicitly distinct from unused complete Nikon images. Existing feature icon
IDs bind after the reserved 60 code images, consistently with atlas installation.

All native table/page/callback guards must match before a Custom host is
available. If unavailable, the planner keeps each row's upstream host/slot.
Ten fast compiled ARM tests pass, including shared a/d/f index accounting and
bounded PNG stored/fixed/dynamic deflate, CRC/truncation/size rejection. Private
native-mask-audit.json confirms all 26 source masks decode pixel-identically to
Pillow. Full LLVM module stage2.BIN builds. This stage defines hosts; no feature
has moved yet. Native rendering is checked with the next stage's moved rows.

Known scope: My Menu, Recent settings and Nikon's Reset custom settings are not
extended by this placement mechanism. Existing per-feature persistence remains.
The changed-setting star follows On/Off defaults for toggle rows (Auto rotate
info defaults On); richer submenu state is not a full Nikon reset-state audit.

## Stage 3: first four moves

Policy-only changes: Pixel shift shooting after Photo label 0x673 (Focus shift),
Silent shutter sound after Setup 0x517 (Beep options), Trap focus after the last
a item (a13 on this model), Battery percentage display after Setup 0x3FE
(Battery info). Their plugin group declarations, row IDs and label blocks stay
unchanged. Full stage3.BIN builds with LLVM 20.1.2 and loads through r5 (11/0).
Private proof-01/inventory.json records all installed rows, including Trap focus
at Custom index 12, ID 0x3324, native flags 0x1801.

Initial native-GUI captures: proof-01/pixel-shift-after-focus-shift.png and
pixel-shift-submenu.png; shutter-sound-after-beep.png and
shutter-sound-submenu.png. That run timed out at IRQ vector 0x10100008 after
returning from the sound submenu; it is not a complete navigation pass. Separate
captures continue for Custom Settings and Battery info. The initial driver also
assumed one row per arrow; native disabled rows are skipped, so it now reads the
actual focused index after each key. This is an emulator driver correction,
not a source-menu workaround or a cursor write.

## Stage 4: native screenshots

The native Custom Settings list is reachable. Fresh assisted runs both pass:
`proof-trap-02/` has trap-focus-a13.png, trap-focus-submenu.png and
trap-focus-return.png; `proof-battery-02/` has battery-after-battery-info.png,
battery-submenu.png and battery-return.png. The first shows Nikon's a13 code
in group-a red and the new row among native a/b rows; the second shows Battery
info immediately above Battery percentage display. Both submenus open and return
with native keys. MENU from Trap focus returns to the Custom Settings overview,
consistent with the shared borrowed child slot. The list's header text in the
Trap capture is the firmware label 0 (Unable to start live view / Please wait),
under investigation against a stage-1 unmodified-list baseline; no claim of
complete header/return parity yet. The stock a12 row is disabled by the assisted
fixture and omitted from the visible active-row list, but is preserved in the
installed header's stock rows (see inventory.json).

## Stage 5 batch 1: corrected Nikon positions

Uses the refreshed owner-supplied proposal/nikon-positions survey: Custom
wide-area AF follows Photo AF-area mode (0x22A); Auto rotate info follows Setup
Limit monitor mode selection (0x724); FTP upload, Browser gallery and Wi-Fi
settings follow Connect to PC (0x75B), in that order. Filtered playback criteria
follows Dual-format recording PB slot (0x7B9); video bitrate follows Movie
quality (0x3E1). All are table-only changes, full batch1.BIN build passed.
Capture job batch1-01 records each moved row and the complete installed inventory.

## Stage 5 batch 2: appended Custom Settings

Trap focus a13 is followed by Reacquire after occlusion a14. New d items:
d15 Pre-capture, d16 Photo shooting highlights, d17 Composition reference,
d18 Custom photo DISP pages, d19 Virtual horizon style. Double-press ISO shortcut
is f13. All stock codes stay unchanged. This deliberately follows the requested
append-only Custom hosts, rather than renumbering existing d items mid-group.

The unchanged-list baseline custom-baseline/key-17-down.png proved its header
renders correctly. Initial page-callback wrapping alone did not fix new IDs:
C 1.70's dedicated arrow handlers also perform control-ID group lookup and write
a relative group cursor (0x1061AB78). The host now uses native movement
(0x1063AC68), handles group/cursor bookkeeping for new IDs explicitly, and leaves
stock selection bookkeeping native. Copied stock maps redirect only the two arrow
handlers; other event records remain unchanged. This avoids native's unknown
(group 7) cursor write. Added IDs remain unique and unchanged.

Child root Back maps are copied privately and only generic leave events redirect
to the native Custom list (page 0x157). Internal submenu callbacks are preserved.
Eleven compiled ARM tests pass, including the Back-map isolation/idempotence
check. batch2c.BIN builds; batch2c-01 is the native rendering/return verification.
The earlier batch2-01 captures demonstrate code images, but still have the old
header defect and should not be used as final approval images.

Batch 1 capture batch1-01 completed successfully with every moved ordinary-menu
row, the network block in order, and Beep options / Silent shutter sound together.

## Stage 6 (Claude hand-over): stock anchor dump

The stock C 1.70 row tables were read in the emulator (ROM tables, English
label text from the running label resource). Private evidence:
`claude-01/anchor-dump/stock-rows.json` and `stock-rows.md`.

Counts match the hosts' guards: Setup 42, Photo 36, Movie 29, Playback 11,
Custom 61. The Setup list has **no Voice memo options row**; the four rows
added since the base guide are Finder display size (photo Lv) (row 9, after
Viewfinder color balance), Save zoom position (PZ lenses) (16, after Save
focus position), USB (32) and Wireless remote (ML-L7) options (33), both after
Wireless transmitter (WT-7). That explains 42 rather than 43.

Custom groups in the shared list: a1-a12 rows 0-11, b 12-15, c 16-18,
d1-d14 rows 19-32, e 33-39, f1-f12 rows 40-51 (f12 = Assign MB-N11 buttons,
confirmed), g1-g9 rows 52-60 (g7 Highlight display, g8 Red REC frame
indicator, g9 Assign MB-N11 buttons, confirmed). f and g repeat five labels
(0x709, 0x219, 0x2af, 0x841, 0x7f9), so Custom-host anchors are now searched
only inside their own group; a duplicate or missing label still falls back.

Every anchor is unique in its host and resolves where intended:

| Anchor | Host | Stock row | Label |
| --- | --- | --- | --- |
| 0x724 | Setup | 11 | Limit monitor mode selection |
| 0x517 | Setup | 22 | Beep options |
| 0x75b | Setup | 30 | Connect to PC (before WT-7) |
| 0x3fe | Setup | 35 | Battery info |
| 0x22a | Photo | 27 | AF-area mode |
| 0x673 | Photo | 34 | Focus shift shooting |
| 0x3e1 | Movie | 5 | Movie quality |
| 0x5f9 | Movie | 6 | Movie file type |
| 0x7b9 | Playback | 3 | Dual-format recording PB slot |
| 0x178 | Playback | 7 | Rotate tall |
| 0x26c | Custom d | 20 | d2 Max. continuous release |
| 0x707 | Custom d | 30 | d12 Framing grid display |

Native code images by item (from the C 1.70 paint routine): a1-a13
0x73d-0x749 (changed 0x77f-0x78b); d1-d10 0x755-0x75e (changed 0x797-0x7a0);
d11-d13 0xecc-0xece (changed 0xed0-0xed2); d14 0x151b (0x151c). The code
widget is slot 3 of a row; its current image ID is at widget+8.

## Stage 7: Nikon-style mid-group insertion in Custom Settings

Owner decision: insert where Nikon has a slot and renumber the following
items, as C 1.60 did for d10/d11. Policy: Pre-capture after label 0x26c (d2
Max. continuous release) becomes **d3**; Virtual horizon style after 0x707
(stock d12 Framing grid display) becomes **d14**. Items without a Nikon slot
append: a13 Trap focus, a14 Reacquire after occlusion; d17 Photo shooting
highlights, d18 Composition reference, d19 Custom photo DISP pages; f13
Double-press ISO shortcut.

Resulting d group: d1 CL mode shooting speed, d2 Max. continuous release,
**d3 Pre-capture**, d4 Sync. release mode options ... d12 Image frame, d13
Framing grid display, **d14 Virtual horizon style**, d15 Focus peaking, d16
View all in continuous mode, d17-d19 appended.

Mechanism: `z72_placement_code()` numbers an added row from its stock slot
plus added rows above it; `z72_placement_stock_code()` gives a stock row's
displayed number. After Nikon's own Custom paint, the host reads each
renumbered stock row's code widget image (widget+8), recognises the native
plain/changed image for its stock number and sets the image for its new
number with the same changed state (unrecognised images are left alone). New
numbers use native images through d14 and the runtime-composed d15+ images.
Before publishing, the host requires every needed image, otherwise the
upstream layout is kept. The Custom DISP grid choice "Follow d12" (and its
"D12" value text) now names the displayed code of the grid item (d13).

What references item codes: nothing in the module addresses Custom rows by
code or absolute index other than the host itself; f2 uses its own pages;
cursor bookkeeping is by control ID and relative offset from the group's
first ID (native 0x106bdc1a), which stays valid. Nikon's own Reset custom
settings resets the stock settings only and does not depend on codes. Known
limits: Nikon's stock submenu headers draw their code from firmware data, so
e.g. the Focus peaking page header still says d13 while the list shows d15;
My Menu / Recent settings were not audited.

The header group letter vanished after an added row because the host retitled
the header on every paint; it now retitles only on a group change, with the
native letter refresh, like Nikon's arrow handlers.

## Stage 8: Exposure graph and Focal length display inside Custom DISP pages

Completes the hand-over WIP (2595e5a, kept). Nikon offers the histogram only
as an indicator inside its custom shooting displays (Z8 d19/d20), and no body
has a focal-length item, so neither keeps a standalone row. Both are now
rows of the Custom photo DISP pages list (d19), after Display 1-5 (Nikon
names: Display 1-4 customizable, Display 5 the information display):
Exposure graph (Histogram / Waveform, global) and Focal length display (On /
Off, global master; each Display page keeps its own Focal length and
Histogram switches). Placement host `DISP` is table-led like the others; the
DISP list binds the rows only if at most two are placed there, otherwise the
list keeps its six stock rows.

Nested pages open on the same borrowed slot from the DISP list. Their leave
events (all four, as the DISP list's own sub-pages bind them) return one
level to the DISP list with the cursor on the row that opened them
(`z72_menu_patch_nested_back`). The Custom-list children keep the original
rule (only native leave events). Changed-star predicates: Custom DISP pages
compares all its saved words with defaults; Virtual horizon style is changed
when not Type C.

## Stage 9: emulator verification and final build (2026-12-11)

Final module (b751f6a), LLVM 20.1.2 via Zig 0.15.2, reproducible (rebuilt
byte-identical): `claude-01/Z72APP.BIN`, 665,216 bytes, SHA-256
09ace0b3507142580acac07750e1d5909711e308fe3dda1e6bb9a6d355402e95.
Assisted r5 host accepts it (LOADED 11, module 0) in every run.

Evidence under `claude-01/final/` (contact sheets `sheet-1..4`):
- `ordinary/`: every moved Setup/Photo/Movie/Playback row beside its anchor
  plus the full installed inventory; Setup has no standalone Exposure graph,
  Focal length, Virtual horizon, DISP or ISO rows (recorded checks pass).
- `custom-list/`: a13/a14, d1-d19 (inserted d3/d14, renumbered stock
  d4-d16, appended d17-d19), e1, f12/f13 with their code images
  (`code-images.json` holds every visible widget image ID).
- `rt-*`: one submenu round trip per emulator run. Back (left) returns to
  the list on the same row for inserted d3/d14 and stock d15, and to the DISP
  list on the same row for Exposure graph / Focal length display. MENU from
  any Custom submenu, stock Focus peaking included, goes to the Custom
  overview, so that is native behaviour.

Fast checks: 13 compiled ARM placement tests pass (2 new: mid-group
renumbering with native images and group-scoped anchors; anchor outside its
group falls back). Upstream cargo tests: 3 passed, 1 fixture test ignored.

Not established by the emulator: physical camera behaviour, timing, saving.
The driver screenshots right after the menu task handles a key, so some
frames show a list mid-redraw (a truncated or code-less row, a missing
value); these move between runs and builds and are not treated as
defects. In both this build and the earlier batch2c build, continuing to
navigate the Custom list after a submenu round trip sometimes stops the
menu task from coming back for the next key (driver timeout); a stock
Playback round trip did not. Not resolved; needs the camera. Known gaps:
stock submenu headers keep firmware codes (Focus peaking page says d13);
module submenu headers show no code; My Menu / Recent settings unaudited;
the header group letter can be hidden after the cursor arrives at an added
row within the same group in some captures (title helper interaction, see
stage 7).

## Stage 10: header codes, group letter, rename, freeze check (2026-12-11)

Group letter (703e73d). Nikon's group lookup (0x106bda18, table 0x10957a0c)
only knows stock control IDs; an added row's ID returns group 7, and the
title helper then blanks the header (or shows an unrelated string). The
key paths (native enter, up/down at 0x106c1289/0x106c1307) were already
correct in a 144-key walk on b751f6a, so the loss came from the stage 7/9
retitle in paint/selection and from touch. Now: the host retitles only when
the shown group differs from the stored byte (0xb1825058), in navigation
and in a new touch handler (event 0x2cc; stock rows still go to Nikon's
0x106cab1a). Added rows report their host group. Paint and selection no
longer retitle.

Page codes (55da562). Nikon's Custom child pages take their code from a
code image in their ROM title layout (header word 2, entries of 8 words up
to a {..,1,1} terminator); Focus peaking's names 0xece (d13). At startup
the host copies each Custom title layout that holds a renumbered item's
image into RAM and swaps only that image, matching the list (d4-d16 and
deeper pages of those items). Module child pages opened from a Custom row
get Nikon's code entry appended (same position, size, group color, ID
0x7dc) and their title text moved to Nikon's offset; the layout is rebuilt
from the module's own on each open, so widget indices do not change.
Verified in the emulator: Sync. release mode options d4, Framing grid d13
(unchanged), Focus peaking d15, View all d16; a13 Trap focus, a14 Reacquire,
d3 Pre-capture, d14 Virtual horizon type, d17 highlights, d18 Composition
reference, d19 Custom photo DISP pages, f13 Double-press ISO shortcut. Not
decorated: pages below a module's first page (e.g. Pre-capture time, the
Composition opacity list) keep their Setup-style titles; My Menu rows keep
native codes.

Composition reference regression (55da562). Its row maps have 17 events,
and the child Back patch demanded 0x31a as the 16th, so since stage 5 it
refused to open from Custom (b751f6a too; reproduced). The patch now finds
the terminator up to four entries later.

Rename (3ae8897). "Virtual horizon style" is now Nikon's "Virtual horizon
type" (水平仪类型 / 水平儀類型), shorter than before in every language.

Freeze. Two separate things:
- Display stops updating while keys still work (f12->f13 list capture):
  the emulator GPU model parses each upload separately; a command split
  across uploads is "malformed", the parse aborts with a path still open,
  and every later path is rejected. Emulator limitation, not module code.
- Menu task stops returning to the driver: reproduced on unmodified
  upstream 3fa532f (Focus peaking, MENU, then one step in the tab column:
  guest idle at 0x10107094), and on this build with MENU back. With Back
  (left), six round trips in one run (Pre-capture, Virtual horizon type,
  Focus peaking, Trap focus, DISP pages, Flash sync speed), each followed by
  3 down + 3 up, all respond with the right group letter. Earlier
  claude-01 stalls happened in builds that retitled from paint; that path is
  gone. Not ours as far as the emulator can show; the camera remains the
  test.

Fast checks: 16 compiled ARM placement tests pass (3 new: title code entry,
title copy terminator, 17-event Back patch). Upstream cargo: 3 passed, 1
ignored. Evidence: `claude-02/`.

## Stage 11: upstream v0.34.0 merge (2026-12-12)

Merged JKWTCN v0.34.0 (ff115cf; v0.33.1, v0.33.2, v0.34.0) into this fork.
Owner decision: the two features merged from our pull requests, Starlight view
and Screen capture, are taken exactly as JKWTCN edited them (Starlight in the
Photo Shooting Menu with the on-demand shared hook; Screen capture as an f2
single-button role plus Setup > Screen capture format, SHOTFMT/SHOTKEY.CFG).
The placement table may only move a row within the menu he chose, and only
where our rule clearly applies.

| New row | Placement | Why |
| --- | --- | --- |
| Enhanced face detection | Photo, after AF-area mode (0x22A), order 1: below Custom wide-area AF, above Vibration reduction | Nikon puts AF subject detection options right after AF-area mode in the Photo Shooting Menu (Z 8/Z 9) |
| Starlight view | No entry: upstream Photo slot, after Silent photography | Nikon has it only as a Custom d item (after Apply settings to live view on the Z 8/Z 9); there is no Nikon Photo-menu spot, so his position stays |
| Screen capture (format) | Setup, after Save/load menu settings (0x795) | No Nikon equivalent. The neighboring card-file utility row, instead of the module block at the top of Setup |

The f2 Screen capture role lives on Nikon's own f2 pages (upstream f2 code);
Reset custom settings clears it through its f2 action (target/save), like the
other f2 roles. Setup and Photo items are not part of Reset custom settings.
Custom d codes are unchanged (d13 Framing grid display, d14 Virtual horizon
type, d19 Custom photo DISP pages).

Merge conflicts: custom_disp (upstream page memory DISPPAGE.CFG, photo-LCD
property gate, idle hooks and Silent photography icon kept together with our
no-master-switch cycle, stock Displays and reset hook; page saves follow the
custom-cycle test, not the retired master bit) and the README tables (upstream
rows plus our "Virtual horizon type" label). Our settings files already use
Z72_EXTENSION_SETTINGS, so they follow his FAT32 Z72EXT/ folder helper.

Emulator note: since v0.33.2 the settings-folder probe asks the card file
service (0x105BEDC5) about "?:\EXTENSIONS"; the assisted r5 host has no such
service and module start never completes (upstream v0.33.2 and v0.34.0 release
modules too; v0.33.1 loads). The private capture driver adds an entry shim
for that call (exFAT answer). Camera behavior is unaffected.

Checks: LLVM 20.1.2 via Zig 0.15.2, reproducible (rebuilt byte-identical),
inline hook check passed. Z72APP.BIN 746,728 bytes, SHA-256
95f3d2a50d3679ac4b7318522300dc8fa1f536fd51ad569eafafac742f40e971; Z72SLV.BIN
114,456 bytes, SHA-256 8c055c961f77787b1896abf881514c9ee342f521e6ce77045d26c42c3db284a7
(byte-identical to the v0.34.0 release slave). Compiled ARM tests: 12 framing
guides, 16 placement (fixture keeps the v0.33.0 registry and gives the new
features later IDs), 16 native options (DISPPAGE.CFG calls stubbed). Upstream
cargo: 3 passed, 1 fixture test ignored. Emulator (assisted r5 host, LOADED
11 / module 0 with the shim): Photo rows and Enhanced face detection round
trip, Starlight view round trip, Setup Screen capture page (JPEG/BMP/Save) and
return, full Custom list with unchanged codes, d13 (13 values), Custom DISP
grid list (Follow d13). Opening f2 Custom controls faults in the emulator
(PC 0x1010000C) for this build, the upstream v0.34.0 release module and the
pre-merge native-options build alike, so the f2 Screen capture role is not
shown there. Evidence: `.private/builds/20261212-z7ii-v034-01/` (sheets 1-3).

## Upstream v0.44.0 merge (2026-12-26)

- `custom_evf` (Custom viewfinder shooting display) joins the d group right after
  the monitor row, as on the Z 8 and Z 9; `control_panel_battery` follows Battery
  percentage display. Other rows new in upstream keep upstream's menu and slot.
- A feature can hide its row for a whole boot (`.visible`). Hidden rows take no
  place, no d number and no label shift.
- My Menu offers only rows whose resolved host is Photo, Movie, Playback or Setup.
  A favorite reopens a stock page by its row there; that path has not been verified
  for the shared Custom Settings list, so those rows are left out rather than
  guessed.
- Checked with the compiled ARM tests in `tests/test_menu_placement.py`. Not yet
  camera-tested.

## Upstream v0.46.0 merge (2026-12-28)

- Upstream now edits every DISP page in one editor with a preview, for photo and
  movie and for both displays. The separate rows for virtual horizon, exposure
  graph, focal length, battery percentage and exposure compensation are gone, and
  so are this fork's own DISP pages.
- The d group is: d3 Pre-capture, d13 Framing grid display, d16 Photo highlights,
  d17 Composition reference, **d18 Custom photo DISP** and **d19 Custom movie DISP**.
- Kept on top of the new editor: 6x6 per page, the real code of the row that a page
  follows (D13), the asterisk for a changed display, and Reset custom settings.
- Custom pages starts switched off on all displays. A record of the former fork with
  its default pages also counts as Nikon's own screens; changed pages are kept.
- Checked with the compiled ARM tests in `tests/`. Not yet camera-tested.

## Upstream v0.47.0 merge (2026-12-29)

- Upstream moved nine Setup Menu switches into one page, Operation improvements. In
  this fork the page is the first Setup Menu row and holds six of them: Keep playback on
  LCD, Keep menus on LCD, Keep EVF on, Elegant animation, Auto apply release mode and
  Burst playback. Double-press ISO shortcut (f13), Auto rotate info and Control panel
  battery % keep their own rows and are left out of the page, so each switch appears
  once. Their old My Menu favorites are therefore not replaced by the page.
- New rows stay where upstream put them: 1080P25P Internal N-Log after Movie file type,
  Recording count-up timer and the movie AF rows at the end of the Movie Shooting Menu,
  Developer mode at the end of the Setup Menu.
- Some photo AF rows now have a second row in the Movie Shooting Menu. The photo row
  keeps its place; Reacquire after occlusion is a14 for photos.
- The codes in Custom Settings are unchanged.
- Upstream's new menu pictures leave 15 free places in the image table. The codes d15 to
  d19 use up to 10 of them and value pictures the other 5 (10 before). A value without a
  place shows its short text. The 32 of the N-Log page has no text, so it always keeps
  one of these places.
- With too few places for all codes, the extension rows now go back to upstream's places
  instead of stopping the module.
- Checked with the compiled ARM tests in `tests/` and in the emulator. Not yet
  camera-tested.

## Upstream v0.48.0 merge (2026-12-30)

- New rows stay where upstream put them, all in the Photo Shooting Menu: Electronic
  shutter H+ boost right after Silent photography, Digital teleconverter after Viewfinder
  area, AF-C tracking optimization after Enhanced animal detection. The codes in Custom
  Settings are unchanged.
- The teleconverter is now part of upstream. Reset custom settings also clears its three
  functions from the f2 buttons.
- One difference to upstream in `custom_wide_af/geometry.c`: a focus point that waits for a
  new wide area is dropped when the factor changes. Upstream keeps it.
- The image table is now full. Upstream's pictures use 73 of the 79 extra places. d15 to
  d19 take one place each and the 32 of the N-Log page takes the last one.
- All other composed values (SW1, 0.3s, 10%, 6X6, FIRE and so on) therefore show their
  short text.
- Each of d15 to d19 has one picture, with or without the asterisk. It keeps the one that
  is shown first, so the asterisk can be out of date until the next start.
- The title of Nikon's d15 page no longer takes that picture at start-up. It follows the
  one in the list, so d15 gets its asterisk too.
- Hold: AF area + AF-ON is not in upstream. It needs no picture, but one more function in the
  f2 table of `f2_menu.c`: 18 are used, 19 fit. With too little room the module does not
  start, so `tests/test_f2_actions.py` counts them.
- During a hold the wide areas keep the crop of the teleconverter (`custom_wide_af/presets.c`).
- One more upstream picture takes the place of the 32. With two more, the extension rows
  go back to upstream's places.
- Checked with the tests in `tests/` and `extensions/tests/` and in the emulator. Not yet
  camera-tested.

## Upstream v0.49.0 merge (2027-01-01)

- New rows stay where upstream put them and take no code: C-series bursts and Auto subject
  detection in the Photo Shooting Menu (the second one in the Movie Shooting Menu too),
  Feature modules at the end of the Setup Menu.
- The codes in Custom Settings are unchanged while every feature is on. A feature that is
  switched off in Feature modules has no row and no code, and the codes after it close up.
- Reset custom settings leaves switched-off features alone. With f2 controls off, the
  extension functions of the f2 buttons are kept too.
- `custom_reset` has no switch of its own. It is a service in
  `extensions/tools/module_registry.py` and runs while one of the features in its list is
  on. A feature with a `reset_custom` has to be in that list.
- The framing guides belong to the framing grid and follow the switch of Custom DISP and
  overlays.
- The limit of the image table is now 5701 entries, 97 more than Nikon's 5604. On a camera
  5733 entries froze when the AF-area mode was changed in the live view i menu, and 5701
  ran. The pictures themselves made no difference. The cause is not known.
- With every feature on, upstream's pictures take 80 of the 97 places. d15 to d19 take ten,
  plain and with the asterisk, so the asterisk is always up to date again. Seven places are
  left for composed values (SW1, 0.3s, 10%, 6X6, FIRE, the 32 of the N-Log page and so on).
  There are 31 of them. Once the seven places are used, a new value shows its short text
  until power-off.
- Four more upstream pictures fit without a loss for codes or asterisks. Above 92 the
  extension rows go back to upstream's places.
- `custom_wide_af/geometry.c` still differs from upstream: a focus point that waits for a
  new wide area is dropped when the factor changes.
- The Auto capture help is the fork's own text, because upstream's has less in it. All eight
  rows keep their help.
- A Custom DISP page with its own grid shows no guide, also during a capture. The guides use
  upstream's new page check for it.
- Hold: AF area + AF-ON is still not in upstream. It uses no picture, and the f2 table still
  has 18 of 19 functions. It belongs to f2 controls in Feature modules. That switch now also
  starts the shared `photo_release` service, because the hold needs its AF-ON.
- The log of playback calls reaches Open Gate through `services.h`, so both can be switched
  off. Without Open Gate the log says `cache_hooks=0`.
- Checked with the tests in `tests/` and `extensions/tests/` and in the emulator. Not yet
  camera-tested.
