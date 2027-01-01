"""Read the combined module's diagnostics and saved E6 exception records."""
import json
import struct
import time

from usb_scheduler import progress, usb_operation

OPCODE = 0x94E6
SNAPSHOT, EXPORT, LIST, READ = range(1, 5)
HEADER = struct.Struct('<4s7I32x')
CHUNK = 16384
DIAGNOSTICS = 3 * CHUNK  # LOG_BYTES in extensions/plugins/diagnostics/export.c
SOURCES = ('diagnostics', 'master', 'slave')
STEMS = ('Z72DG', 'EXMAS', 'EXSLA')


def read(camera, action, index=0, kind=0):
    data = bytearray()
    length = None
    while True:
        offset = len(data)
        progress(f'log {STEMS[kind]} offset {offset}')
        try:
            raw = camera.request(OPCODE, (action, index, kind, offset), data_in=True)
        except RuntimeError as exc:
            if str(exc) in ('PTP 0x94E6 returned 0x2005.', 'Unexpected MTP reply size 0.'):
                raise RuntimeError('USB log unavailable. Check Developer mode and the running feature pair.') from exc
            raise
        if len(raw) < HEADER.size:
            raise RuntimeError('Truncated USB log header.')
        magic, version, status, op, number, source, total, pos = HEADER.unpack_from(raw)
        if ((magic, version, op, source, pos) != (b'Z7DL', 1, action, kind, offset)
                or number >= 1000 or (action != EXPORT and number != index)):
            raise RuntimeError('Unexpected USB log response.')
        if status == 1:
            if offset:
                raise RuntimeError('Log disappeared during transfer.')
            return number, None
        if status:
            raise RuntimeError({2: 'Log I/O failed. Check the startup card.', 3: 'Diagnostic buffer overflow.',
                                4: 'Another log operation is active.'}.get(status, 'Unknown USB log status.'))
        if (not offset < total <= (0x60000 if kind else DIAGNOSTICS) or length not in (None, total)
                or len(raw) != HEADER.size + min(CHUNK, total - offset)):
            raise RuntimeError('USB log length mismatch.')
        length = total
        data.extend(raw[HEADER.size:])
        if len(data) == length:
            return number, bytes(data)


def name(kind, index):
    return STEMS[kind] + ('-live' if index is None else f'{index:03d}') + '.LOG'


def fetch(args, camera):
    if args.list:
        _, masks = read(camera, LIST)
        if not masks or len(masks) != 1000 or any(mask > 7 for mask in masks):
            raise RuntimeError('Invalid log directory.')
        return {f'{i:03d}': [name(k, i) for k in range(3) if mask & (1 << k)]
                for i, mask in enumerate(masks) if mask}
    index = args.id
    kinds = range(3) if args.download and not args.source else [SOURCES.index(args.source or 'diagnostics')]
    files = {}
    for kind in kinds:
        if args.export and not kind:
            index, data = read(camera, EXPORT)
        elif index is None:
            _, data = read(camera, SNAPSHOT, kind=kind)
        else:
            _, data = read(camera, READ, index, kind)
        if data is None:
            if args.follow:
                return {name(kind, index): f'No {SOURCES[kind]} record available.'.encode()}
            if not kind or args.source:
                raise RuntimeError(f'No {SOURCES[kind]} record available.')
            continue
        files[name(kind, index)] = data
    return files


def display(data):
    # Never forward terminal control sequences from exception memory.
    text = data.decode('utf-8', errors='replace').replace('\r\n', '\n')
    return ''.join(c if c.isprintable() or c in '\n\t' else f'\\x{ord(c):02x}' for c in text)


def run(args, camera_type, boot_status):
    if args.id is not None and not 0 <= args.id < 1000:
        raise RuntimeError('Expected a log number from 000 to 999.')
    if (args.list and (args.source or args.download)) or (args.follow and args.download) or (args.export and args.source):
        raise RuntimeError('Use --list alone. Follow supports --source. Export includes both available exceptions.')
    if args.download and args.download.exists():
        raise RuntimeError('Choose a new download directory.')
    previous = last = None
    while True:
        with usb_operation('USB log export' if args.export else 'USB log read'):
            state = boot_status()
            if state['queued'] or not state['main_ready'] or not state['slave_ready']:
                raise RuntimeError(f'Camera not ready or a trial is queued: {state}')
            if previous and state != previous:
                raise RuntimeError('Camera package changed while following diagnostics.')
            with camera_type() as camera:
                files = fetch(args, camera)
        if not args.follow:
            break
        previous = state
        if files != last:
            print(time.strftime('--- %Y-%m-%d %H:%M:%S ---'), state['running'] or 'stable', flush=True)
            print(display(next(iter(files.values()))), flush=True)
            last = files
        time.sleep(1)
    if args.list:
        print(json.dumps({'card': state['card'], 'logs': files}, indent=2))
    elif args.download:
        args.download.mkdir(parents=True)
        for filename, data in files.items():
            with (args.download / filename).open('xb') as stream:
                stream.write(data)
        print(json.dumps({'card': state['card'], 'directory': str(args.download),
                          'bytes': {key: len(value) for key, value in files.items()}}))
    else:
        filename, data = next(iter(files.items()))
        if args.export:
            print(f'Saved {filename} on {state["card"]}')
        print(display(data))
    return 0
