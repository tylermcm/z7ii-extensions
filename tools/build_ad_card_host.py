"""Package the four independent-memory card modules for the r5 and r5.1 hosts."""
import argparse
from hashlib import sha256
from pathlib import Path
import re
import struct
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))

from extensions.tools.module import build


DEFAULT_READ_CHUNK_KIB = 256


def build_card_host(*, read_chunk_kib=DEFAULT_READ_CHUNK_KIB):
    sdk = ROOT / 'extensions/sdk'
    host = ROOT / 'host/host.c'
    defines = ('Z72_CARD_LOADER', 'Z72_CARD_DUAL_PRIVATE', 'Z72_CARD_DEV_PAIR',
               f'Z72_READ_CHUNK={read_chunk_kib * 1024}u')
    sources = (host, ROOT / 'host/dev_pair.c', ROOT / 'host/dev_menu.c',
               ROOT / 'tools/usb_gdb/stage.c', ROOT / 'host/dev_restart.c', sdk / 'core/inline_call.c',
               sdk / 'core/runtime.c', sdk / 'settings/extension_settings.c')
    includes = (sdk / 'abi', sdk / 'menu', sdk / 'core', sdk / 'settings', sdk / 'storage',
                ROOT / 'host', ROOT / 'tools/usb_gdb')
    # Keep space for the load failure row and Developer mode on the loader's own Setup menu.
    return build(*sources, target_cpu='cortex-a7', include_dirs=includes, defines=defines,
                 source_flags=((host, ('-DZ72_MENU_EXTRA_ROWS=2',)),))


def stage_companion(files):
    payload = files['Z72SLV.BIN']
    if payload[:4] != b'Z72S' or len(payload) < 128:
        raise ValueError('Invalid published slave image')
    size, image, bss = struct.unpack_from('<III', payload, 12)
    staging_bytes = (len(payload)+63) & ~63
    if size != len(payload) or image+bss+staging_bytes > 15 << 20:
        raise ValueError('Published slave image and file staging must fit in 15 MiB')
    loader, report = build(ROOT / 'host/card_slave.c', ROOT / 'host/slave_loader.c', slave=True)
    files['Z72SMAIN.BIN'] = payload
    files['Z72SLV.BIN'] = loader
    print(f'Companion memory {image+bss} bytes | staging {staging_bytes} bytes | entry '
          f'{report["image_bytes"]+report["bss_bytes"]} bytes')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--baseline', required=True, type=Path)
    parser.add_argument('--modules-dir', required=True, type=Path, help='Directory of freshly built feature images')
    parser.add_argument('--output-dir', required=True, type=Path)
    parser.add_argument('--read-chunk-kib', type=int, choices=(64, 128, 256, 512), default=DEFAULT_READ_CHUNK_KIB,
                        help='Maximum streaming payload per read in the card loader')
    args = parser.parse_args()
    if args.output_dir.exists():
        parser.error('Output directory must be new')

    checksums = dict(line.split(maxsplit=1)[::-1] for line in
                     (args.baseline / 'SHA256SUMS').read_text(encoding='ascii').splitlines())
    feature_images = ('Z72APP.BIN', 'Z72SLV.BIN')
    names = (*feature_images, 'Z72NPCAL.BIN', *(f'SHUTTER{i}.WAV' for i in range(1, 6)), 'LICENSE')
    files = {}
    for name in names:
        if name in feature_images:
            files[name] = (args.modules_dir / name).read_bytes()
        else:
            data = (args.baseline / name).read_bytes()
            if sha256(data).hexdigest() != checksums.get(name):
                raise ValueError(f'Published baseline checksum mismatch for {name}')
            files[name] = data

    header = (ROOT / 'extensions/sdk/core/version.h').read_text(encoding='utf-8-sig')
    version = re.search(r'^#define\s+Z72_MODULE_VERSION\s+"([^"]+)"', header, re.MULTILINE)
    if not version:
        raise ValueError('Missing Z72_MODULE_VERSION in the source tree')
    files['VERSION'] = (version[1] + '\n').encode('ascii')
    files['NOTICE'] = (ROOT / 'NOTICE').read_text(encoding='utf-8').encode('utf-8')
    licenses = ROOT / 'extensions/plugins/android_mta/third_party'
    for name in ('LICENSE-BearSSL.txt', 'LICENSE-Menu-Font.txt'):
        files[name] = (licenses / name).read_text(encoding='utf-8').encode('utf-8')

    files['Z72MAIN.BIN'] = files.pop('Z72APP.BIN')
    stage_companion(files)
    loader, report = build_card_host(read_chunk_kib=args.read_chunk_kib)
    files['Z72APP.BIN'] = loader
    files['README.md'] = (ROOT / 'docs/card-installation.md').read_bytes()
    args.output_dir.mkdir()
    hashes = []
    for name, data in sorted(files.items()):
        (args.output_dir / name).write_bytes(data)
        if name.isascii():
            hashes.append(f'{sha256(data).hexdigest()}  {name}')
    (args.output_dir / 'SHA256SUMS').write_text('\n'.join(hashes)+'\n', encoding='ascii', newline='\n')
    print(f'{args.output_dir} | {files["VERSION"].decode().strip()} | card loader BSS {report["bss_bytes"]} bytes')


if __name__ == '__main__':
    main()
