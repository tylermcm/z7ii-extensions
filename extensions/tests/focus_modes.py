# SPDX-License-Identifier: MIT
"""Replay photo and movie AF menus with Unicorn 2 and a local C 1.70 image.

Run python -B extensions/tests/focus_modes.py eg1840_mas_01700.bin with the module
build tools on PATH. No camera, recognition hardware or SD writes are used.
"""
from pathlib import Path
import struct
import sys

from unicorn import Uc, UC_ARCH_ARM, UC_HOOK_CODE, UC_MODE_THUMB
from unicorn.arm_const import (UC_CPU_ARM_CORTEX_A15, UC_ARM_REG_LR, UC_ARM_REG_PC,
                               UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_SP)

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from extensions import build_modules
from tools.build import BASE, STOCK_SHA, sha
from tools.build_slave import thumb_branch

MODULE, STOP, BUFFER = 0x20000000, 0x30010000, 0x30011000
SELECTOR, DISPLAY_STATE = 0xb25519b8, 0xb202c016
PROPS = [(0x56b, 0x56c, 0x58a, 0x58b), (0xc29, 0xc2a, 0xc3b, 0xc3c)]
FEATURES = ['subject_tracking', 'custom_wide_af', 'bird_af', 'aircraft_af', 'vehicle_af', 'usb_af']


def replay(firmware, *, occlusion_only=False):
    packed, info = build_modules.build()
    cpu = Uc(UC_ARCH_ARM, UC_MODE_THUMB)
    cpu.ctl_set_cpu_model(UC_CPU_ARM_CORTEX_A15)
    for start, size in [(BASE, (len(firmware)+4095) & ~4095), (MODULE, 12 << 20),
                        (0xafc3d000, 0x19000), (0xb1800000, 32 << 20), (0x30000000, 0x20000)]:
        cpu.mem_map(start, size)
    cpu.mem_write(BASE, firmware)
    for offset in (0xc018, 0xc024):
        src, dst, size = struct.unpack_from('<III', firmware, offset)
        if offset == 0xc024:
            size = 0x20000  # Include the following shooting and i-menu descriptors.
        cpu.mem_write(dst, firmware[src-BASE:src-BASE+size])

    def read(address, size=4):
        return int.from_bytes(cpu.mem_read(address, size), 'little')

    def write(address, value, size=4):
        cpu.mem_write(address, value.to_bytes(size, 'little'))

    def symbol(name):
        return MODULE + info['symbols'][name]

    def call(entry, *args):
        address = symbol(entry) if isinstance(entry, str) else entry
        cpu.reg_write(UC_ARM_REG_SP, STOP - 16)
        cpu.reg_write(UC_ARM_REG_LR, STOP + 1)
        for i, arg in enumerate(args):
            if i < 4:
                cpu.reg_write(UC_ARM_REG_R0+i, arg)
            else:
                write(STOP-16+(i-4)*4, arg)
        try:
            cpu.emu_start(address | 1, STOP, count=20000000)  # The placement table needs the most.
            assert cpu.reg_read(UC_ARM_REG_PC) == STOP
        except Exception:
            print(f'{entry} at PC {cpu.reg_read(UC_ARM_REG_PC):#x}, LR {cpu.reg_read(UC_ARM_REG_LR):#x}')
            raise
        return cpu.reg_read(UC_ARM_REG_R0)

    def load_module():
        cpu.mem_write(MODULE, packed[64:64+info['image_bytes']])
        cpu.mem_write(MODULE+info['image_bytes'], bytes(info['bss_bytes']))
        for offset in info['relocations']:
            write(MODULE + offset, MODULE + read(MODULE + offset))

    load_module()

    props = {0x56b: 2, 0xc29: 4}
    saved, card = {}, {}
    fail_save = False
    output = 1
    success = {symbol(name) & ~1 for name in ('z72_subject_af_start_task', 'bird_af_prepare',
                                               'z72_usb_af_prepare', 'z72_inline_call_install',
                                               'z72_raw_input_install')}
    success.update(symbol(name) & ~1 for name in ('z72_live_frame_install', 'mf_phase_install',
                                                  'mf_rangefinder_install'))
    success.update((0x1063a7a6, 0x1052336a, 0x10633290, 0x10604b0c, 0x10542628, 0x10360f2e))

    beeps, cursors, texts = [], [], {}
    pressed = set()
    ptp_data = []
    guard_job = 0xb3143000

    def service(cpu, address, size, _):
        arg = cpu.reg_read(UC_ARM_REG_R0)
        if address == 0x10271de4 and arg == guard_job:
            return
        value = cpu.reg_read(UC_ARM_REG_R1)
        result = int(address in success)
        if address in (0x1063c7d4, 0x10360bce):
            result = props.get(arg, 0)
        elif address == 0x1063c7e0:
            props[arg] = value
        elif address == symbol('extension_settings_load_record') & ~1:
            if arg in card:
                write(value, card[arg])
                result = 1
        elif address == symbol('extension_settings_write_slot') & ~1:
            if not fail_save:
                saved[arg] = read(value)
                result = 1
        elif address == 0x1022cfa6:
            result = int(arg in pressed)
        elif address == 0x103a30f0:
            write(arg, 1000000, 8)
        elif address == 0x10636a06:
            texts[value] = bytes(cpu.mem_read(arg, 4)).split(b'\0')[0]
        elif address == 0x1063ac0c:
            cursors.append(value)
        elif address == 0x10228d3a:
            beeps.append(arg)
        elif address == 0x1062e59c:
            result = 1000
        elif address == 0x105c2a5c:
            write(0xb202ee24+0x14, value)
        elif address == 0x1058b8c6:
            write(0xb1823aac, arg)
        elif address == 0x105c0262:
            write(0xb1821964, arg, 1)
        elif address == 0x10521880:
            result = 0xb3004000
        elif address == 0x10631946:
            result = output
        elif address == 0x1063c5fc:
            ptp_data.append(bytes(cpu.mem_read(read(value+4), read(value))))
            result = 1
        elif address == 0x10361034:
            cpu.mem_write(arg, bytes(value))
        elif address in (0x10360fac, 0x10360f44):
            cpu.mem_write(arg, bytes(cpu.mem_read(value, cpu.reg_read(UC_ARM_REG_R2))))
            result = arg
        cpu.reg_write(UC_ARM_REG_R0, result)
        cpu.reg_write(UC_ARM_REG_PC, cpu.reg_read(UC_ARM_REG_LR))

    # Leave the native AF setters, row lookups and cursor logic in the replay.
    services = [0x10635a8a, 0x10635cee, 0x10580590, 0x103a30f0, 0x1063ab74, 0x10636a06, 0x1063464e, 0x10634622, 0x1063bf76, 0x10638982, 0x1063ac0c,
                0x1063c7d4, 0x1063c7e0, 0x10360bce, 0x10360fac, 0x10360f44, 0x10361034,
                symbol('extension_settings_write_slot') & ~1, 0x10554cf8, 0x10553eec, 0x106332fe,
                0x106355a0, 0x1061dcbe, 0x1062e59c, 0x104e6402, 0x10631946, 0x10632494,
                0x1060cfa4, 0x106230f6, 0x106230fc, 0x1060d03e, 0x10604782, 0x10604962,
                0x106119fa, 0x1061006a, 0x10612d08, 0x106127cc, 0x10612b8a, 0x106101c0,
                0x1060dcbe, 0x1060e05e, 0x105c2054, 0x104a96fe, 0x1029c950, 0x10271de4,
                0x1022cfa6, 0x105c0244, 0x106b91a0, 0x1053ca5c, 0x105c07a2, 0x105c72dc,
                0x105c2a00, 0x105c73d2, 0x105c2a5c, 0x1058b8c6, 0x105c2c36, 0x1058be98,
                0x1058b30a, 0x105c1eb0, 0x105c2ad0, 0x10613c72, 0x105c111c, 0x10657a4c,
                0x105c10d4, 0x105c10c6, 0x10633f8c, 0x105c0262, 0x1063c870, 0x1063c852,
                0x10521880, 0x1060d026, 0x1052833c, 0x105c0d68, 0x105c0a18, 0x10360f12, 0x10634176, 0x1057f73e, 0x10228d3a, 0x1063c5fc, 0x1063c4fc]
    services.extend(symbol(name) & ~1 for name in ('extension_settings_load_record',
                                                    'extension_settings_module_drive'))
    for address in success.union(services):
        cpu.hook_add(UC_HOOK_CODE, service, None, address, address)

    def switch(bank):
        write(SELECTOR, bank)
        props[0x168c] = bank
        write(DISPLAY_STATE, 0, 2)

    def check_occlusion_guard():
        nonlocal pressed
        call('z72_subject_af_meter_set', 1)
        active_session = read(symbol('meter_session'))

        def timing():
            log, capacity = 0xb3150000, 48*1024  # LOG_BYTES in plugins/diagnostics/export.c
            write(log+capacity, 0)
            write(log+capacity+4, 0)
            call(read(symbol('z72_subject_af_meter_diagnostics')+4), log)
            assert read(log+capacity+4) == 0
            text = bytes(cpu.mem_read(log, read(log+capacity))).decode('ascii')
            return {key: int(value) for key, value in (line.split('=') for line in text.splitlines())}

        # Present an eligible native face to the occlusion guard. timed_focus
        # stays zero if this focus mode should leave phase selection to Nikon.
        work, table, state = 0xb21ade80, 0xb3141000, 0xb3142000
        meas = work+0xfb90
        for address, value in [(work+0x14, 4), (work+0x84, 1), (0xb1862dc4, work),
                               (0xb18636b8, work+4), (meas+0x64, 1), (meas+0xa4, 0xb21d8bdc),
                               (0xb1863684, state), (work+0x8c, 1), (work+0x98, 0x1000100),
                               (work+0x9c, 0x800080), (meas+0xa8, 0x1000100), (meas+0xac, 0x10001)]:
            write(address, value)
        write(table+4, 1, 2)
        write(state+0x3c, 4, 1)
        write(state+9, 1, 1)
        switch(1)
        props[0xc2a], props[0xc3c] = 6, 1
        for mode, released, held in [(0, 0, 0), (1, 0, 1), (2, 0, 2), (4, 2, 0)]:
            props[0xc29] = mode
            for half_press, expected in enumerate((released, held)):
                pressed = {0x58} if half_press else set()
                write(BUFFER, 0)
                call('meter_select', table, 1, active_session, BUFFER, BUFFER+32)
                assert read(BUFFER) == expected, (mode, half_press, read(BUFFER))
        pressed.clear()
        print('PASS movie occlusion guard respects AF-S, AF-C, AF-F half-press lock and MF')

        # Feed the same recognition frame through distinct AF requests and then
        # republish it. The AF request's frame number is not the image ID.
        props[0xc29] = 2
        pressed = {0x58}
        call('meter_select', table, 10, active_session, BUFFER, BUFFER+32)
        feedback = list(struct.unpack('<9I', bytes(cpu.mem_read(symbol('meter_request'), 36))))
        assert feedback[1] and feedback[7:9] == [10, active_session]
        view, streak = symbol('meter_view'), symbol('meter_occlusion')+40

        def check_occlusion(image, request, count, *, line=1, session=active_session, publish=True):
            if publish:
                feedback[7:9] = [request-1, session]
                cpu.mem_write(view, struct.pack('<14I', *feedback, 0, line, 0, 0, image))
            call('meter_select', table, request, session, BUFFER, BUFFER+32)
            assert read(streak) == count, (image, request, count, read(streak))

        check_occlusion(100, 11, 1)
        check_occlusion(100, 12, 1, publish=False)
        check_occlusion(100, 13, 1)
        check_occlusion(101, 14, 2)
        check_occlusion(101, 15, 2, publish=False)
        check_occlusion(102, 16, 0, line=0)
        check_occlusion(103, 17, 1)
        next_session = active_session+2
        check_occlusion(103, 18, 0, publish=False, session=next_session)
        check_occlusion(103, 19, 1, session=next_session)
        check_occlusion(103, 20, 1, session=next_session)
        check_occlusion(104, 21, 2, session=next_session)
        pressed.clear()
        print('PASS occlusion streak counts distinct recognition frames and resets on a clear frame or new session')

        # Replay C 1.70 up to the shared association callee, using job types
        # outside the previous 0x200/0x203 hooks. The native packet is built by
        # the firmware, and both jobs use the same gray frame descriptor.
        site, island = 0x10271e96, 0x100ffa10
        assert read(site) == 0xffecf07a and read(site+4) == 0xe92de7ae
        assert read(island, 8) == 0
        write(site, int.from_bytes(thumb_branch(site, island), 'little') | 0x40000000)
        write(island, 0xf000f8df)
        write(island+4, symbol('meter_associate') | 1)
        associated = []

        def native_association(cpu, address, size, _):
            packet = cpu.reg_read(UC_ARM_REG_R0)
            assert read(packet+0x24) == guard_job+0x1c4
            associated.append(read(packet))
            service(cpu, address, size, _)

        hook = cpu.hook_add(UC_HOOK_CODE, native_association, None, 0x102ece72, 0x102ece72)
        frame, descriptor, job_type, image = 0xb3145000, 0xb3146000, 0xb3147000, 0xafc3dc00
        center, extent = 3440 | (2580 << 16), 688 | (688 << 16)
        cpu.mem_write(guard_job, bytes(0x1300))
        for address, value in [(work+0x98, center), (work+0x9c, extent), (meas+0xa8, center),
                               (0xb25ef020, frame), (frame+0x7c, descriptor), (frame+0x14c, 4),
                               (descriptor+0x44, image), (guard_job+0x0c, job_type),
                               (guard_job+0x1c, 0x21), (guard_job+0xdc, image), (guard_job+0x180, frame),
                               (guard_job+0x1c4, 1), (guard_job+0x1c8, 160 | (120 << 16)),
                               (guard_job+0x1cc, 32 | (32 << 16))]:
            write(address, value)
        write(guard_job+0xac, 384, 2)
        write(guard_job+0xba, 384, 2)
        write(guard_job+0x178, 6, 1)
        before = timing()['afc_model_runs']
        for offset, (bank, subject, job_id, rows) in enumerate([(0, 1, 0x201, 256), (1, 2, 0x206, 216)]):
            switch(bank)
            focus, area, _, subject_prop = PROPS[bank]
            props[focus], props[area], props[subject_prop] = 2, 6, subject
            pressed = {0x58}
            sequence = 200+offset
            write(guard_job, sequence)
            write(frame+8, sequence)
            write(job_type+4, job_id, 2)
            write(guard_job+0xbc, rows, 2)
            call('meter_select', table, 50+offset, active_session, BUFFER, BUFFER+32)
            call(0x10271de4, guard_job)
            assert read(view+52) == sequence and timing()['afc_model_runs'] == before+offset+1
        assert associated == [200, 201]
        cpu.hook_del(hook)
        write(site, 0xffecf07a)
        write(island, 0, 8)
        pressed.clear()
        print('PASS native photo face and 216-line movie animal jobs run the model with a recycled frame descriptor')

    def update():
        for name in FEATURES:
            call(read(symbol('z72_'+name)+56))  # z72_feature.update_live

    def selected():
        return call('z72_photo_af_selected_target')

    def select(bank, target):
        return call('z72_photo_af_select', bank, target)

    write(0xb1866d88, 0x106d103d)  # Runtime AF callback
    write(0xb25d874c, 0x104be877)  # Stock live display subscriber
    write(0xb202f728, 0xb1821b1c)
    write(0xb181d3a4, 1)
    write(0xb181da91, 0, 1)
    switch(0)
    if occlusion_only:
        check_occlusion_guard()
        return
    call('z72_modules_register')
    for i, name in enumerate(FEATURES):
        feature = symbol('z72_'+name)
        resources = read(feature+80)
        call(read(resources+16), 0x900+i*16, 0xd00+i*16)
        if i >= 2:
            assert call(read(feature+4))  # Register the custom-wide providers.
    # Simulate the R5 Dynamic-area S/M hooks, leaving the actual eligibility
    # checks, selection and native property writes in the replay.
    dynamic = symbol('z72_dynamic_area_af')
    call(read(read(dynamic+80)+16), 0x990, 0xd90)
    call(read(dynamic+8))
    assert call('z72_user_settings_load')  # Validate all profiles, including movie Wide S
    assert call('z72_photo_af_prepare')
    assert call('z72_i_menu_prepare')
    call('z72_photo_af_publish')
    assert call('z72_photo_af_count') == 25  # Dynamic-area M and L, automatic subject detection
    ids = [call('z72_photo_af_target', i) for i in (*range(10, 19), 21, 22)]
    assert sorted(ids) == list(range(11, 22))
    assert [call('z72_photo_af_target', i) for i in (23, 24, 19, 20)] == [22, 23, 24, 25]
    for bank, (page, stock) in enumerate([(0xb2bb8eec, 10), (0xb2bba8b4, 8)]):
        switch(bank)
        focus, area, wide, auto = PROPS[bank]
        for mode in (0, 1, 2, 4):
            props[focus] = mode
            expected = [] if not mode or mode == 4 and not bank else [
                i for i in ids if mode != 1 or i != 13]
            if not bank and mode == 2:
                expected += [22, 23]
            count = call('z72_photo_af_available_targets', BUFFER)
            assert [read(BUFFER+i*4) for i in range(count)] == expected
            for target in set(ids + [22, 23, 24, 25]) - set(expected):
                assert not select(bank, target)
            # f2 cycling stays in photo mode and respects the native focus restrictions.
            count = call('z72_photo_af_cycle_targets', BUFFER)
            native = [i for i in range(1, 11) if i != (3 if mode == 1 else 1)]
            cycle = native + expected if not bank and mode in (1, 2) else []
            assert [read(BUFFER+i*4) for i in range(count)] == cycle
        if bank:
            assert not select(bank, 1) and not select(bank, 3)  # Pinpoint and Dynamic-area AF
        props[focus] = 4 if bank else 2
        other = [props.get(k) for k in PROPS[1-bank]]
        header = read(page+40)
        assert read(header+20) == 0x80000 + stock + len(ids) + 2 + 2*(not bank)  # Two rows of Auto subject detection, off here
        rows, maps = read(header+12), read(header+16)
        # Photo inserts Dynamic-area M and L immediately after S. Movies omit them.
        entries = [] if bank else [(3, 22), (4, 23)]
        first = stock + 2*(not bank)
        assert [read(rows+28*(first+i)+24) for i in (9, 10)] == [0x3500+24, 0x3500+25]
        entries.extend((first+i+2*(i >= 9), target) for i, target in enumerate(ids))
        for index, target in entries:
            row = rows + 28*index
            assert read(row+24) == 0x3500 + target
            events = read(maps + index*4)
            action = read(events+6*16+4)
            assert action == read(events+11*16+4)  # OK and touch
            assert call(action, 0, 0, 0, 0) == 0
            assert selected() == target
            assert call('z72_photo_af_sync_icon') == read(row+20) != 0
            if target >= 22:
                assert not bank and props[area] == 2
                continue
            assert props[area] == (4 if target in (11, 12, 14, 18, 19, 20) else 6)
            if target >= 14:
                assert props[wide if props[area] == 4 else auto] == 1
                assert call('z72_subject_af_custom_mode')
            assert [props.get(k) for k in PROPS[1-bank]] == other
        assert select(bank, 2) and not selected()
    print('PASS both shooting menus, OK/touch, AF-S, AF-C, movie AF-F and MF filtering')

    def profile(name, index=0):
        return read(symbol('z72_'+name)+212) + 40*index

    def restore(name, value, index=0):
        record = profile(name, index)
        assert call(read(read(record)+16), value)
        write(BUFFER, value)
        assert call(read(record+20), BUFFER, 1)

    # Exercise the transition where the GUI mode changes before property 168c.
    switch(0)
    assert select(0, 14)
    write(SELECTOR, 1)
    before = props.copy()
    assert not call('z72_subject_af_custom_mode') and not selected()
    assert not select(1, 15) and not select(0, 15)
    update()
    assert props == before
    switch(1)
    assert not select(1, 1) and not select(1, 3)  # Photo Pinpoint and Dynamic
    assert select(1, 15)
    bird = read(profile('bird_af'))
    assert saved[bird] == 4 | (6 << 16)
    for state in (0, 0x100, 0x200, 0x300, 0x400, 1):
        write(DISPLAY_STATE, state, 2)
        assert bool(call('z72_subject_af_custom_mode')) == (state in (0, 0x100, 0x200, 0x300))
    write(DISPLAY_STATE, 0x100, 2)
    for blocked in (0xb1824f0c, 0xb1828174):
        write(blocked, 1, 1)
        assert not call('z72_subject_af_custom_mode')
        write(blocked, 0, 1)
    fail_save = True
    before = props.copy()
    assert not select(1, 14) and selected() == 15 and props == before
    fail_save = False
    restore('bird_af', saved[bird])
    for bank in (1, 0, 1):
        switch(bank)
        assert not call('z72_subject_af_custom_mode')
        update()
        assert selected() == 14+bank and call('z72_subject_af_custom_mode')
    restore('bird_af', 4)  # Legacy photo-only file
    update()
    assert not selected()
    switch(0)
    update()
    assert selected() == 14
    assert select(0, 11)
    assert call('wide_af_live_scale') == 0x1414
    switch(1)
    assert not call('wide_af_live_scale')
    update()
    assert select(1, 12)
    assert call('wide_movie_active') == 2
    for bank in (0, 1):
        switch(bank)
        update()
        if bank:
            assert not selected() and select(1, 12)  # Movie C2 selection is transient.
        assert selected() == 11+bank
        assert call('z72_face_area', call('z72_face_focus'), 1+bank) == 4
        assert select(bank, 13)
        update()
        assert call('subject_tracking_live_session')
        key = read(symbol('z72_subject_tracking')+116)
        assert call(key, 0x1b, BUFFER) == 1-bank  # Native movie OK latches
    assert saved[read(profile('subject_tracking'))] == 3
    assert not call(key, 0x19, BUFFER) and not selected()
    switch(0)
    update()
    assert selected() == 13
    assert select(0, 2)
    print('PASS selector changes, recording states, rollback, restore, C1/C2 and tracking')

    values, state, setting = 0xb20327b4, 0xb1821964, 0xb1824270
    picker = symbol('af_i_picker')

    def picker_values():
        # struct af_picker holds IDs independently from the four visible columns.
        area_count, subject_count = read(picker+4), read(picker+8)
        areas = list(cpu.mem_read(picker+32, area_count))
        subjects = list(cpu.mem_read(picker+32+25, subject_count))
        return areas, subjects

    def dial_to(row, target):
        for _ in range(12):
            options = picker_values()[row]
            if options[read(picker+12+4*row)] == target:
                return
            call('af_i_dial', 0x43 if row else 0x42)
        raise AssertionError((row, target, picker_values()))

    for bank, scene, mode in [(0, 0x47, 1), (0, 0x48, 2),
                              (1, 0x70, 1), (1, 0x70, 2), (1, 0x70, 4)]:
        switch(bank)
        props[PROPS[bank][0]] = mode
        assert select(bank, 21)
        write(state, 0x3100 if bank else 0, 2)
        write(0xb1824568 + 4*bank, 2)
        write(values, 1+bank, 1)
        tile = 0xb2032c6c + 2*2
        write(tile, 1, 2)
        assert not call('z72_af_i_handles', 0x1b)
        write(tile, 0xb if bank else 0x15, 2)
        assert call('z72_af_i_handles', 0x1b)
        assert call('z72_af_i_handles', 0x41)
        areas = {0x47: [1, 2, 4, 5, 11, 12, 8],
                 0x48: [2, 3, 22, 23, 4, 5, 11, 12, 13, 8],
                 0x70: [2, 4, 5, 11, 12, 13, 8]}[scene]
        if bank and mode == 1:
            areas.remove(13)  # Movie AF-S omits tracking.
        for output in (1, 4):
            write(state, 0x3100 if bank else 0, 2)
            write(state+4, BUFFER)
            write(values, 1+bank, 1)
            write(values+0x194+2*8+4, 0)
            call('af_i_root_ok')
            assert read(state, 2) == {0x47: 0x1601, 0x48: 0x1701, 0x70: 0x3f01}[scene]
            assert call('z72_af_i_open') and read(values+2, 2) == 12
            grid = read(setting+0x70)
            assert read(grid) == (0x1c00 | scene) and read(grid+8) == 14
            assert picker_values() == (areas, [*range(6), 7]), (scene, output, picker_values(), areas)
            assert areas[read(picker+12)] == 8 and read(picker+16) == 5  # USB Auto
            dial_to(0, 11 if mode == 1 else 13)
            if mode == 1:
                assert picker_values()[1] == [*range(6), 7]  # 6: automatic detection, off here
            else:
                assert picker_values()[1] == [7]  # Tracking has no subject choice.
            assert selected() == 21  # Dials change the draft until OK.
            call('af_i_confirm')
            assert selected() == (11 if mode == 1 else 13)
            dial_to(0, 8)
            dial_to(1, 1)
            call('af_i_confirm')
            assert not selected()
            assert props[PROPS[bank][1]] == 6 and props[PROPS[bank][3]] == 2
            assert select(bank, 21)
        assert select(bank, 2)
    print('PASS two-row LCD and EVF AF picker, area and subject dials, native and extension selection')

    # Build the wheel with Nikon’s movie option filters and use both dials.
    for option in (0x110a, 0x110b, 0x11bb, 0x11bc, 0x110c, 0x11bd, 0x11be):
        props[option] = 1
    write(state, 0x3100, 2)
    write(values, 2, 1)
    assert select(1, 10)
    call('af_i_wheel_42')
    assert read(symbol('af_i_wheel_stock')) == 8 and read(symbol('af_i_wheel_count')) == 19
    assert selected() == 13
    call('af_i_wheel_44')
    assert not selected() and props[0xc2a] == 6 and props[0xc3c] == 2

    # The native dial task populates the last word for enabled movie rows.
    write(0xb1811ee9, 12, 1)
    # Include stale photo Pinpoint and Dynamic flags during a switch.
    for row in (0, 1, *range(6, 14)):
        write(0xb1816c9c+16*row+12, 1)
    assert select(1, 10)
    for target in ids + [0]:
        call('af_dial_dispatch', 0, 1)
        call('z72_photo_af_dial_update')
        assert selected() == target
    assert props[0xc2a] == 1
    call('af_dial_dispatch', 0, 1)
    call('z72_photo_af_dial_update')
    assert props[0xc2a] == 3
    call('af_dial_dispatch', 0, -1)
    switch(0)
    before = props.copy()
    call('z72_photo_af_dial_update')
    assert not selected() and props == before
    print('PASS movie wheel, area dial, wrapping and discarding stale input')

    # A custom-size C1 and a native area use the same geometry tables. Switch
    # before the next GUI pass, then verify both the shape and subject return.
    live, original = 0xb23cda64, 0x118da694
    write(0xb1866d68, 1)
    write(0xb1866db0, original)
    write(0xb1866db8, 0x118db2ac)
    cpu.mem_write(live, bytes(cpu.mem_read(original+36*28, 9*28)))
    assert call('wide_save_preset', 0, 0x0f13, 3)
    assert select(0, 11) and call('z72_subject_af_custom_mode')
    assert read(live+8, 2) < 2244 and read(live+10, 2) < 1503
    switch(1)
    assert select(1, 2) and read(live+8, 2) == 2244 and read(live+10, 2) == 1503
    switch(0)
    update()
    assert selected() == 11 and call('wide_af_live_scale') == 0x0f13
    assert call('z72_subject_af_custom_mode')
    switch(1)
    update()
    assert call('wide_movie_save', 0, 0x0a0c, 2)
    movie_file, = [f for f in saved if bytes(cpu.mem_read(f+1, 8)) == b'MOVWIDE\0']
    assert call('wide_movie_subject', 0) == 2 and call('wide_subject', 0) == 3
    assert select(1, 11) and call('wide_af_live_scale') == 0x0a0c
    assert props[0xc3b] == 2 and not call('z72_subject_af_custom_mode') and read(live+8, 2) < 2244
    fail_save = True
    assert not call('z72_photo_af_select_subject', 1, 11, 1)
    assert props[0xc3b] == 2 and call('wide_movie_subject', 0) == 2
    fail_save = False
    assert call('z72_photo_af_select_subject', 1, 11, 1)
    assert props[0xc3b] == 1 and call('wide_subject', 0) == 3
    assert (saved[movie_file] >> 12) & 3 == 1
    for preset in (0, 1):
        for subject in range(7):
            assert call('z72_photo_af_select_subject', 1, 11+preset, subject)
            assert selected() == 11+preset and call('wide_movie_subject', preset) == subject
            assert bool(call('z72_subject_af_custom_mode')) == (subject >= 3)
            assert props[0xc3b] == (1 if subject >= 3 else subject)
            assert call('wide_subject', 0) == 3 and call('wide_subject', 1) == 2
    assert saved[movie_file] & (1 << 31)
    card[movie_file] = saved[movie_file]
    assert call('wide_movie_save', 1, 0x1414, 1)
    call(read(symbol('z72_movie_wide')+12))
    assert call('wide_movie_subject', 1) == 6  # C2 uses bit 31.
    assert select(1, 2) and read(live+8, 2) == 2244
    switch(0)
    update()
    assert selected() == 11 and call('wide_af_live_scale') == 0x0f13 and select(0, 2)
    print('PASS independent C1/C2 geometry, all subjects, unsigned reload and native restoration')

    # Drive the existing g2 Fn1 route, including a switch to the native
    # People row which shares the extended detector's backing properties.
    switch(1)
    g2_update = read(symbol('z72_movie_af')+56)
    write(symbol('g2_ready'), 1)  # g2_install() needs the camera's menu pages
    call(g2_update)
    assert not call('g2_save', 4, 0x1008)  # REC is reserved.
    for binding, target in ((0x1008, 11), (0x2300, 12), (0x1003, 0)):
        assert call('g2_save', 0, binding)
        cpu.mem_write(BUFFER, bytes(80))
        write(BUFFER+4, 0x4000)
        write(BUFFER+16, 0x4000)
        call('map_input', BUFFER)
        assert not read(BUFFER+16)
        call(g2_update)
        assert selected() == target and bool(call('z72_subject_af_custom_mode')) == bool(target)
    assert props[0xc2a] == 4 and props[0xc3b] == 1 and not call('wide_af_live_scale')
    assert select(1, 2)
    print('PASS g2 fixed and cyclic movie presets, native exit and reserved REC')

    # Subject-enabled S shares the Wide L backing row but uses S dimensions.
    # A failed movie write must preserve the old subject and the photo bank.
    small_size = read(original+27*28+8, 4)
    for bank in (0, 1):
        switch(bank)
        update()
        assert call('z72_photo_af_select_subject', bank, 4, bank+1)
        assert selected() == 4 and call('wide_af_live_scale') == 1
        assert read(live+8) == small_size
        assert props[PROPS[bank][2]] == bank+1
    assert saved[read(profile('custom_wide_af', 1))] == 1  # WIDES
    assert saved[read(profile('custom_wide_af', 2))] == 2  # MOVWIDES, animal
    fail_save = True
    assert not call('z72_photo_af_select_subject', 1, 4, 3)
    assert selected() == 4 and props[0xc3b] == 2 and read(live+8) == small_size
    fail_save = False
    for bank in (0, 1):
        switch(bank)
        update()
        assert selected() == 4 and props[PROPS[bank][2]] == bank+1
        assert select(bank, 4) and not selected()
        assert props[PROPS[bank][1]] == 3 and read(live+8, 2) == 2244
    print('PASS independent Wide S subjects, rollback and restoring native geometry')

    # Submit a synthetic native recognition job to the installed association
    # callback. The old frame must expire even with matching AF settings.
    job, frame, desc = 0xb3000000, 0xb3001000, 0xb3002000
    image, pixels = 0xafc3dc00, 0xb3100000
    for address, value in [(job+12, desc), (desc+4, 0x203), (job+0x1c, 0x21),
                           (job+0x180, frame), (0xb25ef020, frame), (frame+0x14c, 4),
                           (frame+0x7c, desc), (desc+0x44, image), (job+0xdc, image)]:
        write(address, value)
    write(job+0x178, 6, 1)
    write(job+0xac, 384, 2)
    write(job+0xba, 384, 2)
    write(job+0xbc, 256, 2)
    write(image, 0x01020304)
    # Use the exact movie plane from the hardware logs. Distinguish source
    # rows from the unused tail of a slot and check the photo layout as well.
    width, rows = 384, 216
    short_size, full_size = width*rows, width*256
    profile_roi, height = BUFFER, BUFFER+16
    write(job+0xbc, rows, 2)
    switch(0)
    assert not call('z72_face_input', job, 2, 6, profile_roi, height)
    switch(1)
    for display in (0, 0x200):
        write(DISPLAY_STATE, display, 2)
        assert call('z72_face_input', job, 0x104, 6, profile_roi, height) == image
        assert read(height) == rows and read(profile_roi+12) == rows
    write(0xb25ef020, 0)
    assert not call('z72_face_input', job, 0x104, 6, profile_roi, height)
    write(0xb25ef020, frame)
    write(job+0xac, 400, 2)
    assert not call('z72_face_input', job, 0x104, 6, profile_roi, height)
    write(job+0xac, width, 2)
    cpu.mem_write(image+short_size-1, b'\x69' + b'\xff'*(full_size-short_size))
    call('z72_face_copy_luma', pixels, image, rows)
    assert bytes(cpu.mem_read(pixels+short_size-1, full_size-short_size+1)) == b'\x69'+bytes(full_size-short_size)
    write(job+0xbc, 256, 2)
    switch(0)
    assert call('z72_face_input', job, 2, 6, profile_roi, height) == image
    assert read(height) == 256 and read(profile_roi+12) == 256
    print('PASS verified 384x216 movie luma, native height bounds, zero padding and 384x256 photo luma')

    detector = read(symbol('z72_usb_af')+112)
    for bank, focus in ((0, 2), (1, 2), (1, 4)):
        switch(bank)
        props[PROPS[bank][0]] = focus
        assert select(bank, 21)
        write(DISPLAY_STATE, 0x200 if bank else 0, 2)
        write(job+0x1c4, 1)
        write(job+0xac, 0, 2)  # An incompatible stride leaves the native job alone.
        call(read(0xb186bdc4), job)
        assert read(job+0x1c4) == 1
        write(job+0xac, 384, 2)
        call(read(0xb186bdc4), job)
        assert not read(job+0x1c4)
        assert call('z72_subject_af_take_frame', detector, pixels, BUFFER, BUFFER+64, 100)
        assert read(pixels) == read(image) and read(BUFFER+8) == focus
        assert call('z72_subject_af_frame_current', BUFFER, BUFFER+64)
        switch(1-bank)
        assert not call('z72_subject_af_frame_current', BUFFER, BUFFER+64)
    print('PASS photo and recording AF job delivery and stale-frame rejection')

    # Feed each custom detector through the same movie recognition callback.
    # The two native association jobs have the same gray-plane ownership rules.
    switch(1)
    props[0xc29] = 4
    write(job+0xbc, rows, 2)
    for target, name in ((15, 'bird_af'), (16, 'aircraft_af'), (17, 'vehicle_af'), (21, 'usb_af')):
        consumer = read(symbol('z72_'+name)+112)
        assert select(1, target)
        for stage, slot, kind in ((0, 0xb186b1c4, 0x200), (0x200, 0xb186bdc4, 0x203)):
            write(DISPLAY_STATE, stage, 2)
            write(desc+4, kind)
            write(job+0x1c4, 1)
            write(0xb25ef020, 0)
            call(read(slot), job)
            assert read(job+0x1c4) == 1
            write(0xb25ef020, frame)
            call(read(slot), job)
            assert not read(job+0x1c4)
            assert call('z72_subject_af_take_frame', consumer, pixels, BUFFER, BUFFER+64, 100), name
            assert read(BUFFER+28) == rows
            assert bytes(cpu.mem_read(pixels+short_size-1, full_size-short_size+1)) == b'\x69'+bytes(full_size-short_size)
            # A format transition gives the next frame a distinct epoch.
            write(job+0xbc, 256, 2)
            call(read(slot), job)
            assert not call('z72_subject_af_frame_current', BUFFER, BUFFER+64)
            assert call('z72_subject_af_take_frame', consumer, pixels, BUFFER, BUFFER+64, 100)
            assert read(BUFFER+28) == 256
            write(job+0xbc, rows, 2)
    print('PASS all four detectors consume 384x216 in standby and REC and invalidate old layouts')

    # Wide presets share the same frame, with the AF region clipped to 216 rows.
    write(DISPLAY_STATE, 0x200, 2)
    write(0xb1866d5d, 4, 1)
    write(0xb23cce18, (430 << 16) | 430)
    write(0xb23cce1c, (5504 << 16) | 8256)
    write(job+0x178, 4, 1)
    write(job+0x19a, 50, 2)
    write(job+0x19c, 200, 2)
    for target, subject, name in ((11, 3, 'bird_af'), (12, 6, 'usb_af')):
        assert call('z72_photo_af_select_subject', 1, target, subject)
        call(read(0xb186bdc4), job)
        consumer = read(symbol('z72_'+name)+112)
        assert call('z72_subject_af_take_frame', consumer, pixels, BUFFER, BUFFER+64, 100)
        assert list(struct.unpack('<4I', cpu.mem_read(BUFFER+16, 16))) == [20, 20, width, rows]
    print('PASS movie C1/C2 share the validated luma plane and clamp their own ROI')

    # A real v2 exchange keeps the payload and Q16 coordinates compatible.
    assert select(1, 21)
    write(job+0x178, 6, 1)
    call(read(0xb186bdc4), job)
    packet = BUFFER+128
    write(packet, 12)
    assert call('exchange', 0, packet)
    payload = ptp_data[-1]
    assert len(payload) == 76+full_size
    header = struct.unpack_from('<19I', payload)
    assert header[1:4] == (2, width, 256) and header[13:17] == (0, 0, width, rows)
    assert payload[76+short_size-1:] == b'\x69'+bytes(full_size-short_size)
    for y, expected in ((230, 3), (210, 1)):
        # Q16 y uses the wire canvas, even on the short movie frame.
        fields = (32, 0, 0, header[4], 32768, y*256, 4096, 11264)
        cpu.mem_write(packet, struct.pack('<8I', *fields))
        assert call('exchange', 0, packet)
        assert struct.unpack_from('<I', ptp_data[-1], 28)[0] == expected
    call(read(0xb186bdc4), job)
    assert read(job+0x1c4) == 1
    assert read(job+0x1ca, 2) == 210 and read(job+0x1ce, 2) == 10
    write(job+0xbc, 256, 2)
    call(read(0xb186bdc4), job)
    assert not read(job+0x1c4)
    assert call('exchange', 0, packet)
    assert struct.unpack_from('<I', ptp_data[-1], 28)[0] == 2
    assert select(1, 2)
    print('PASS compatible PTP v2 export, native box clipping and stale result rejection')

    # Exercise the confirmation overlay, with the native palette and beep
    # queue mocked. The AF-C extension must remain silent in movies.
    write(0xb1800008, 0)
    call(read(symbol('z72_afc_feedback')+56))
    owner = 0xb3140000
    write(0xb1862dc4, owner)
    write(0xb23f7edc, 1)
    write(owner+0xeaa8, 1)
    for bank, focus in ((0, 2), (1, 2), (1, 4)):
        switch(bank)
        write(owner+12, focus)
        write(0xb23f7edc+0x25, focus, 1)
        write(0xb181a545, focus, 1)
        write(BUFFER+10, 0x101, 2)
        call('confirm_focus', owner, 1)
        call('focus_overlay', BUFFER)
        assert read(BUFFER+10, 1) == 2
        assert len(beeps) == 1  # Photo confirmation only
        switch(1-bank)
        write(BUFFER+10, 0x101, 2)
        call('focus_overlay', BUFFER)
        assert read(BUFFER+10, 1) == 1

    write(0xb180854c, 0, 1)
    for bank in (0, 1):
        switch(bank)
        write(DISPLAY_STATE, 0x300 if bank else 0, 2)
        call('mf_before_live')
        call('mf_after_live')
        assert call('mf_session')
        switch(1-bank)
        assert not call('mf_session')
    print('PASS focus confirmation, movie beep suppression and manual focus sessions')

    # Bind the two shooting roots in startup order. Use the real profile save
    # and apply callbacks, stubbing only card writes and native widget calls.
    for slot in (267, 268):
        write(0xb20287b8 + 12*slot, BUFFER+128)
    write(BUFFER, 0, 8)
    # Custom Settings is not probed here, so every photo focus row is in the photo root.
    call('z72_placement_init')
    assert call('z72_movie_menu_prepare', BUFFER)
    assert call('z72_photo_menu_prepare', symbol('z72_setup_menu_open'), BUFFER)
    call('z72_setup_menu_publish_choice', read(BUFFER), read(BUFFER+4))
    call('z72_movie_menu_publish')
    call('z72_photo_menu_publish')

    rotation = 0xb2bb720c
    roots = (0xb18556dc, 0xb1852724)
    label = 0x9e5
    labels = {}
    for index, name in enumerate(build_modules.FEATURES):
        labels[name] = label
        label += call('z72_feature_label_count', index)

    def rows(header):
        table = read(header+12)
        return {read(table+28*i): i for i in range(read(header+20, 2))}

    def action(header, index, event):
        events = read(read(header+16)+4*index)
        for offset in range(0, 107*16, 16):
            code = read(events+offset)
            if code == event:
                return read(events+offset+4)
            if code == 0x31a:
                break
        raise AssertionError((hex(header), index, hex(event)))

    photo, movie = map(rows, roots)
    for first, second in (('custom_wide_af', 'movie_wide'), ('subject_boxes', 'movie_af')):
        assert labels['z72_'+first] in photo and labels['z72_'+first] not in movie
        assert labels['z72_'+second] in movie and labels['z72_'+second] not in photo
    linked = ('people_af', 'pet_af', 'unified_af',
              'subject_shield', 'tracking_reacquire', 'non_cpu_focus')
    assert set(photo) & set(movie) & set(labels.values()) == {labels['z72_'+n] for n in linked}

    def open_page(bank, name, event=0x257):
        header = roots[bank]
        index = (photo, movie)[bank][labels['z72_'+name]]
        callback = action(header, index, event)
        assert callback == action(header, index, 0x27d) != 0
        assert not call(callback, 0, 0, 0, 0)
        return read(rotation+40)

    def status(bank, name):
        index = (photo, movie)[bank][labels['z72_'+name]]
        return read(read(roots[bank]+12)+28*index+20)

    for bank, name in enumerate(('custom_wide_af', 'movie_wide')):
        header = open_page(bank, name)
        for row in (1, 1):  # C2, then Subject detection
            assert not call(action(header, row, 0x257), 0, 0, 0, 0)
            header = read(rotation+40)
        assert read(header+20, 2) == 7
        assert not call(action(header, 3+bank, 0x257), 0, 0, 0, 0)
    assert call('wide_subject', 1) == 3 and call('wide_movie_subject', 1) == 4
    print('PASS separate photo and movie C2 editors with all subject choices')

    # Date Stamp owns slot 267. Changing either animal switch must leave it alone.
    assert status(0, 'date_stamp') == 267
    stamp_text = texts[267]
    for name in linked:
        assert open_page(0, name) == open_page(1, name, 0x27d)
    for name in ('subject_shield', 'tracking_reacquire'):
        for bank in (1, 0):
            child = open_page(bank, name)
            assert not call(action(child, 1-bank, 0x257), 0, 0, 0, 0)
            assert status(0, name) == status(1, name) == 0xd1+bank
    print('PASS separate wide and switching pages, six linked focus pages and shared controls')

    def choose(bank, name, old, new, event=0x257):
        switch(1-bank)  # Opening a menu must target that menu even with the selector opposite.
        child = open_page(bank, name, event)
        call(read(read(rotation+16)), rotation)
        assert cursors[-1] == (0x3650 if name == 'people_af' else 0x3652) + old
        return call(action(child, new, event), 0, 0, 0, 0)

    def check_detection(faces, pets):
        for bank in (0, 1):
            switch(bank)
            assert bool(call('people_af_enabled_epoch')) == faces[bank]
            assert call('pet_af_mode') == pets[bank]
            assert status(bank, 'people_af') == 0xd1+faces[bank]
            assert status(bank, 'pet_af') == (0xd1+pets[bank] if bank else 268)
        assert texts[268] == (b'OFF', b'ON')[pets[0]]
        assert texts[267] == stamp_text
        write(SELECTOR, 0)  # The switch is still in progress.
        assert not call('people_af_enabled_epoch') and not call('pet_af_enabled_epoch')

    check_detection((1, 1), (0, 0))
    assert not choose(1, 'people_af', 0, 1)
    assert not choose(0, 'pet_af', 0, 1)
    check_detection((1, 0), (1, 0))
    assert not choose(1, 'pet_af', 0, 1, 0x27d)
    assert not choose(0, 'pet_af', 1, 0)
    assert not choose(1, 'people_af', 1, 0, 0x27d)
    assert not choose(0, 'people_af', 0, 1)
    check_detection((0, 1), (0, 1))
    for name, values in [('people_af', (0, 1)), ('pet_af', (0, 1))]:
        for bank, value in enumerate(values):
            file = read(profile(name, bank))
            assert saved[file] == value
            card[file] = value
    fail_save = True
    assert choose(1, 'pet_af', 1, 0) and choose(1, 'people_af', 0, 1)
    check_detection((0, 1), (0, 1))
    fail_save = False
    assert not choose(1, 'pet_af', 1, 0)
    assert not choose(1, 'people_af', 0, 1)
    assert not choose(0, 'people_af', 1, 0)
    assert not choose(0, 'pet_af', 0, 1)
    check_detection((1, 0), (1, 0))
    print('PASS independent face and animal profiles, menu cursors, switching and failed writes')

    check_occlusion_guard()

    # Reload from a card with all four files, then one with only the two
    # legacy files. The settings loader must keep the existing photo values.
    for name, stems in [('people_af', (b'PEOPLEAF', b'PEOPMOV')), ('pet_af', (b'PETMODE', b'PETMOV'))]:
        for bank, stem in enumerate(stems):
            assert bytes(cpu.mem_read(read(profile(name, bank))+1, 8)).rstrip(b'\0') == stem

    # Reload the opposite pair first: an explicit movie Off overrides the default On.
    previous = card.copy()
    card.update(saved)
    load_module()
    call('z72_modules_register')
    assert call('z72_user_settings_load')
    for bank in (0, 1):
        switch(bank)
        assert bool(call('people_af_enabled_epoch')) == (not bank)
        assert call('pet_af_mode') == (not bank)
    card = previous
    for legacy in (0, 1, 2):
        if legacy == 1:
            for name in ('people_af', 'pet_af'):
                del card[read(profile(name, 1))]
        if legacy:
            card[read(profile('pet_af'))] = legacy  # Both Cat and Dog migrate to On.
        load_module()
        call('z72_modules_register')
        assert call('z72_user_settings_load')
        for bank in (0, 1):
            switch(bank)
            assert bool(call('people_af_enabled_epoch')) == bool(bank)
            assert call('pet_af_mode') == (not bank if legacy else bank)
    print('PASS restoration of separate detector settings and legacy photo-only files')


if __name__ == '__main__':
    image = Path(sys.argv[1]).read_bytes()
    if sha(image) != STOCK_SHA:
        from tools import build
        if not hasattr(build, 'extract_master'):
            raise SystemExit('Expected the original C 1.70 master image')
        image = build.extract_master(image)
    replay(image, occlusion_only='--occlusion-only' in sys.argv[2:])
