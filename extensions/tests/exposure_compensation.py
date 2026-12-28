# SPDX-License-Identifier: MIT
"""Replay the C 1.70 custom DISP menus, page switching and exposure widgets with Unicorn 2.

Run python -B extensions/tests/exposure_compensation.py Z7_2_0170.bin with the
module build tools on PATH. The supplied firmware is read only.
"""
from pathlib import Path
import struct
import sys

from unicorn import Uc, UC_ARCH_ARM, UC_HOOK_CODE, UC_MODE_THUMB
from unicorn.arm_const import (UC_CPU_ARM_CORTEX_A15, UC_ARM_REG_LR, UC_ARM_REG_PC,
                               UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3, UC_ARM_REG_SP)

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from extensions import build_modules
from tools.build import BASE, extract_master
from tools.build_slave import thumb_branch

MODULE, STOP, SNAPSHOT = 0x20000000, 0x30010000, 0xb202be70
EV, AUDIO, METER = 14, 25, 31
AF_ADJUST = 0x0b  # Highlighted focus mode and AF-area controls
TEXT = 0xb3100000


def replay(firmware):
    packed, info = build_modules.build()
    cpu = Uc(UC_ARCH_ARM, UC_MODE_THUMB)
    cpu.ctl_set_cpu_model(UC_CPU_ARM_CORTEX_A15)
    for start, size in [(BASE, (len(firmware)+4095) & ~4095), (MODULE, 12 << 20),
                        (0xb1800000, 32 << 20), (0x30000000, 0x20000)]:
        cpu.mem_map(start, size)
    cpu.mem_write(BASE, firmware)
    src, dst, size = struct.unpack_from('<III', firmware, 0xc018)
    cpu.mem_write(dst, firmware[src-BASE:src-BASE+size])  # Initialized widget data
    cpu.mem_write(MODULE, packed[64:64+info['image_bytes']])

    def read(address, size=4):
        return int.from_bytes(cpu.mem_read(address, size), 'little')

    def write(address, value, size=4):
        cpu.mem_write(address, value.to_bytes(size, 'little'))

    def symbol(name):
        return MODULE + info['symbols'][name]

    def call(address, r0=0, r1=0, r2=0, r3=0):
        cpu.reg_write(UC_ARM_REG_R0, r0)
        cpu.reg_write(UC_ARM_REG_R1, r1)
        cpu.reg_write(UC_ARM_REG_R2, r2)
        cpu.reg_write(UC_ARM_REG_R3, r3)
        cpu.reg_write(UC_ARM_REG_SP, STOP - 16)
        cpu.reg_write(UC_ARM_REG_LR, STOP + 1)
        cpu.emu_start(address | 1, STOP, count=8000000)
        assert cpu.reg_read(UC_ARM_REG_PC) == STOP
        return cpu.reg_read(UC_ARM_REG_R0)

    for offset in info['relocations']:
        write(MODULE + offset, MODULE + read(MODULE + offset))

    saved, writable = -1, True
    output, reduced, groups = 1, 0, None

    properties = dict.fromkeys(range(0x3b15, 0x3b19), 0)
    records, pages, validators = {}, {}, {}
    now = 0
    packet, timer = bytearray(60), 0
    canvas, texture = 0xb3030000, 0

    def stem(address):
        return bytes(cpu.mem_read(address+1, 8)).rstrip(b'\0')

    def service(cpu, address, size, _):
        nonlocal texture, timer
        arg = cpu.reg_read(UC_ARM_REG_R0)
        result = 0
        if address == 0x106b8dce:
            # Stock grid builder reads the live viewport from this snapshot.
            cpu.mem_write(arg, struct.pack('<II4H', 3, 0, 0, 60, 720, 420))
        elif address in (0x106316d4, 0x10636668):
            result = output
        elif address in (symbol('z72_inline_call_install') & ~1, symbol('z72_inline_entry_install') & ~1):
            # Every display hook needs its own unused eight-byte branch island.
            site, original, following, island = struct.unpack('<4I', cpu.mem_read(arg, 16))
            assert read(site) == original and read(site+4) == following and not read(island, 8)
            branch, = struct.unpack('<I', thumb_branch(site, island))
            if address == symbol('z72_inline_call_install') & ~1:
                branch |= 0x40000000  # BL, preserve B.W for the grid veneer.
            write(site, branch)
            write(island, 0xf000f8df)  # LDR.W PC, [PC]
            write(island+4, cpu.reg_read(UC_ARM_REG_R1))
            cpu.ctl_remove_cache(site-16, site+24)
            result = 1
        elif address == 0x10522ec8 and arg == AUDIO and check_audio:
            return
        elif address in (0x10522ec8, 0x105232ae) and arg in (EV, METER):
            return  # Run stock layout and painting for these two widgets only.
        elif address == 0x1063c7d4:
            if arg == 0x12d2:
                result = reduced
            elif arg == 0x168c:
                result = read(0xb25519b8)
            else:
                result = properties.get(arg, 0)
        elif address == 0x1063c7e0:
            assert arg in properties
            properties[arg] = cpu.reg_read(UC_ARM_REG_R1)
            result = 1
        elif address == 0x10631946:
            result = output
        elif address == 0x1062e59c:
            result = now
        elif address == 0x10631f22:
            result = 1
        elif address == symbol('extension_settings_select') & ~1:
            result = (saved if stem(arg) == b'EVDISP' else pages.get(stem(arg), -1)) & 0xffffffff
        elif address == symbol('extension_settings_save') & ~1:
            if writable:
                assert stem(arg) in (b'DISPPAGE', b'EVFPAGE', b'VDPAGE', b'VEVFPAGE')
                pages[stem(arg)] = cpu.reg_read(UC_ARM_REG_R1)
                result = 1
        elif address == symbol('extension_settings_save_record') & ~1:
            if writable:
                assert cpu.reg_read(UC_ARM_REG_R2) == 7
                validators[stem(arg)] = cpu.reg_read(UC_ARM_REG_R3)
                records[stem(arg)] = bytes(cpu.mem_read(cpu.reg_read(UC_ARM_REG_R1), 28))
                result = 1
        elif address == symbol('extension_settings_load_record') & ~1:
            words = cpu.reg_read(UC_ARM_REG_R1)
            if stem(arg) in records:
                cpu.mem_write(words, records[stem(arg)])
            elif stem(arg) in (b'DISPDEV', b'EVFDISP'):
                write(words, 0x0f if groups is None else 0x1f)
                if groups is not None:
                    write(words+4, groups)
            result = 7 if stem(arg) in records else 5
        elif address == 0x1063c2b2:
            result = choice
        elif address in (0x1053c3f2, 0x1053c284):
            cpu.mem_write(cpu.reg_read(UC_ARM_REG_R2), bytes(packet))
            result = 0x50
        elif address == symbol('z72_menu_timer_schedule') & ~1:
            assert arg == 16 and not timer
            timer = cpu.reg_read(UC_ARM_REG_R1)
            result = 1
        elif address == symbol('z72_menu_timer_cancel') & ~1:
            assert arg == timer
            timer = 0
        elif address == 0x105aa2da:
            assert read(arg+20) == 624 | (320 << 16)
            texture = read(arg+8)
        elif address == 0x1073b8a0:
            result = 8  # Simplified Chinese
        elif address == 0x10635cee and arg == 0x36cc:
            result = canvas
        elif address == 0x1063a7a6:
            result = 1  # The native GUI accepted the child page.
        elif address == 0x1055dc58:
            result = 1  # Meter update enabled
        cpu.reg_write(UC_ARM_REG_R0, result)
        cpu.reg_write(UC_ARM_REG_PC, cpu.reg_read(UC_ARM_REG_LR))

    # Stub camera flags, property reads and graphics allocation. Stop before rasterization.
    for address in [0x106b8dce, 0x106316d4, 0x10636668, 0x106200e6, 0x1061e778,
                    symbol('z72_inline_entry_install') & ~1, symbol('z72_inline_call_install') & ~1, 0x10522ec8, 0x105232ae,
                    symbol('extension_settings_load_record') & ~1, symbol('extension_settings_save_record') & ~1,
                    symbol('extension_settings_select') & ~1, symbol('extension_settings_save') & ~1,
                    symbol('z72_menu_timer_schedule') & ~1, symbol('z72_menu_timer_cancel') & ~1,
                    0x1063c2b2, 0x1053c3f2, 0x1053c284,
                    0x1073b8a0, 0x10635cee, 0x1062262e, 0x106232ee, 0x10739c3a, 0x1034f9ec,
                    0x10739984, 0x105aa2da, 0x105a8b46, 0x10739988, 0x1063618a, 0x1061db48, 0x10634176, 0x1063a7a6, 0x10635a8a, 0x1063ab74, 0x106355a0, 0x10631946,
                    0x1063c7e0, 0x1062e59c, 0x10631f22, 0x10630d22, 0x10631500, 0x10633d5c, 0x10633d44,
                    0x1063c7d4, 0x1055dc58, 0x1061dd6c, 0x1061f628, 0x104e6402,
                    0x1063c826, 0x1073a404]:
        cpu.hook_add(UC_HOOK_CODE, service, None, address, address)

    choice = 0xb2bb720c
    def settings():
        return sum(call(symbol('disp_exposure_enabled'), t) << t for t in range(4))

    for saved, expected in [(1, 3), (2, 12), (3, 15), (0, 0), (0x19, 9), (-1, 0)]:
        call(symbol('disp_restore_ev'))
        assert settings() == expected

    # Bind both Setup entries to the same native child page.
    setup_offset = next(i for i in (25, 26) if read(symbol('z72_custom_disp')+i*4) == symbol('disp_menu'))
    openers = []
    for mode, feature in enumerate(('z72_custom_disp', 'z72_custom_movie_disp')):
        setup = read(symbol(feature)+setup_offset*4)
        assert read(setup) == 0  # Z72_SETUP_GROUP
        label = 0xa00+mode*0x40
        view = call(read(setup+52), label, 0, mode, symbol('z72_setup_menu_open'))
        openers.append(read(setup+36))
        if not mode:
            call(symbol('z72_setup_menu_publish_choice'), view, view+4*(6+24+14+2+2*16*4))

    def header():
        return read(choice+40)

    def row_at(index):
        assert index < read(header()+20, 2)
        return read(header()+12)+28*index

    def press(row, event=0x257):
        row_at(row)
        events = read(read(header()+16)+4*row)
        for i in range(16):
            if read(events+16*i) == event:
                return call(read(events+16*i+4))
        raise AssertionError((row, event))

    def open_display(target):
        assert call(openers[target//2]) == 0 and read(header()+20, 2) == 2
        assert press(target % 2) == 0 and read(header()+20, 2) == 1

    def key(event):
        return press(0, event)

    def down(count):
        for _ in range(count):
            assert key(0x255) == 0

    def native_flags():
        return sum(bool(call(symbol('disp_native_options'), t) & 0x8000) << t for t in range(4))

    def toggle(target, enabled):
        mask = 1 << target
        previous = native_flags()
        assert bool(previous & mask) != enabled
        open_display(target)
        assert key(0x254) == key(0x257) == 0  # Native options
        down(1)
        assert key(0x25c) == key(0x24f) == 0
        assert native_flags() == previous
        assert key(0x24f) == int(not writable)
        if writable:
            call(symbol('disp_load_settings'))
            assert native_flags() == previous ^ mask
        else:
            assert key(0x256) == 0 and native_flags() == previous

    call(symbol('disp_install'))
    write(0xb202f728, 0xb1821b1c)  # Live app
    write(0xb202ce20, 0xb3000100)
    write(0xb202ce08, 0xb202ce28)
    write(0xb20287b8, TEXT)
    check_audio = False
    objects = {EV: [], METER: [], AUDIO: []}
    for widget in objects:
        descriptor = read(0x1094aa24 + widget*4)
        for layer in range(read(descriptor + 0x28, 1)):
            obj = 0xb3001000 + (widget*64 + layer)*0x140
            objects[widget].append(obj)
            write(read(descriptor + 0x2c) + layer*48 + 0x24, obj)
            write(obj + 0x48, 0xb202ce28)
            write(obj + 0x2c, 1)
    outline, icon, text = objects[EV]

    def icon_visible():
        # Only the LCD draws the extra outline. A visible type 6 node is a clear.
        return bool(read(icon+0x28)) and read(icon+4, 2) == 4 and read(icon+8) == 0x129b

    def meter_segments():
        return [(i, read(obj+8)) for i, obj in enumerate(objects[METER])
                if read(obj+0x28) and read(obj+4, 2) != 6]

    def frame(index, meter, op=0, dial=0, step=0, movie_dial=0):
        for offset, value in [(0x3a, index), (0x35, meter), (0x39, 37), (0, op),
                              (0x14c, dial & 255), (0x14d, movie_dial & 255), (0xd8, step)]:
            write(SNAPSHOT + offset, value, 1)
        call(0x10558058)  # Icon and adjustment value
        call(0x1055528e)  # Meter
        call(0x1052329c)  # Clear and layout
        call(0x105232bc)  # Submit dirty widgets
        call(0x10554dda)  # Reset dirty bits and advance the previous snapshot
        cpu.mem_write(SNAPSHOT + 0x384, bytes(cpu.mem_read(SNAPSHOT, 0x384)))
        bars = bool(meter_segments())
        label = None
        if read(text+0x28) and read(text+4, 2) == 2:
            label = bytes(cpu.mem_read(TEXT, 8)).split(b'\0')[0].decode('ascii')
        return label, bars

    def before_live():
        call(symbol('disp_before_live'))
        call(symbol('disp_exposure_update'))

    def switch_mode(mode, state=0):
        write(0xb25519b8, mode)
        write(SNAPSHOT+0x40, mode, 1)
        write(SNAPSHOT+0x1a7, state, 1)
        before_live()

    def set_output(value):
        write(0xb181d3a4, value)
        write(0xb181b484, value)
        write(0xb181da91, value >> 1, 1)
        write(0xb180854c, value >> 2, 1)

    # Capture the unmodified icon position and individual scale segments
    # before installing either EV hook.
    layouts = [(1, 0, 410, 442), (4, 0, 855, 934), (4, 1, 855, 848)]
    samples = [(17, -4, '-0.7'), (21, 2, '+0.3')]
    stock = {}
    assert settings() == 0
    set_output(1)
    call(symbol('disp_load_settings'))
    switch_mode(1)
    assert frame(21, 2) == (None, False) and icon_visible()
    switch_mode(0)
    for output, reduced, _, _ in reversed(layouts):
        set_output(output)
        call(0x10554cf8)
        for index, dial, _ in samples:
            assert frame(index, 2, dial=dial) == (None, True) and icon_visible()
            stock[output, reduced, index] = read(icon+16, 8), meter_segments()
    assert read(0x105232a2) == 0xfe11f7ff and read(0x105291a4) == 0xfcf2f7fa

    # Select photo LCD and movie EVF only. Switch surfaces without moving the dial.
    writable = False
    toggle(3, True)
    assert saved == -1
    writable = True
    toggle(0, True)
    toggle(3, True)
    assert native_flags() == 9
    for mode in (0, 1):
        for output in (1, 4, 1):
            set_output(output)
            switch_mode(mode)
            expected = '+0.3' if (mode, output) in ((0, 1), (1, 4)) else None
            assert frame(21, 2)[0] == expected
        if mode == 0:
            assert frame(20, 0) == ('0.0', False)  # Retire the photo meter before movie standby
    toggle(1, True)
    toggle(2, True)
    switch_mode(0)
    assert native_flags() == 15
    records.clear()
    saved = 3
    print('PASS legacy EVDISP, four independent menu switches, output changes, failed save and reload')

    for output, reduced, x, y in layouts:
        photo = int(output == 4)
        movie = 2+photo
        set_output(output)
        groups = None
        call(symbol('disp_load_settings'))
        call(symbol('focal_before_live'))
        before_live()
        call(symbol('focal_after_live'))
        call(0x10554cf8)  # Invalidate the previous snapshot on a display change
        # Only the readout changes. All individual meter segments stay native.
        for index, dial, expected in samples:
            assert frame(index, 2, dial=dial) == (expected, True)
            assert meter_segments() == stock[output, reduced, index][1]
            toggle(photo, False)
            before_live()
            assert frame(index, 2, dial=dial) == (None, True) and icon_visible()
            assert (read(icon+16, 8), meter_segments()) == stock[output, reduced, index]
            toggle(photo, True)
            before_live()
            assert frame(index, 2, dial=dial) == (expected, True)

        if output == 1:
            # Widget 13 can appear and disappear without a dial change.
            adjacent = read(read(0x1094aa24 + 13*4) + 0x2c)
            for visible, px, py in [(1, 548, 138), (0, x, y)]:
                write(adjacent+1, visible, 1)
                assert frame(21, 2, dial=2) == ('+0.3', True)
                assert read(icon+16) == px | (py << 16)

        for index in range(41):
            # Nikon interleaves thirds and halves around index 20 (zero).
            unit, part = divmod(abs(index-20), 4)
            sign = '-' if index < 20 else '+' if index > 20 else ''
            expected = f"{sign}{unit}.{'0357'[part]}"
            assert frame(index, 2 if index != 20 else 0) == (expected, index != 20)
            assert icon_visible()
            assert read(icon+16) == read(outline+16) == x | (y << 16)
            assert read(text+16) == (370 if output == 1 else 791) | (y << 16)
            assert read(text+20, 2) <= x and read(icon+20, 2) <= (436 if output == 1 else 892)
        for step, increment in enumerate((2, 3)):  # Pending dial value in sixths
            for dial in range(-30, 31, increment):
                expected = f'{dial/6:+.1f}' if dial else '0.0'
                assert frame(19, 1, 2, dial, step) == (expected, True)
        assert frame(17, 1) == ('-0.7', True)  # Manual meter
        assert frame(21, 3) == ('+0.3', True)  # Bracketing
        assert frame(17, 2, 5) == ('-0.7', True)  # ISO button
        # Return the dial to zero, release the button and leave it at rest.
        assert frame(21, 2, 2, 0) == ('0.0', True)
        for _ in range(2):
            assert frame(20, 0) == ('0.0', False)
            assert icon_visible()
        assert frame(20, 1) == ('0.0', True)  # Manual scale stays independent
        assert frame(20, 0) == ('0.0', False)  # Retire photo meter before switching

        for state in range(4):  # Movie standby and recording
            switch_mode(1, state)
            # The stock movie layout always uses the full EVF.
            mx, my = (410, 442) if output == 1 else (855, 934)
            if output == 1 and state == 0:
                assert frame(21, 2) == ('+0.3', False)
                for visible, px, py in [(1, 548, 160), (0, mx, my)]:
                    write(adjacent+1, visible, 1)
                    assert frame(21, 2) == ('+0.3', False)
                    assert read(icon+16) == px | (py << 16)
            # Enter, hold and leave AF adjustment without moving the EV dial.
            for index, meter, expected in [(20, 0, '0.0'), (21, 2, '+0.3'), (17, 1, '-0.7')]:
                for op in (0, AF_ADJUST, AF_ADJUST, 0):
                    assert frame(index, meter, op) == (expected, False), (output, state, index, op)
                    assert icon_visible() and read(icon+16) == mx | (my << 16)
                    assert read(text+16) == (370 if output == 1 else 791) | (my << 16)
                    assert read(text+20, 2) <= mx and read(icon+20, 2) <= (436 if output == 1 else 892)
            for step, increment in enumerate((2, 3)):
                for dial in range(-18, 19, increment):
                    expected = f'{dial/6:+.1f}' if dial else '0.0'
                    assert frame(20, 2, 2, 2, step, dial) == (expected, False)

        # Exercise both switches without relying on a dial change to redraw.
        assert frame(21, 2) == ('+0.3', False)
        toggle(movie, False)
        switch_mode(1)
        for op in (0, AF_ADJUST):
            assert frame(21, 2, op) == (None, False) and icon_visible()
            assert frame(20, 0, op) == (None, False) and not icon_visible()
        assert frame(20, 2, 2, 2, 0, -4)[0] == '-0.7'
        switch_mode(0)
        assert frame(20, 0) == ('0.0', False) and icon_visible()
        toggle(photo, False)
        switch_mode(0)
        assert frame(20, 0) == (None, False) and not icon_visible()
        assert frame(21, 2) == (None, True)
        toggle(movie, True)
        switch_mode(0)
        assert frame(21, 2) == (None, True)
        # The movie painter does not own or clear the cached photo meter.
        assert frame(20, 0) == (None, False)
        switch_mode(1)
        assert frame(20, 0) == ('0.0', False) and icon_visible()
        assert frame(21, 2) == ('+0.3', False)
        toggle(photo, True)
        switch_mode(0)
        assert frame(21, 2) == ('+0.3', True)

        records.clear()
        # Untouched R4 pages retain their former EV visibility. Each low
        # bit otherwise controls only its own information group.
        for groups, visible in [(0x0f, True), (0xf0, False), (0xff, True),
                                (0, False), (0x04, True), (0x40, False)]:
            call(symbol('disp_load_settings'))
            for op in (0, 5, 0):
                write(SNAPSHOT, op, 1)
                before_live()
                expected = ('+0.3' if visible else None, True)
                assert frame(21, 2, op) == expected, (output, reduced, groups, op)
                assert frame(20, 0, op) == ('0.0' if visible else None, False)
                assert icon_visible() == visible
    print('PASS stock multi-bar scale, independent toggles, LCD, both EVF layouts, custom DISP, movie AF and EV dial')

    # Open the actual canvas and exercise the picker and renderer.
    output, reduced, groups = 1, 0, 0xff
    set_output(output)
    call(symbol('disp_load_settings'))
    switch_mode(0)
    open_display(0)
    write(choice+12, 1)
    write(canvas+4, 6, 2)
    write(canvas+0x44, 1)
    write(canvas+0x4c, 0x106eefb3)
    call(read(read(choice+16)), choice)
    painter = read(canvas+0x4c)
    assert MODULE <= painter < MODULE+(12 << 20)

    def preview():
        call(painter, canvas)
        assert texture and texture % 64 == 0
        pixels = texture
        return b''.join(cpu.mem_read(pixels+4*(624*y+6), 360*4) for y in range(40, 280))

    first = preview()
    # Feed real 1024 x 682 coordinates through Nikon's C 1.70 menu conversion.
    client, draft, screen = map(symbol, ('disp_input', 'disp_draft', 'screen'))
    assert call(read(client)) == 1
    initial = bytes(cpu.mem_read(draft, 28))

    def contact(held, kind, y, x=472, dt=20, direction=7):
        nonlocal now
        now += dt
        packet[8:11] = bytes((held, kind, direction))
        struct.pack_into('<HH', packet, 18, round(x*1024/720), round(y*682/480))
        return call(read(client+4), 3, STOP+64)

    def advance():
        nonlocal now, timer
        callback, timer = timer, 0
        assert callback
        now += 16
        call(callback)

    def position():
        return read(screen+20)*60 + read(screen+40)

    assert not contact(1, 1, 144, 300)  # Preview stays on the native widget path.
    assert contact(1, 1, 144) and contact(1, 2, 180)  # Drag against top stop.
    assert contact(0, 1, 144) and not timer and position() == 0
    assert contact(1, 1, 144) and contact(0, 1, 144, 490)  # Horizontal drift.
    assert contact(1, 1, 172) and contact(0, 1, 175)  # Cross a row boundary.
    assert contact(1, 1, 264) and contact(1, 2, 193)
    assert position() == 71 and preview() != first
    assert contact(0, 3, 170)
    advance()
    stopped = position()
    assert 71 < stopped < 180
    assert contact(1, 1, 144) and not timer and contact(0, 1, 144)
    assert position() == stopped and bytes(cpu.mem_read(draft, 28)) == initial
    assert contact(1, 1, 144) and read(draft) == initial[0]
    assert contact(0, 1, 145) and read(draft) == initial[0] ^ (1 << ((stopped+30)//60))
    assert key(0x256) == 0 and not call(read(client))
    open_display(0)
    assert key(0x257) == 0  # Component list, release-only flick then a held drag.
    assert contact(1, 1, 324) and contact(0, 3, 224, dt=60)
    for _ in range(60):
        if not timer:
            break
        advance()
    assert not timer and position() > 100
    assert contact(1, 1, 144) and contact(1, 2, 210)
    parked = position()
    assert contact(0, 2, 210, dt=130) and not timer and position() == parked
    assert contact(1, 1, 320) and contact(1, 2, 250) and contact(0, 3, 230)
    assert timer and bytes(cpu.mem_read(draft, 28)) == initial
    assert key(0x256) == 0 and not timer and position() == 0 and preview() == first
    print('PASS DISP drag, flick, brake, partial-row tap, hold and keyboard cancellation')
    down(1)
    assert preview() != first
    assert key(0x254) == key(0x257) == 0
    down(7)
    assert key(0x25c) == 0 and preview() != first
    assert call(symbol('focal_enabled')) == 1
    assert key(0x256) == 0 and preview() == first  # Left discards this page
    assert key(0x257) == 0
    for i in range(9):
        assert key(0x25c) == 0
        down(1)
    assert key(0x25c) == 0  # Enable battery on the LCD
    assert key(0x24f) == 0 and not records
    writable = False
    assert key(0x24f) == 1 and not records
    writable = True
    assert key(0x24f) == 0 and set(records) == {b'DISPDEV'}
    write(choice+12, 0)
    call(symbol('disp_load_settings'))
    before_live()
    assert call(symbol('disp_components'), 0, 0) == 1 << 17
    assert call(symbol('battery_enabled')) and not call(symbol('focal_enabled'))
    for widget in (10, 11, 15, 5, 53, 2, 38, 60, EV):
        assert not (read(read(0x1094aa24+4*widget)+4) & 1)
    assert frame(21, 2) == (None, True)
    assert call(symbol('disp_components'), 0, 1) == 0x8007
    assert call(symbol('disp_components'), 1, 0) == 0x80ff
    open_display(0)
    down(4)
    assert key(0x25c) == key(0x257) == 0  # Enable and edit display 5
    down(7)
    assert key(0x25c) == key(0x24f) == key(0x24f) == 0
    assert call(symbol('disp_components'), 0, 4) == 0x80
    assert call(symbol('disp_settings'), 0) & 64
    assert call(symbol('disp_save_page'), 0, 4) and pages[b'DISPPAGE'] == 5
    assert call(symbol('disp_load'), 0) == 4
    pages[b'DISPPAGE'] = 4
    assert call(symbol('disp_load'), 0) == 5  # Legacy information page
    pages.clear()
    assert frame(20, 0)[1] is False
    records.clear()
    print('PASS live preview, draft isolation, LCD battery, individual switches and fifth-page migration')

    # Edit the movie profiles while the body is still in photo mode.
    groups = None
    call(symbol('disp_load_settings'))
    before_live()
    for target in (2, 3):
        open_display(target)
        down(5)
        assert key(0x25c) == 0  # Custom pages
        if target == 2:
            down(2)
            assert key(0x257) == 0  # Display 1
            down(7)
            assert key(0x25c) == 0  # Focal length off
            down(5)
            assert key(0x25c) == key(0x25c) == 0  # Follow d12 -> 2x2 -> 3x3
            down(1)
            assert key(0x25c) == key(0x24f) == 0  # Audio off, accept
            down(2)
            assert key(0x257) == 0
            for i in range(4):
                assert key(0x25c) == 0
                down(1)
            down(4)
            assert key(0x25c) == key(0x24f) == 0  # No EV on display 3
        assert key(0x24f) == 0
    assert set(records) == {b'VDISP', b'VEVFDISP'}
    call(symbol('disp_load_settings'))
    assert call(symbol('disp_components'), 2, 0) == 0x827f
    assert call(symbol('disp_components'), 3, 0) == 0xc5ff
    assert call(symbol('disp_components'), 0, 3) & (1 << 13)
    for name, data in records.items():
        cpu.mem_write(STOP-128, data)
        assert call(validators[name], STOP-128, 7) == 1

    def masks(widget):
        desc = read(0x1094aa24+4*widget)
        return tuple(read(desc+4+4*i) for i in range(9))

    def audio_visible():
        # Feed all 68 layer flags into Nikon's layout pass without rasterizing.
        control = read(read(0x1094aa24+4*AUDIO)+0x2c)
        for i in range(len(objects[AUDIO])):
            write(control+48*i, 0x101, 2)
        call(0x10522ec8, AUDIO)
        return sum(read(control+48*i+1, 1) for i in range(len(objects[AUDIO])))

    def advance():
        assert call(symbol('disp_key'), 0x28, STOP-64) == 1
        assert read(STOP-64) == 0x101

    output, reduced = 1, 0
    set_output(output)
    properties[0x3b17] = 1
    originals = {i: masks(i) for i in range(64)}
    switch_mode(1)
    assert properties[0x3b17] == 0
    assert call(symbol('disp_overlays')) == 0x200

    # The movie layer can be registered directly, with no queued grid packet.
    grid_feature = symbol('z72_framing_grid')
    grid_begin = read(grid_feature+(setup_offset-12)*4)
    grid_end = read(grid_feature+(setup_offset-11)*4)

    def grid_runs():
        layer = STOP+128
        assert call(0x1063684a, output, layer)
        return struct.unpack('<HHIHHHHIHH', cpu.mem_read(layer, 24))

    thirds = (0, 180, 720, 120, 2, 240, 60, 360, 240, 2)
    fourths = (0, 150, 720, 90, 3, 180, 60, 360, 180, 3)
    call(grid_begin)
    call(grid_end)
    assert grid_runs() == thirds
    assert call(0x105afe6c, 0) and grid_runs() == thirds
    # A rebuild during the menu must not poison the same-size live cache.
    write(0xb1824f0c, 1, 1)
    assert call(0x105afe6c, 0) and grid_runs() == fourths
    write(0xb1824f0c, 0, 1)
    call(grid_begin)
    call(grid_end)
    assert grid_runs() == thirds
    check_audio = True
    assert audio_visible() == 0
    assert masks(AUDIO)[0] & 0xdd0 == 0 and masks(AUDIO)[3] & 0xdd0 == 0
    assert masks(60)[0] & 0xdd0 == 0 and masks(60)[2] == originals[60][2]
    assert masks(AUDIO)[1:3] == originals[AUDIO][1:3]  # External output and EVF
    assert frame(21, 2) == ('+0.3', False)
    switch_mode(1, 1)
    assert audio_visible() == 0
    assert call(0x105afe6c, 0) and grid_runs() == thirds
    switch_mode(1)
    advance()  # Shutter speed, aperture, ISO and inherited EV
    assert audio_visible() == 68
    assert masks(2)[0] & 0xdd0 == 0 and masks(AUDIO)[0] & 0xdd0 == 0xdd0
    assert frame(21, 2) == ('+0.3', False)
    switch_mode(1, 1)
    assert audio_visible() == 68
    advance()  # Horizon with histogram, no shooting information
    assert properties[0x3b17] == 3 and call(symbol('disp_overlays')) & 4
    assert masks(EV)[0] & 0xdd0 == 0 and frame(21, 2)[0] is None
    now += 500
    call(symbol('disp_after_refresh'))
    assert not pages  # No configuration write while recording
    advance()  # Native movie histogram page
    assert properties[0x3b17] == 2 and frame(21, 2) == ('+0.3', False)
    switch_mode(1)
    now += 500
    call(symbol('disp_after_refresh'))
    assert pages == {b'VDPAGE': 3}
    output = 4
    set_output(output)
    before_live()
    assert properties[0x3b17] == 1 and properties[0x3b18] == 0
    assert masks(AUDIO)[0] == originals[AUDIO][0]
    # This EVF profile follows d12, not the LCD's explicit grid.
    assert call(0x105afe6c, 2) and grid_runs()[4::5] == (3, 3)
    advance()
    now += 500
    call(symbol('disp_after_refresh'))
    assert pages == {b'VDPAGE': 3, b'VEVFPAGE': 1}
    switch_mode(0)
    assert all(masks(i) == originals[i] for i in originals)
    assert call(symbol('disp_key'), 0x28, STOP-64) == 0
    call(symbol('disp_load_settings'))
    output = 1
    set_output(output)
    assert call(0x105afe6c, 0) and grid_runs() == fourths
    print('PASS C 1.70 movie grid registration, menu rebuild, recording and photo fallback')
    switch_mode(1)
    assert properties[0x3b17] == 2
    assert call(symbol('disp_key'), 0x28, STOP-64) == 1
    assert properties[0x3b17] == 0
    print('PASS independent movie LCD/EVF, audio, horizon + histogram, recording, page reload and mask restoration')



if __name__ == '__main__':
    replay(extract_master(Path(sys.argv[1]).read_bytes()))
