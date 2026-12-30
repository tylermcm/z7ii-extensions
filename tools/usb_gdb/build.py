"""Build the paired Z 7II USB GDB development modules and matching symbols."""

import argparse
from pathlib import Path
from shutil import copy2, copyfile
import sys
from tempfile import TemporaryDirectory


HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT))
from extensions.tools.module import build


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir', type=Path, required=True)
    args = parser.parse_args()
    out = args.output_dir
    names = ('module.c', 'slave.c', 'worker.c', 'checkpoint.S', 'debug.h')
    units = {name: (HERE / name).as_posix() for name in names}
    flags = ('-g', '-fdebug-compilation-dir=.', f'-fdebug-prefix-map={HERE.as_posix()}=.')
    sdk = ROOT / 'extensions' / 'sdk'
    with TemporaryDirectory(prefix='z72-gdb-symbols-') as scratch:
        images = []
        for name, entry, slave in (('Z72APP', 'module.c', False), ('Z72SLV', 'slave.c', True)):
            elf = Path(scratch) / f'{name}.elf'
            sources = (units[entry], units['worker.c'], units['checkpoint.S'])
            source_flags = ((sources[0], flags), (sources[1], (*flags, '-Og', '-fno-omit-frame-pointer')),
                            (sources[2], flags))
            binary, report = build(*sources, target_cpu='cortex-a7', slave=slave,
                                   include_dirs=(sdk / 'abi', sdk / 'core', sdk / 'storage', sdk / 'menu'),
                                   source_flags=source_flags, defines=('Z72_MENU_EXTRA_ROWS=2',), elf_output=elf)
            images.append((name, binary, report, elf))
        out.mkdir(parents=True, exist_ok=False)
        pc = out / 'PC'
        (pc / 'source').mkdir(parents=True)
        for name, binary, report, elf in images:
            (out / f'{name}.BIN').write_bytes(binary)
            copyfile(elf, pc / elf.name)
            print(f'{name}.BIN {len(binary)} bytes, BSS {report["bss_bytes"]} bytes')
        copyfile(HERE / 'bridge.py', pc / 'bridge.py')
        for name in ('z72_usb.py', 'z72_wpd.py', 'usb_scheduler.py'):
            copyfile(ROOT / 'tools' / name, pc / name)
        copyfile(HERE / 'README.md', out / 'README.md')
        for unit in map(Path, units.values()):
            copy2(unit, pc / 'source' / unit.name)


if __name__ == '__main__':
    main()
