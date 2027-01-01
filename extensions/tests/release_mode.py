# SPDX-License-Identifier: MIT
"""Replay release-mode changes with the ARM module, Unicorn 2 and an in-memory card.

Run python -B extensions/tests/release_mode.py with the module build tools on PATH.
Pass the original eg1840_mas_01700.bin to replay native selector code.
"""
from pathlib import Path
import struct
import sys

from unicorn import Uc, UC_ARCH_ARM, UC_HOOK_CODE, UC_MODE_THUMB
from unicorn.arm_const import (UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_R0,
                               UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_SP)

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from extensions import build_modules

BASE, STOP = 0x20000000, 0x30010000
TIMER, MODE, SPEED, DELAY = 8, 0x209, 0x20a, 0x111b
SINGLE = {TIMER: 0, MODE: 0}
TIMERS = [{TIMER: 1, DELAY: i} for i in range(4)]
BURSTS = [{TIMER: 0, MODE: 1, SPEED: i} for i in range(3)]


class Camera:
    def __init__(self):
        packed, info = build_modules.build()
        image = bytearray(packed[64:64 + info['image_bytes']])
        for offset in info['relocations']:
            pointer, = struct.unpack_from('<I', image, offset)
            struct.pack_into('<I', image, offset, BASE + pointer)
        self.symbols = {name: BASE + offset for name, offset in info['symbols'].items()}
        # Run the normal settings dispatcher with only the release profile.
        self.registry = struct.pack(f'<{len(build_modules.FEATURES)}I', *(
            self.symbols[name] if name == 'z72_release_mode' else 0x30000000 for name in build_modules.FEATURES))
        self.image = bytes(image)
        self.card = {}

    def call(self, name, r0=0, r1=0, r2=0):
        self.cpu.reg_write(UC_ARM_REG_R0, r0)
        self.cpu.reg_write(UC_ARM_REG_R1, r1)
        self.cpu.reg_write(UC_ARM_REG_R2, r2)
        self.cpu.reg_write(UC_ARM_REG_SP, STOP - 16)
        self.cpu.reg_write(UC_ARM_REG_LR, STOP + 1)
        self.cpu.emu_start(self.symbols[name], STOP, count=100000)
        assert self.cpu.reg_read(UC_ARM_REG_PC) == STOP
        return self.cpu.reg_read(UC_ARM_REG_R0)

    def boot(self, dial=0, stock=None):
        self.dial, self.now, self.writes = dial, 0, 0
        self.owned = self.read_only = False
        self.properties = {**SINGLE, SPEED: 0, DELAY: 2}
        self.cpu = cpu = Uc(UC_ARCH_ARM, UC_MODE_THUMB)
        for start, size in [(BASE, 12 << 20), (0x30000000, 0x20000),
                            (0x10000000, 0x700000), (0xb1800000, 0x1000000),
                            (0xb2bb0000, 0x10000)]:  # Setup page, no active widgets
            cpu.mem_map(start, size)
        cpu.mem_write(BASE, self.image)
        cpu.mem_write(self.symbols['z72_feature_registry'], self.registry)  # z72_modules_register() fills it
        cpu.mem_write(0xb181d3a4, bytes([1]))  # LCD
        cpu.mem_write(0xb23f6a80, bytes([2]))  # Capture idle

        def service(cpu, address, size, function):
            result = function(cpu.reg_read(UC_ARM_REG_R0), cpu.reg_read(UC_ARM_REG_R1))
            cpu.reg_write(UC_ARM_REG_R0, result)
            cpu.reg_write(UC_ARM_REG_PC, cpu.reg_read(UC_ARM_REG_LR))

        def slot():
            return int.from_bytes(cpu.mem_read(cpu.reg_read(UC_ARM_REG_SP), 4), 'little')

        def load(file, dest, index=0):
            if cpu.mem_read(file + 1, 7) == b'RELAUTO':
                index = 'auto'
            if index not in self.card:
                return 0
            cpu.mem_write(dest, self.card[index])
            return 1

        def save(file, src):
            self.writes += 1
            if self.read_only:
                return 0
            index = 'auto' if cpu.mem_read(file + 1, 7) == b'RELAUTO' else slot()
            self.card[index] = bytes(cpu.mem_read(src, 4))
            return 1

        def set_property(key, value):
            assert key in self.properties
            self.properties[key] = value
            return 0

        self.commits = 0
        self.move = None

        def confirm(*_):
            self.commits += 1
            if self.move:
                index = int.from_bytes(cpu.mem_read(0xb1824570, 4), 'little')
                self.properties.update([SINGLE, *BURSTS, {TIMER: 1}][index])
            return 1

        services = {
            0x10603c7e: confirm,
            0x10586c42: lambda *_: self.move() or 42,
            0x105c1638: lambda *_: self.move() or 42,
            0x1063c7e0: lambda key, value: int(set_property(key, value) == 0),
            self.symbols['z72_inline_call_install']: lambda *_: 1,
            0x1063c7d4: lambda *_: self.dial,
            0x1062e59c: lambda *_: self.now,
            0x1022cfa6: lambda *_: 0,
            0x10100490: lambda key, _: self.properties[key],
            0x106342de: set_property,
            self.symbols['z72_photo_capture_owned']: lambda *_: int(self.owned),
            self.symbols['extension_settings_module_drive']: lambda *_: ord('B'),
            self.symbols['extension_settings_load_record']: load,
            self.symbols['extension_settings_slot_exists']: lambda index, _: int(index in self.card),
            self.symbols['extension_settings_read_slot']: lambda f, p: load(f, p, slot()),
            self.symbols['extension_settings_write_slot']: save,
        }
        if stock:
            # Execute the camera's button dispatcher, key table, cursor setter
            # and release commit. Stub timers, display painting and touch hardware.
            cpu.mem_map(0x10700000, 0x1e00000)
            cpu.mem_write(0x10020000, stock)
            cpu.mem_write(0xb1823444, bytes(cpu.mem_read(0x123bd3d8, 4)))
            cpu.mem_write(0xb18233bc, b'\x03\x01\x1e')
            cpu.mem_write(0xb18233c8, struct.pack('<I', 1))
            cpu.mem_write(0xb18241dc, b'\x01')
            cpu.mem_write(0xb18241ec, bytes(cpu.mem_read(0x123be180, 4)))
            cpu.mem_write(0xb203250c, struct.pack('<I', 5))
            del services[0x10586c42], services[0x10603c7e]
            def touch(route, widget):
                cpu.mem_write(route, struct.pack('<I', 0x30002000))
                cpu.mem_write(widget, struct.pack('<I', 0x30002100))
                cpu.mem_write(0x30002008, b'\x01')
                return 0
            services[0x10623520] = touch
            services[0x1061133c] = lambda _, p: cpu.mem_write(p, struct.pack('<II', 0, 4)) or 0
            services[0x10602576] = lambda *_: 5
            for addr in (0x10623146, 0x10633e3e, 0x10633fa6, 0x10633e04, 0x10586316,
                         0x104a96fe, 0x10601be0, 0x106021a2, 0x106047cc, 0x10603bbe, 0x10610f18):
                services[addr] = lambda *_: 0
        for address, function in services.items():
            cpu.hook_add(UC_HOOK_CODE, service, function, address & ~1, address & ~1)
        assert self.call('z72_user_settings_load')
        cpu.mem_write(self.symbols['pending_hooks'], bytes(4))  # Skip native reset hooks.

    def update(self, ms=110):
        self.now += ms
        self.call('z72_user_settings_update')


def test_auto(camera):
    camera.boot()
    cpu = camera.cpu

    def word(addr, value):
        cpu.mem_write(addr, struct.pack('<I', value))

    word(0xb1823444, 0x10586c43)
    camera.call('install_release_hooks')
    camera.symbols['gui'] = int.from_bytes(cpu.mem_read(0xb1823444, 4), 'little')
    word(0xb1821a14, 0x105c13cd)
    word(0xb1821a18, 0x105c1517)
    word(0xb1821a1c, 0x105c1639)
    word(0xb1821a24, 0x105c0a19)
    assert camera.call('z72_i_menu_prepare')
    camera.call('z72_i_menu_publish')
    camera.symbols['i_gui'] = int.from_bytes(cpu.mem_read(0xb1821a1c, 4), 'little')
    word(0xb20327b4, 0x2e)
    word(0xb1821b18, 0x10)
    word(0xb202f728 + 4 * 0x10, 0xb1823430)

    def move(index, expected, change=None):
        def native():
            word(0xb1824570, index)
            if change:
                word(*change)
        camera.move = native
        before = camera.commits
        assert camera.call(dispatch, 2) == 42
        assert camera.commits == before + expected

    dispatch = 'gui'
    camera.call('load_auto_apply')
    move(1, 0)
    camera.read_only = True
    assert not camera.call('release_auto_apply_save', 1)
    assert not camera.call('release_auto_apply_enabled')
    camera.read_only = False
    assert camera.call('release_auto_apply_save', 1)
    assert camera.card['auto'] == struct.pack('<I', 1)
    camera.call('load_auto_apply')
    move(1, 0)
    for index in (2, 3, 4, 0, 1):
        move(index, 1)
        assert [SINGLE, *BURSTS, TIMERS[2]][index].items() <= camera.properties.items()
    move(2, 0, (0xb20327b4, 0x2f))  # Details
    move(1, 0)
    dispatch = 'i_gui'
    word(0xb20327b4, 0x2e)
    word(0xb1821b18, 3)
    word(0xb202f728 + 4 * 3, 0xb1821a08)
    move(2, 1)
    camera.owned = True
    move(3, 0)
    camera.owned = False
    move(2, 0, (0xb1821b18, 0))
    word(0xb1821b18, 3)
    word(0xb25519b8, 1)
    move(1, 0)
    word(0xb25519b8, 0)
    assert camera.call('release_auto_apply_save', 0) and camera.card['auto'] == bytes(4)
    move(2, 0)
    print('PASS release selector, native return, details, exit, capture and movie contexts')


def test_stock(camera, path):
    from tools import build

    stock = Path(path).read_bytes()
    if build.sha(stock) != build.STOCK_SHA:
        if not hasattr(build, 'extract_master'):
            raise SystemExit('Expected the original C 1.70 master image')
        stock = build.extract_master(stock)
    camera.boot(stock=stock)
    cpu = camera.cpu
    camera.call('install_release_hooks')
    camera.symbols['adjust'] = int.from_bytes(cpu.mem_read(0xb1823444, 4), 'little')
    assert camera.symbols['adjust'] != 0x10586c43
    cpu.mem_write(0xb1821b18, b'\x11')
    cpu.mem_write(0xb202f728 + 4 * 0x11, struct.pack('<I', 0xb1823430))
    cpu.mem_write(0xb20327b4, b'\x2e\x00\x05\x00')
    camera.card['auto'] = struct.pack('<I', 1)
    camera.call('load_auto_apply')
    for key, mode in [(2, BURSTS[0]), (0x42, BURSTS[1]), (2, BURSTS[2]),
                      (0x41, BURSTS[1]), (0x50, TIMERS[2]), (3, BURSTS[2])]:
        camera.call('adjust', key)
        assert mode.items() <= camera.properties.items(), (key, mode, camera.properties)
    print('PASS C 1.70 native adjustment dispatch, directions, dial, touch and property writes')


def main():
    camera = Camera()
    test_auto(camera)
    if len(sys.argv) > 1:
        test_stock(camera, sys.argv[1])
    camera.card.clear()
    choices = [SINGLE, *BURSTS, *TIMERS]
    for saved in choices:
        camera.boot()
        camera.update()
        camera.properties.update(saved)
        camera.update()
        for native in choices:
            camera.boot()
            camera.properties.update(native)
            camera.update()
            assert saved.items() <= camera.properties.items(), (saved, native, camera.properties)
            camera.update()
            assert camera.writes == 0

    # A legacy return value must not take over at boot. U slots still use it.
    camera.card = {0: struct.pack('<I', 4), 1: struct.pack('<I', 3)}
    camera.boot()
    camera.update()
    assert SINGLE.items() <= camera.properties.items()
    camera.properties.update(TIMERS[0])
    camera.update()
    regular = camera.card.copy()
    camera.dial = 7
    camera.properties[DELAY] = 3
    camera.update()
    assert BURSTS[1].items() <= camera.properties.items()
    camera.properties.update(SINGLE)
    camera.update()
    camera.dial = 0
    camera.update()
    assert TIMERS[0].items() <= camera.properties.items() and camera.card == regular

    # No snapshot of a temporary capture override or a pending boot restore.
    camera.boot()
    camera.owned = True
    camera.update()
    assert camera.properties[TIMER] == 0 and not camera.writes
    camera.owned = False
    camera.update()
    assert TIMERS[0].items() <= camera.properties.items()
    camera.owned = True
    camera.properties.update(BURSTS[2])
    camera.update()
    assert not camera.writes
    camera.owned = False
    camera.properties.update(SINGLE)
    camera.read_only = True
    camera.update()
    camera.read_only = False
    camera.update()
    assert camera.writes == 1 and camera.card == regular
    camera.update(1000)
    assert camera.writes == 2
    camera.boot()
    camera.properties.update(TIMERS[1])
    camera.update()
    assert SINGLE.items() <= camera.properties.items()

    # A failed write on the way into U must still leave a return value in RAM.
    camera.properties.update(BURSTS[1])
    camera.read_only = True
    camera.dial = 7
    camera.update()
    camera.read_only = False
    camera.properties.update(SINGLE)
    camera.dial = 0
    camera.update()
    assert BURSTS[1].items() <= camera.properties.items()
    camera.update(1100)
    camera.boot()
    camera.update()
    assert BURSTS[1].items() <= camera.properties.items()

    # Photo effects temporarily replace a burst with Single frame.
    camera.cpu.mem_write(camera.symbols['saved_release'] + 4, struct.pack('<I', 2))
    camera.properties.update(SINGLE)
    camera.update()
    assert not camera.writes
    print('PASS 64 startup combinations, legacy records, U slots, busy capture and write retry')

    # C 1.70 leaves CH+ in the release properties while property 8 selects
    # the self-timer. A native clear exposes CH+ without a dial operation.
    camera.card = {0: struct.pack('<I', 0x104)}
    camera.boot(3)
    camera.call('install_release_hooks')
    camera.update()
    assert BURSTS[2].items() <= camera.properties.items()
    camera.properties.update(TIMERS[0])
    camera.call('confirm_release')
    camera.update()
    assert camera.card[0] == struct.pack('<I', 0x105)
    camera.properties[TIMER] = 0
    camera.update()
    assert camera.card[0] == struct.pack('<I', 0x105) and camera.writes == 1
    camera.boot(3)
    camera.call('install_release_hooks')
    camera.properties.update(BURSTS[2])
    camera.update()
    assert TIMERS[0].items() <= camera.properties.items()
    camera.properties[TIMER] = 0
    camera.update()
    assert TIMERS[0].items() <= camera.properties.items() and not camera.writes
    camera.call('dial_release', TIMER, 0)
    camera.update()
    assert camera.card[0] == struct.pack('<I', 0x104)
    camera.properties.update(TIMERS[3])
    camera.call('confirm_release')
    camera.properties[TIMER] = 0
    camera.update()
    assert camera.card[0] == struct.pack('<I', 0x108)
    camera.properties.update(SINGLE)
    camera.call('confirm_release')
    camera.update()
    assert camera.card[0] == struct.pack('<I', 0x101)
    print('PASS H+ timer persistence, late reset and explicit dial/menu cancellation')


if __name__ == '__main__':
    main()
