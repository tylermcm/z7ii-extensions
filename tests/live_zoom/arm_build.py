# SPDX-License-Identifier: MIT
"""Compile extension sources with small test units for ARM and call them in Unicorn. No firmware bytes."""
from pathlib import Path
import struct
import subprocess
import tempfile
from unicorn.arm_const import UC_ARM_REG_CPSR, UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_R0, UC_ARM_REG_SP

ROOT = Path(__file__).resolve().parents[2]
SDK = ROOT / 'extensions/sdk'
BASE, STACK, STOP = 0x20000000, 0x30000000, 0x31000000


class Program:
    """Subclasses build once, create self.uc and list native stand-ins in self.native."""
    image = symbols = None

    @classmethod
    def build(cls, units, exports, features):
        flags = ['--target=arm-none-eabi', '-mcpu=cortex-a9', '-mthumb', '-mfloat-abi=soft', '-Os', '-ffreestanding',
                 '-fno-builtin', '-fno-stack-protector', '-Wall', '-Wextra', '-Werror', '-Wno-unused-function',
                 *(f'-I{path}' for path in sorted(SDK.iterdir()) if path.is_dir())]
        with tempfile.TemporaryDirectory() as folder:
            Path(folder, 'feature_registry.h').write_text(f'#define Z72_FEATURE_COUNT {features}u\n')
            jobs, objects = [], []
            for name, text in units.items():
                source, out = Path(folder, name + '.c'), Path(folder, name + '.o')
                source.write_text(text)
                objects.append(str(out))
                jobs.append(subprocess.Popen(['clang', *flags, f'-I{folder}', '-iquote', str(ROOT / 'extensions/tools'),
                                              '-ffunction-sections', '-fdata-sections', '-c', str(source), '-o', str(out)]))
            if any([job.wait() for job in jobs]):
                raise RuntimeError('fixture does not compile')
            elf = Path(folder, 'test.elf')
            subprocess.run(['ld.lld', '-Ttext', hex(BASE), '--gc-sections', '-e', exports[0], '-z', 'max-page-size=4096',
                            *(f'--undefined={n}' for n in exports), *objects, '-o', str(elf)], check=True)
            data = elf.read_bytes()
        offset = struct.unpack_from('<I', data, 0x20)[0]
        size, count = struct.unpack_from('<HH', data, 0x2e)
        sections = [struct.unpack_from('<10I', data, offset + i * size) for i in range(count)]
        cls.image, cls.symbols = [], {}
        for s in sections:
            if s[2] & 2 and s[1] != 8 and s[5]:
                cls.image.append((s[3], data[s[4]:s[4] + s[5]]))
            if s[1] == 2:
                names = data[sections[s[6]][4]:]
                for at in range(s[4], s[4] + s[5], 16):
                    name, value = struct.unpack_from('<II', data, at)
                    cls.symbols[names[name:names.index(b'\0', name)].decode()] = value

    def _native(self, uc, address, size, user):
        regs = [uc.reg_read(UC_ARM_REG_R0 + i) for i in range(4)]
        uc.reg_write(UC_ARM_REG_R0, self.native[address](regs) & 0xffffffff)
        back = uc.reg_read(UC_ARM_REG_LR)  # memcpy is ARM code, its callers are Thumb
        uc.reg_write(UC_ARM_REG_CPSR, uc.reg_read(UC_ARM_REG_CPSR) | 0x20)
        uc.reg_write(UC_ARM_REG_PC, back)

    def call(self, name, *args):
        for i, value in enumerate(args):
            self.uc.reg_write(UC_ARM_REG_R0 + i, value & 0xffffffff)
        self.uc.reg_write(UC_ARM_REG_SP, STACK)
        self.uc.reg_write(UC_ARM_REG_LR, STOP | 1)
        self.uc.emu_start(self.symbols[name] | 1, STOP, count=20_000_000)
        assert self.uc.reg_read(UC_ARM_REG_PC) == STOP, name + ' did not return'
        return self.uc.reg_read(UC_ARM_REG_R0)

    def byte(self, address, value): self.uc.mem_write(address, bytes([value]))
    def get(self, name): return self.peek(self.symbols[name])
    def set(self, name, value): self.poke(self.symbols[name], value)
