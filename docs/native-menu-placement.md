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
