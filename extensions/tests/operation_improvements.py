# SPDX-License-Identifier: MIT
"""Replay the Setup submenu and C 1.70 display decisions with Unicorn 2.

Run python -B extensions/tests/operation_improvements.py eg1840_mas_01700.bin with
the module build tools on PATH. The supplied firmware is read only.
"""
import itertools
from pathlib import Path
import struct
import sys

from unicorn import Uc, UC_ARCH_ARM, UC_HOOK_CODE, UC_MODE_THUMB
from unicorn.arm_const import (UC_CPU_ARM_CORTEX_A15, UC_ARM_REG_LR, UC_ARM_REG_PC,
                               UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3, UC_ARM_REG_SP)

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from extensions import build_modules
from tools import build
from tools.build import BASE
from tools.build_slave import thumb_branch

MODULE, STOP, PAGE, SETUP = 0x20000000, 0x30010000, 0xb2bb720c, 0xb1853e64
SETUP_EVENTS, AIRPLANE = 0x1180b848, 0xb18545fc
FIRST_LABEL, MODE, EYE_SITE = 0x9e5, 0xb181b46c, 0x1069579e
OUTPUT, ACTIVE, SUSPEND = 0xb181b484, 0xb181d3a4, 0xb181a63c
FEATURE = 'z72_operation_improvements'
ISO = 'z72_iso_double_click'
ROTATION = 'z72_portrait_display'
RELEASE = 'z72_release_mode'
BURST = 'z72_burst_playback'
PANEL = 'z72_control_panel_battery'
# Switches with a row of their own: ISO in Custom Settings, the others in the Setup Menu.
OWN_ROWS = (ISO, ROTATION, PANEL)
REGS = (UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3)


def replay(firmware):
    packed, info = build_modules.build()
    image = bytearray(packed[64:64+info['image_bytes']])
    for offset in info['relocations']:
        pointer, = struct.unpack_from('<I', image, offset)
        struct.pack_into('<I', image, offset, MODULE+pointer)

    def symbol(name):
        return MODULE+info['symbols'][name]

    # Isolate the two contributing plugins in the regular menu dispatcher.
    features = list(build_modules.FEATURES)
    index = features.index(FEATURE)
    isolated = [name for name in features if name not in (FEATURE, 'z72_lcd_hold', 'z72_menu_scroll', *OWN_ROWS)]
    registry = struct.pack(f'<{len(features)}I', *(
        0x30000000 if name in isolated else symbol(name) for name in features))

    def read(address, size=4):
        return int.from_bytes(cpu.mem_read(address, size), 'little')

    def write(address, value, size=4):
        cpu.mem_write(address, value.to_bytes(size, 'little'))

    def call(address, *args):
        if isinstance(address, str):
            address = symbol(address)
        for reg, value in zip(REGS, args):
            cpu.reg_write(reg, value)
        for i, value in enumerate(args[4:]):
            write(STOP-64+4*i, value)
        cpu.reg_write(UC_ARM_REG_SP, STOP-64)
        cpu.reg_write(UC_ARM_REG_LR, STOP+1)
        cpu.emu_start(address | 1, STOP, count=20000000)  # The placement table needs the most.
        assert cpu.reg_read(UC_ARM_REG_PC) == STOP
        return cpu.reg_read(UC_ARM_REG_R0)

    def stem(address):
        return bytes(cpu.mem_read(address+1, 8)).rstrip(b'\0')

    def service(cpu, address, size, _):
        nonlocal samples, focus, read_list
        arg, value = (cpu.reg_read(reg) for reg in REGS[:2])
        result = 0
        if address in (symbol('z72_inline_call_install') & ~1, symbol('z72_inline_entry_install') & ~1):
            site, original, following, island = struct.unpack('<4I', cpu.mem_read(arg, 16))
            assert read(site) == original and read(site+4) == following and not read(island, 8)
            result = attempts.pop(0) if attempts else 1
            if result == 1:
                branch, = struct.unpack('<I', thumb_branch(site, island))
                if address == symbol('z72_inline_call_install') & ~1:
                    branch |= 0x40000000
                write(site, branch)
                write(island, 0xf000f8df)
                write(island+4, value)
                cpu.ctl_remove_cache(site-16, site+24)
                sites.add(site)
        elif address == symbol('extension_settings_select') & ~1:
            result = card.get(stem(arg), 0xffffffff)
        elif address == symbol('extension_settings_save') & ~1 and stem(arg) != b'ISO':
            if writable:
                card[stem(arg)] = value
                result = 1
        elif address == 0x103c4916:
            samples += 1
            result = eye
        elif address == 0x1057bcd4:
            assert arg == 4  # EVF blank command at the hardware boundary
        elif address == 0x1057d298:
            result = 4
        elif address in (0x1063196c, 0x10636be0, 0x106317cc):
            raise AssertionError('Unexpected display wake')
        elif address == 0x1063c2b2:
            result = PAGE
        elif address in (0x103c4968, 0x10633e3e, 0x1057b97c, 0x10752aaa):
            pass
        elif address == 0x1063c826:
            assert arg == 0x124
            result = profile
        elif address == 0x1062e59c:
            result = now
        elif address in (0x10638982, 0x1063ac0c):
            focus = value
        elif address == 0x1063a7a6:
            result = 1
        elif address == 0x10638562:
            result = 1  # Every row in the bound list is visible to the native scrollbar.
        elif address == 0x1061daae:
            result = PAGE+44*value
        elif address == symbol('extension_settings_module_drive') & ~1:
            result = drive
        elif address == symbol('extension_settings_slot_exists') & ~1:
            result = int(arg in iso_slots)
        elif address == symbol('extension_settings_read_slot') & ~1:
            assert stem(arg) == b'ISO'
            slot = read(cpu.reg_read(UC_ARM_REG_SP))
            if slot in iso_slots:
                write(value, iso_slots[slot])
                result = 1
        elif address == symbol('extension_settings_write_slot') & ~1:
            assert stem(arg) == b'ISO'
            if writable:
                slot = read(cpu.reg_read(UC_ARM_REG_SP))
                if slot:
                    iso_slots[slot] = read(value)
                else:
                    card[b'ISO'] = read(value)
                result = 1
        elif address == 0x1063c7d4:
            result = dial if arg == 0 else 0
        elif address == symbol('extension_settings_load_record') & ~1:
            if stem(arg) == b'ISO':
                if b'ISO' in card:
                    write(value, card[b'ISO'])
                    result = 1
            else:
                assert stem(arg) == b'MYMENU'
                old = ('z72_lcd_playback', ROTATION, 'z72_menu_scroll', 'z72_lcd_menus', RELEASE, PANEL)
                for i, name in enumerate(old):
                    write(value+4*i, build_modules.favorite_key(name))
                cpu.mem_write(value+4*len(old), bytes(4*(20-len(old))))
                result = 20
        elif address == symbol('z72_inline_replace_install') & ~1:
            if read(arg) == 0x1063c7d8:
                read_list = value
            result = 1
        elif address not in (0x1063bf76, 0x1063ab74, 0x10635a8a, 0x103e3714, 0x103e3768):
            return
        cpu.reg_write(UC_ARM_REG_R0, result)
        cpu.reg_write(UC_ARM_REG_PC, cpu.reg_read(UC_ARM_REG_LR))

    def boot(*results):
        nonlocal cpu, attempts, drive
        sites.clear()
        attempts = list(results)
        cpu = Uc(UC_ARCH_ARM, UC_MODE_THUMB)
        cpu.ctl_set_cpu_model(UC_CPU_ARM_CORTEX_A15)
        for start, length in [(BASE, (len(firmware)+4095) & ~4095), (MODULE, 12 << 20),
                              (0xb1800000, 32 << 20), (0x30000000, 0x20000)]:
            cpu.mem_map(start, length)
        cpu.mem_write(BASE, firmware)
        src, dst, size = struct.unpack_from('<III', firmware, 0xc018)
        cpu.mem_write(dst, firmware[src-BASE:src-BASE+size])
        cpu.mem_write(MODULE, bytes(image))
        cpu.mem_write(symbol('z72_feature_registry'), registry)  # z72_modules_register() fills it
        cpu.hook_add(UC_HOOK_CODE, service)
        drive = 0
        call(read(symbol(BURST)+12))
        drive = ord('B')
        assert call('z72_user_settings_load')
        call(read(symbol(ROTATION)+12))
        call('load_auto_apply')
        call(read(symbol(PANEL)+12))
        for name in ('z72_lcd_hold', 'z72_menu_scroll'):  # LCD hold is a module of its own
            call(read(symbol(name)+12))  # load_settings
            call(read(symbol(name)+8))  # install_hooks

    def caption(offset, lang=1):
        p = call('z72_feature_setup_label', index, lang, offset)
        end = p
        while read(end, 2):
            end += 2
        return bytes(cpu.mem_read(p, end-p)).decode('utf-16le')

    def page():
        return read(PAGE+40)

    def init():
        call(read(read(PAGE+16)), PAGE)
        return focus

    def route(row, code):
        p = read(read(page()+16)+4*row)
        while read(p) != 0x31a:
            if read(p) == code:
                return struct.unpack('<3I', cpu.mem_read(p+4, 12))
            p += 16
        raise AssertionError(hex(code))

    def bind(name, number):
        """Bind the feature's row as the placement code does. Return its list and its row."""
        i, row, events = features.index(name), rows+28*number, maps+0x400*number
        cpu.mem_write(events, bytes(cpu.mem_read(SETUP_EVENTS, 61*16)))
        setup = read(symbol(name)+104)
        assert read(setup) == 0  # Setup Menu, unless the placement table names another place
        assert not read(setup+64) or call(read(setup+64))  # visible() picks the rows of Operation improvements
        write(row+20, call(read(setup+40)))
        call('z72_feature_menu_bind_one', view, i, 0, row, events, 61, number, symbol('z72_setup_menu_open'))
        return read(view), row

    def open_row(name):
        assert call(read(read(symbol(name)+104)+36), 0, 0, 0, 0) == 0

    def event(row, code):
        action, _, destination = route(row, code)
        assert action and destination == 0x430
        slots = read(page()+22, 2)
        top = max(0, row-slots+1)
        write(PAGE+22, row-top, 2)
        write(PAGE+24, top, 2)
        return call(action, 0, 0, 0, 0)

    sites, attempts, card, iso_slots = set(), [], {}, {}
    samples = focus = profile = eye = now = read_list = dial = drive = 0
    writable, cpu = True, None
    boot()
    assert not sites
    rows, maps, view = 0x30001000, 0x30002000, 0x30004000
    write(0xb1810798, 0x4000)
    label = FIRST_LABEL+sum(call('z72_feature_label_count', i) for i in range(index))
    root, parent = bind(FEATURE, 0)
    assert (read(parent), read(parent+16), read(parent+20)) == (label, 0x1001, 0xd7)
    assert not call('panel_supported') and not call('panel_set_enabled', 1) and b'PANELBAT' not in card
    # The stock master has no r5 host. Simulate the flag published at r5 startup.
    call('z72_placement_init')
    assert call('z72_placement_feature_host', features.index(PANEL)) == 8  # Z72_HOST_COUNT, no row
    write(symbol('panel_host_supported'), 1)
    call('z72_placement_init')
    assert call('z72_placement_feature_host', features.index(PANEL)) == 0  # Z72_HOST_SETUP
    call('z72_setup_menu_publish_choice', root, read(view+4))
    open_row(FEATURE)
    # Setup's own layout with six rows: no empty line below and no scroll bar page.
    assert page() == root and read(root+20) == 0x60006
    assert read(read(root+4)) == 6 and read(read(root+4)+4, 12) == read(read(SETUP+4)+4, 12)
    bar_index, bar_count = view+8, view+10
    call(0x10638624, PAGE, bar_index, bar_count)
    assert (read(bar_index, 2), read(bar_count, 2)) == (0, 1)
    assert [caption(i) for i in range(7)] == [
        'Operation improvements', 'Keep playback on LCD', 'Keep menus on LCD', 'Keep EVF on',
        'Elegant animation', 'Auto apply release mode', 'Burst playback']
    assert caption(0, 8) == '操作改进' and caption(0, 9) == '操作改進'
    assert caption(6, 8) == '连拍分组回放' and caption(6, 9) == '連拍分組重播'
    for row in range(6):
        item = read(root+12)+28*row
        enabled = row == 5
        assert read(item) == label+1+row and read(item+20) == (0xd2 if enabled else 0xd1)
        if row < 3:
            assert read(item+4) == label+7+row and read(item+8) == read(item)
            assert all(caption(7+row, lang) for lang in range(36))
            assert route(row, 0x252) == (0x1063af3b, 0x1063af95, 0x430)
            assert route(row, 0x27f) == (0x1063af39, 0x1063afcb, 6)
        assert event(row, 0x270) == 0 and page() != root
        assert read(read(page()+8)) == read(item)
        assert init() == read(read(page()+12)+28*(not enabled)+24)
        assert event(1, 0x256) == 0 and page() == root and init() == read(item+24)
        assert not card
    for row in (0, 1, 2, 3):
        assert event(row, 0x27d) == 0
        if row == 2:
            writable = False
            assert event(0, 0x257) == 1 and page() != root
            assert call('lcd_hold_settings') == card[b'LCDHOLD'] == 3
            writable = True
        assert event(0, 0x25c) == 0 and page() == root
        assert read(read(root+12)+28*row+20) == 0xd2
    assert card == {b'LCDHOLD': 7, b'MENUSCRL': 1}
    assert event(3, 0x257) == 0
    assert event(1, 0x27d) == 0
    assert card == {b'LCDHOLD': 7, b'MENUSCRL': 0}

    # Toggling Off restores live sensor decisions even with the hook installed.
    write(MODE, 1, 1)
    assert call(0x1069577c) == 1
    assert event(2, 0x257) == 0
    assert init() == read(read(page()+12)+24)  # On
    assert event(1, 0x257) == 0
    assert call(0x1069577c) == 0 and card[b'LCDHOLD'] == 3

    # Save the switches with their own rows through the same settings owners.
    own = {name: bind(name, 1+n) for n, name in enumerate(OWN_ROWS)}
    texts = [bytes(cpu.mem_read(call('z72_feature_setup_label', features.index(name), 1, 0), 64)).decode('utf-16le')
             for name in OWN_ROWS]
    assert [text.split('\0')[0] for text in texts] == [
        'Double-press ISO shortcut', 'Auto rotate info', 'Control panel battery %']
    assert [read(own[name][1]+20) for name in OWN_ROWS] == [0xd1, 0xd2, 0xd1]

    def choose_own(name, row):
        open_row(name)
        assert page() == own[name][0]
        assert init() == read(read(page()+12)+28*(read(own[name][1]+20) == 0xd1)+24)
        # Like Airplane mode, whose own destination code returns to the parent page.
        events = read(read(AIRPLANE+16)+4*row)
        while read(events) != 0x257:
            events += 16
        action, _, destination = route(row, 0x257)
        assert action and destination == read(events+12)
        return call(action, 0, 0, 0, 0)

    writable = False
    assert choose_own(ISO, 0) == 1 and not call('iso_enabled') and read(own[ISO][1]+20) == 0xd1
    writable = True
    assert choose_own(ISO, 0) == 0 and call('iso_enabled')
    assert read(own[ISO][1]+20) == 0xd2 and card[b'ISO'] == 1

    dial = 7
    assert choose_own(ISO, 1) == 0
    assert iso_slots == {1: 0} and card[b'ISO'] == 1 and not call('iso_enabled')
    assert choose_own(ROTATION, 1) == 0
    assert card[b'ROTDEV'] == 0 and not call('rotation_enabled')
    assert read(own[ROTATION][1]+20) == 0xd1

    open_row(FEATURE)
    assert page() == root and event(4, 0x257) == 0
    writable = False
    assert event(0, 0x257) == 1 and page() != root and not call('release_auto_apply_enabled')
    assert b'RELAUTO' not in card
    writable = True
    assert event(0, 0x257) == 0 and page() == root and call('release_auto_apply_enabled')
    assert read(read(root+12)+28*4+20) == 0xd2 and card[b'RELAUTO'] == 1

    write(symbol('bursts'), 1)
    assert call('burst_snapshot', 1) and not call('burst_snapshot', 0)
    assert event(5, 0x257) == 0
    writable = False
    assert event(1, 0x257) == 1 and page() != root
    assert b'BURSTDEV' not in card and call('burst_snapshot', 1)
    writable = True
    assert event(1, 0x257) == 0 and page() == root
    assert read(read(root+12)+28*5+20) == 0xd1 and card[b'BURSTDEV'] == 0
    assert not call('burst_snapshot', 1)
    assert event(5, 0x257) == 0 and init() == read(read(page()+12)+28+24)
    assert event(0, 0x257) == 0 and page() == root
    assert read(read(root+12)+28*5+20) == 0xd2 and card[b'BURSTDEV'] == 1
    assert call('burst_snapshot', 1)
    assert event(5, 0x257) == 0 and event(1, 0x257) == 0

    writable = False
    assert choose_own(PANEL, 0) == 1 and not call('panel_enabled')
    assert b'PANELBAT' not in card
    writable = True
    assert choose_own(PANEL, 0) == 0 and call('panel_enabled')
    assert read(own[PANEL][1]+20) == 0xd2 and card[b'PANELBAT'] == 1
    assert choose_own(PANEL, 1) == 0
    assert read(own[PANEL][1]+20) == 0xd1 and card[b'PANELBAT'] == 0
    print('Passed the panel switch, r5-only menu visibility, and write failure handling.')

    # The former favorites of rows in the group become one link to it. Auto
    # rotate info and Control panel battery % still have rows, so theirs stay.
    for number, callbacks, header in [(0x3c4, 0x1096ba14, 0xb1852f64), (0x3e0, 0x1096bc6c, 0xb1853204)]:
        address = PAGE+44*number
        write(address, (number << 16) | 2)
        write(address+16, callbacks)
        write(address+40, header)
    write(SETUP+12, rows)
    shown = [name for name in features if name not in isolated]
    count = read(SETUP+20, 2)+call('z72_placement_count', 0)  # Nikon's rows and ours share one list.
    assert count > 42
    write(SETUP+20, 0x80000+count)
    locations = symbol('locations')
    for name in shown:
        location = locations+24*features.index(name)
        if read(location) == 0:
            assert read(location+12) < count
            write(rows+28*read(location+12)+24, read(location+16))
    call('z72_my_menu_install')
    assert read_list and call(read_list, 0x3b1d, view, 40) == 1
    assert struct.unpack('<20H', cpu.mem_read(view, 40)) == (
        *(0x7000+features.index(name) for name in (FEATURE, ROTATION, PANEL)), *(0,)*17)
    boot()
    assert not call('burst_playback_enabled')
    assert call('release_auto_apply_enabled')
    assert not call('iso_enabled') and not call('rotation_enabled')
    dial = 0
    boot()
    assert call('iso_enabled') and not call('rotation_enabled')
    print('Passed grouped release, ISO and rotation settings, U1 isolation, and favorite migration.')

    # Replay the native GUI eye query, live output mask, playback table,
    # full-menu input gate and GUI elapsed-time predicate.
    clock = 0xb1fa629c
    for flags in range(8):
        card[b'LCDHOLD'] = flags
        boot()
        assert call('lcd_hold_settings') == flags
        assert (EYE_SITE in sites) == bool(flags & 4)
        assert len(sites) == 4*bool(flags & 3)+bool(flags & 4)
        write(clock+0x6b4, 1000)
        write(clock+0x6b8, 5000)
        for mode, eye, now in itertools.product(range(5), range(2), (1000, 6000, 6001)):
            write(MODE, mode, 1)
            held = mode == 1 and bool(flags & 4)
            before = samples
            near = call(0x1069577c)
            assert near == (eye or held)
            assert call(0x1053d0ac, near) == (4 if near else 1 if mode in (0, 2) else 0)
            assert call(0x1074dc94) == (0 if mode == 2 else 1 if near else 2 if mode == 1 else 0)
            assert call(0x1061d010, 0) == (mode != 1 or near)
            assert samples-before == (0 if held else 3)
            assert call(0x10654476, clock) == (now > 6000)
            assert read(clock+0x6b4) == 1000
        # Automatic switching still honors the two independent LCD choices.
        write(MODE, 0, 1)
        write(OUTPUT, 1)
        eye = 1
        write(0xb1828174, 1, 1)
        assert call(0x106316d4) == (1 if flags & 1 else 4)
        write(0xb1824f0c, 1, 1)
        assert call(0x106316d4) == (1 if flags & 2 else 4)
        write(0xb1828174, 0, 1)
        write(0xb1824f0c, 0, 1)
        write(MODE, 1, 1)
        eye = 0
        profile = 3  # Firmware forces automatic display selection.
        assert call(0x1069577c) == 0
        profile = 0
        write(0xb181b488, 1)  # Temporary monitor-only override.
        assert call(0x1069577c) == 0
        write(0xb181b488, 0)
        write(MODE, 0, 1)
        write(0xb181b48c, 1)  # Temporary EVF output is not Viewfinder only.
        assert call(0x1069577c) == 0
    # Run the actual suspend and panel-blank code independently of the clock
    # predicate above. Sensor changes during sleep must not request a wake.
    card[b'LCDHOLD'] = 7
    for initial in (0, 1):
        boot()
        eye = initial
        write(MODE, 1, 1)
        write(OUTPUT, 4)
        write(ACTIVE, 4)
        write(PAGE, 0x10003)
        call(0x1062eb3a)
        assert read(ACTIVE) == 0 and read(SUSPEND, 1) == 1
        for eye in (1-initial, initial):
            for handler in (0x10540be2, 0x1044f3ce, 0x1074e5f2, 0x1043e2a0):
                call(handler)
                assert read(ACTIVE) == 0 and read(SUSPEND, 1) == 1

    # A deferred or rejected EVF hook must not prevent LCD settings loading.
    boot(1, 1, 1, 1, 0)
    assert call('lcd_hold_settings') == 3
    call('lcd_hold_install_saved')
    assert call('lcd_hold_settings') == 7
    boot(1, 1, 1, 1, 2)
    assert call('lcd_hold_settings') == 3
    boot(2)
    assert call('lcd_hold_settings') == 4
    card[b'MENUSCRL'] = 1
    boot()
    assert call('menu_scroll_enabled') == 1 and call('lcd_hold_settings') == 7
    print('Passed submenu navigation, settings, favorites, display routing and native timeout checks.')

    # Install the compiled DISP entry and enable the EVF option in both orders.
    # Each branch island must retain its own callback after the other installs.
    for disp_first in (True, False):
        card.clear()
        boot()
        disp = symbol('count_brackets_site')
        disp_site, disp_island = read(disp), read(disp+12)
        disp_target = symbol('disp_count_brackets') | 1
        if disp_first:
            assert call('z72_inline_entry_install', disp, disp_target) == 1
        assert call('lcd_hold_save', 2, 1) == 1
        if not disp_first:
            assert call('z72_inline_entry_install', disp, disp_target) == 1
        assert disp_site in sites and EYE_SITE in sites
        assert read(disp_island+4) == disp_target
        write(MODE, 1, 1)
        eye = 0
        assert call(0x1069577c) == 1
    print('Passed EVF and custom DISP hook coexistence in both installation orders.')


if __name__ == '__main__':
    firmware = Path(sys.argv[1]).read_bytes()
    if build.sha(firmware) != build.STOCK_SHA:
        if not hasattr(build, 'extract_master'):
            raise SystemExit('Expected the original C 1.70 master image')
        firmware = build.extract_master(firmware)
    replay(firmware)
