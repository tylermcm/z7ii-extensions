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
