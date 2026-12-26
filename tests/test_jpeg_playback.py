# SPDX-License-Identifier: MIT
"""Playback uses the real size of a cropped full-size JPEG inside a NEF. Compiled for ARM, no firmware bytes."""
from pathlib import Path
import struct
import sys
import unittest
from unicorn import Uc, UC_ARCH_ARM, UC_MODE_THUMB, UC_HOOK_CODE
from unicorn.arm_const import (UC_ARM_REG_CPSR, UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_R0, UC_ARM_REG_SP,
                               UC_CPU_ARM_CORTEX_A15)

sys.path.insert(0, str(Path(__file__).resolve().parent / 'live_zoom'))
import arm_build

FILE, VIEW, RECORD = 0xb1001000, 0xb1002000, 0xb1003000
SIZE_QUERY, FULL, MEDIUM, SMALL = 0x1055dd58, 1, 5, 6
# The entry stubs continue in native code, which later pops these registers and the return address.
CONTINUED = {0x1055f0ba: 10, 0x1056587a: 6}
SIZES = {(8256, 5504): ((5952, 3968), (4032, 2688)), (8256, 4640): ((5952, 3344), (4032, 2264)),
         (5408, 3600): ((3872, 2576), (2720, 1808))}


def setUpModule():
    arm_build.Program.build({
        'playback': '''#include "../plugins/photo_xpan/jpeg_playback.c"
u32 test_size(u32 file) { return playback_size((u8 *)file); }
u32 test_decode(u32 file) { return playback_decode((u8 *)file); }
void test_ready(void) { ready=1; }
''',
        'stubs': '''#include "features.h"
int z72_inline_entry_install(const z72_u32 *site,z72_u32 target);
int z72_inline_entry_install(const z72_u32 *site,z72_u32 target) { (void)site; (void)target; return 1; }
const struct z72_feature *const z72_feature_registry[]={0};
'''}, ('test_size', 'test_decode', 'test_ready'), 1)


class Camera(arm_build.Program):
    def __init__(self, embedded):
        self.uc, self.embedded = Uc(UC_ARCH_ARM, UC_MODE_THUMB), embedded
        self.uc.ctl_set_cpu_model(UC_CPU_ARM_CORTEX_A15)
        for address, size in ((arm_build.BASE, 0x100000), (arm_build.STACK - 0x100000, 0x200000),
                              (arm_build.STOP, 0x1000), (0x10000000, 0x1000000), (0xb1000000, 0x100000)):
            self.uc.mem_map(address, size)
        for address, data in self.image:
            self.uc.mem_write(address, data)
        self.uc.hook_add(UC_HOOK_CODE, self.stand_in, begin=0x10000000, end=0x10ffffff)

    def stand_in(self, uc, address, size, user):
        kind, _, _, out = [uc.reg_read(UC_ARM_REG_R0 + i) for i in range(4)]
        back = uc.reg_read(UC_ARM_REG_LR)
        if address == SIZE_QUERY:
            uc.mem_write(out, struct.pack('<2H', *{FULL: self.embedded, MEDIUM: (1620, 1080)}.get(kind, (640, 424))))
            uc.reg_write(UC_ARM_REG_R0, 0)
        else:
            sp, count = uc.reg_read(UC_ARM_REG_SP), CONTINUED[address]
            back, = struct.unpack('<I', uc.mem_read(sp + 4 * (count - 1), 4))
            uc.reg_write(UC_ARM_REG_SP, sp + 4 * count)
        uc.reg_write(UC_ARM_REG_PC, back)
        uc.reg_write(UC_ARM_REG_CPSR, uc.reg_read(UC_ARM_REG_CPSR) | 0x20)

    def zoom_in(self, stock):
        """A NEF for which the camera assumes the stock size; returns the sizes it uses then."""
        self.call('test_ready')
        self.uc.mem_write(FILE, struct.pack('<IBBH', 0x11, 1, 0, 0))
        self.uc.mem_write(FILE + 0xc, struct.pack('<I', VIEW))
        self.uc.mem_write(FILE + 0x1c, struct.pack('<I', RECORD))
        self.uc.mem_write(VIEW + 0x398, struct.pack('<2H', *stock))
        self.uc.mem_write(RECORD, struct.pack('<4I', 1, 1, *stock))
        self.call('test_size', FILE)
        self.call('test_decode', FILE)
        return struct.unpack('<2H', self.uc.mem_read(VIEW + 0x398, 4)), struct.unpack('<2I', self.uc.mem_read(RECORD + 8, 8))


class PlaybackSizeTests(unittest.TestCase):
    def test_teleconverter_crops_are_recognized(self):
        for stock, crops in SIZES.items():
            for crop in crops:
                with self.subTest(stock=stock, crop=crop):
                    self.assertEqual(Camera(crop).zoom_in(stock), (crop, crop))

    def test_other_sizes_are_left_alone(self):
        for stock in SIZES:
            for embedded in (stock, (6192, 4128), (4128, 2752)):
                with self.subTest(stock=stock, embedded=embedded):
                    self.assertEqual(Camera(embedded).zoom_in(stock), (stock, stock))


if __name__ == '__main__':
    unittest.main()
