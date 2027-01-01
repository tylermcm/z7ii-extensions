"""Read-only access to files and directories on either camera card."""
import json
from pathlib import Path, PureWindowsPath
import struct
import time

from usb_scheduler import progress, usb_operation
from z72_log import OPCODE, display

PATH_PART, FILE_RANGE, DIRECTORY = 5, 6, 7
BLOCK = 65536
REPLY = struct.Struct('<4s11I16x')
ENTRY = struct.Struct('<BBQ14s')


def card_path(value, drive):
    value = value.replace('/', '\\')
    if value[1:2] == ':':
        drive, value = value[0].upper(), value[2:]
    if drive not in ('A', 'B') or value.startswith('\\\\'):
        raise RuntimeError('Use A:/ or B:/ followed by a path on the card.')
    parts = value.strip('\\').split('\\') if value.strip('\\') else []
    for part in parts:
        if part in ('', '.', '..') or any(ord(c) < 32 or c in ':*?' for c in part):
            raise RuntimeError('Invalid card path component.')
    return drive + ':\\' + '\\'.join(parts)


def request(camera, action, *params):
    progress('read card directory' if action == DIRECTORY else 'read card file')
    try:
        raw = camera.request(OPCODE, (action, *params), data_in=True)
    except RuntimeError as error:
        raise RuntimeError(f'USB file access failed. Check Developer mode and the active pair. {error}') from error
    if len(raw) < REPLY.size:
        raise RuntimeError('Truncated USB file header.')
    magic, version, status, op, index, _, size, offset, size_hi, offset_hi, count, more = REPLY.unpack_from(raw)
    if (magic, version, op, index) != (b'Z7DL', 1, action, params[0]):
        raise RuntimeError('Unexpected USB file reply.')
    if status:
        raise RuntimeError('Card path not found.' if status == 1 else f'Card I/O failed (status {status}).')
    if count > BLOCK or len(raw) != REPLY.size + count or more > 1:
        raise RuntimeError('Invalid USB file payload length.')
    return size | (size_hi << 32), offset | (offset_hi << 32), more, raw[REPLY.size:]


def select(camera, path):
    data = path.encode('utf-8') + b'\0'
    if len(data) > 256:
        raise RuntimeError('Camera paths are limited to 255 encoded bytes.')
    for pos in range(0, len(data), 12):
        words = struct.unpack('<3I', data[pos:pos + 12].ljust(12, b'\0'))
        request(camera, PATH_PART, pos, *words)


def block(camera, pos, length):
    size, offset, _, data = request(camera, FILE_RANGE, pos & 0xffffffff, pos >> 32, length)
    if offset != pos or len(data) != min(length, max(0, size - pos)):
        raise RuntimeError('File offset or byte count mismatch.')
    return size, data


def directory(camera, path):
    select(camera, path.rstrip('\\') + '\\')
    entries = {}
    start = 0
    while True:
        count, _, more, data = request(camera, DIRECTORY, start, 0, 0)
        pos = 0
        for _ in range(count):
            if len(data) - pos < ENTRY.size:
                raise RuntimeError('Incomplete directory entry.')
            flags, length, size, alias = ENTRY.unpack_from(data, pos)
            pos += ENTRY.size
            short = alias.split(b'\0', 1)[0].decode('ascii', 'replace')
            name = data[pos:pos + length * 2].decode('utf-16-le') if length else short
            pos += length * 2
            if name in ('.', '..'):
                continue
            if not name or name in entries or any(c in name for c in '/\\:\0'):
                raise RuntimeError('Invalid or changing card directory.')
            entries[name] = {'directory': bool(flags & 16), 'bytes': size}
            if short and short != name:
                entries[name]['alias'] = short
        if pos != len(data) or (more and not count):
            raise RuntimeError('Invalid directory page.')
        start += count
        if not more:
            return entries


def download(camera, path, dest, folder):
    if folder:
        entries = directory(camera, path)
        dest.mkdir()
        total = 0
        for name, info in entries.items():
            if PureWindowsPath(name).is_reserved() or name.endswith((' ', '.')):
                raise RuntimeError(f'Unsafe local filename: {name!r}')
            child = path.rstrip('\\') + '\\' + name
            total += download(camera, child, dest / name, info['directory'])
        return total
    select(camera, path)
    size, data = block(camera, 0, BLOCK)
    with dest.open('xb') as stream:
        try:
            stream.write(data)
            while stream.tell() < size:
                current, data = block(camera, stream.tell(), BLOCK)
                if current != size:
                    raise RuntimeError('File changed during download.')
                stream.write(data)
        except BaseException:
            stream.close()
            dest.unlink()
            raise
    return size


def render(data, offset, hex_view):
    if hex_view or any(b < 9 or 13 < b < 32 for b in data):
        return '\n'.join(f'{offset+i:08x}  {data[i:i+16].hex(" ")}' for i in range(0, len(data), 16))
    return display(data)


def run(args, camera_type, boot_status):
    folder = args.list or args.path.endswith(('/', '\\', ':'))
    if args.offset < 0 or args.offset >= 1 << 63 or not 1 <= args.length <= BLOCK:
        raise RuntimeError('Use a nonnegative byte offset and a length of 1 to 65536.')
    if (folder or args.download) and (args.hex or args.offset or args.length != 4096):
        raise RuntimeError('Byte range and hex options apply to file previews only.')
    if args.download:
        if args.download.exists():
            raise RuntimeError('Choose a new local file or directory.')
        args.download.parent.mkdir(parents=True, exist_ok=True)
    previous = initial = None
    while True:
        with usb_operation('USB card download' if args.download else 'USB card view'):
            state = boot_status()
            if state['queued'] or not state['main_ready'] or not state['slave_ready'] or (initial and initial != state):
                raise RuntimeError(f'Camera busy or package changed: {state}')
            initial = state
            path = card_path(args.path, state['card'])
            with camera_type() as camera:
                if args.download:
                    result = download(camera, path, args.download, folder)
                elif folder:
                    result = directory(camera, path)
                else:
                    select(camera, path)
                    pos = args.offset
                    if args.follow:
                        size, _ = block(camera, 0, 0)
                        pos = max(args.offset, size - args.length)
                    size, data = block(camera, pos, args.length)
                    result = (size, pos, data)
        if args.download:
            print(json.dumps({'path': path, 'saved': str(args.download), 'bytes': result}))
        elif previous != result:
            if args.follow:
                print(time.strftime('--- %Y-%m-%d %H:%M:%S ---'), path, flush=True)
            if folder:
                print(json.dumps(result, indent=2, ensure_ascii=False), flush=True)
            else:
                print(f'{path} ({size} bytes, offset {pos})')
                print(render(data, pos, args.hex), flush=True)
        if not args.follow:
            return 0
        previous = result
        time.sleep(1)
