"""Control a USB-connected Nikon Z 7II from a local development script."""

import argparse
from binascii import crc32
from hashlib import sha256
import json
import os
from pathlib import Path
import secrets
import shutil
import struct
import subprocess
import sys
import time

from z72_usb import Camera
from usb_scheduler import progress, usb_operation, usb_status

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
from extensions.tools import module
from usb_gdb.bridge import ENGINES, Target


DEVICE_INFO = 0x1001
PTP_UPLOAD = {0x100C, 0x100D}
STAGE_CONTROL, STAGE_PUT = 0x94E4, 0x94E5
STAGE_STATUS, STAGE_BEGIN, STAGE_VERIFY, STAGE_ABORT = range(4)
STAGE_IDLE, STAGE_WRITING, STAGE_READING, STAGE_STAGED = range(4)
STAGE_REPLY = struct.Struct('<4s7I')
STAGE_CHUNK = 65536
BOOT_STATUS, BOOT_SELECT, BOOT_ROLLBACK = range(4, 7)
RESTART_CHECK, RESTART = 7, 8


def device_info(data):
    offset = struct.calcsize('<HIH')

    def take(size):
        nonlocal offset
        end = offset + size
        if end > len(data):
            raise RuntimeError('PTP returned incomplete device information.')
        value = data[offset:end]
        offset = end
        return value

    def string():
        count = take(1)[0]
        return take(2 * count).decode('utf-16-le').removesuffix('\0')

    def codes():
        count, = struct.unpack('<I', take(4))
        return {value for value, in struct.iter_unpack('<H', take(2 * count))}

    string()  # Vendor extension description.
    take(2)  # Functional mode.
    operations = codes()
    for _ in range(4):
        codes()  # Events, device properties, capture formats, image formats.
    manufacturer, model, version = (string() for _ in range(3))
    return {
        'manufacturer': manufacturer,
        'model': model,
        'camera_version': version,
        'ptp_advertises_upload': PTP_UPLOAD <= operations,
        'ptp_capture_operations': [f'0x{code:04x}' for code in sorted(operations & {0x100E, 0x90C0, 0x9207})],
    }


def usb_port(camera):
    bus, address = camera.device.bus, camera.device.address
    if bus is None or address is None:
        raise RuntimeError('The USB backend did not report the camera address.')
    return f'usb:{bus:03d},{address:03d}'


def status():
    with usb_operation('status'), Camera() as camera:
        result = device_info(camera.request(DEVICE_INFO, data_in=True))
        result['gphoto2_port'] = usb_port(camera)
        try:
            targets = [Target(camera, engine) for engine in range(len(ENGINES))]
        except RuntimeError as error:
            if str(error) != 'PTP 0x94E3 returned 0x2005.':
                raise
            targets = []
        result['gdb'] = [dict(engine=name, load_address=f'0x{target.base:08x}' if target.base else None)
                         for name, target in zip(ENGINES, targets)]
        try:
            stage_status(camera)
        except RuntimeError as error:
            if str(error) != 'PTP 0x94E4 returned 0x2005.':
                raise
            result['module_staging'] = False
        else:
            result['module_staging'] = True
    return result


def gphoto(tool, port, *options, cwd=None):
    result = subprocess.run([tool, '--port', port, *options], cwd=cwd, capture_output=True, text=True,
                            timeout=90, env={**os.environ, 'LC_ALL': 'C'})
    if result.returncode:
        detail = result.stderr.strip() or result.stdout.strip()
        raise RuntimeError(detail or f'gphoto2 exited with code {result.returncode}.')
    return result.stdout


def capture(tool, port, output):
    required = {'capturemode': 'Single Shot', 'capturetarget': 'Memory card'}
    previous = {}
    for key in required:
        values = gphoto(tool, port, '--get-config', key).splitlines()
        current = next((line.removeprefix('Current: ') for line in values if line.startswith('Current: ')), None)
        if current is None:
            raise RuntimeError(f'gphoto2 did not report the current {key}.')
        if current != required[key]:
            previous[key] = current
    settings = [part for key in previous for part in ('--set-config', f'{key}={required[key]}')]
    restore = [part for key, value in previous.items() for part in ('--set-config', f'{key}={value}')]
    failure = None
    try:
        gphoto(tool, port, *settings, '--keep', '--filename', 'capture-%03n.%C', '--capture-image-and-download',
               cwd=output)
    except (RuntimeError, OSError, subprocess.TimeoutExpired) as error:
        failure = error
        raise
    finally:
        if restore:
            try:
                gphoto(tool, port, *restore)
            except (RuntimeError, OSError, subprocess.TimeoutExpired) as error:
                message = f'Could not restore the original capture settings: {error}'
                if failure is not None:
                    raise RuntimeError(f'{failure}\n{message}') from error
                raise RuntimeError(message) from error


@usb_operation('imaging')
def imaging(action, output, tool):
    executable = shutil.which(tool)
    if executable is None:
        raise RuntimeError('Install gphoto2 or pass its executable path with --gphoto2.')
    with Camera() as camera:
        port = usb_port(camera)
    output = output.resolve()
    output.mkdir(parents=True, exist_ok=False)
    try:
        progress(action)
        if action == 'preview':
            gphoto(executable, port, '--filename', 'preview.jpg', '--capture-preview', cwd=output)
        else:
            capture(executable, port, output)
    except (RuntimeError, OSError, subprocess.TimeoutExpired) as error:
        raise RuntimeError(f'{action} did not complete. Check {output} for files before retrying. {error}') from error
    files = sorted(str(path) for path in output.iterdir() if path.is_file() and path.stat().st_size)
    if not files:
        raise RuntimeError(f'{action} returned no image files in {output}.')
    return {'action': action, 'files': files}


CARD_MAIN_MEMORY = 47 << 20
CARD_SLAVE_MEMORY = 15 << 20


def read_image(path, magic):
    with path.open('rb') as handle:
        raw = handle.read(module.MAX_FILE + 1)
    if not module.HEADER <= len(raw) <= module.MAX_FILE:
        raise RuntimeError(f'{path.name}: image file size is outside the r5 loader limits.')
    tag, abi, target, size, image, bss, entry, count, _ = struct.unpack_from('<4s8I', raw)
    memory = image + bss
    memory_limit = CARD_MAIN_MEMORY if magic == b'Z72M' else CARD_SLAVE_MEMORY - ((size + 63) & ~63)
    if ((tag, abi, target) != (magic, 1, module.TARGET) or size != len(raw)
            or not image or image % 64 or memory > memory_limit or entry % 2 or entry >= image
            or size != module.HEADER + image + count * 4 or any(raw[36:module.HEADER])):
        raise RuntimeError(f'{path.name}: invalid r5 module header.')
    if module.seal(raw)[32:36] != raw[32:36]:
        raise RuntimeError(f'{path.name}: CRC32 mismatch.')
    previous = -1
    for offset, in struct.iter_unpack('<I', raw[module.HEADER + image:]):
        if offset % 4 or not previous < offset <= image - 4:
            raise RuntimeError(f'{path.name}: invalid relocation offset.')
        if struct.unpack_from('<I', raw, module.HEADER + offset)[0] >= memory:
            raise RuntimeError(f'{path.name}: relocation points outside the module.')
        previous = offset
    return raw, {'path': str(path.resolve()), 'sha256': sha256(raw).hexdigest(), 'file_bytes': size,
                 'image_bytes': image, 'bss_bytes': bss}


def read_pair(directory):
    main_image, main_info = read_image(directory / 'Z72APP.BIN', b'Z72M')
    slave_image, slave_info = read_image(directory / 'Z72SLV.BIN', b'Z72S')
    return main_image, slave_image, {'main': main_info, 'slave': slave_info}


def stage_status(camera, action=STAGE_STATUS, *params):
    data = camera.request(STAGE_CONTROL, (action, *params), data_in=True)
    if len(data) != STAGE_REPLY.size:
        raise RuntimeError('USB module staging returned an incomplete status.')
    magic, version, phase, stage_id, size, offset, checksum, drive = STAGE_REPLY.unpack(data)
    if magic != b'Z72P' or version != 1 or phase > STAGE_STAGED or offset > size or drive not in (0, 65, 66):
        raise RuntimeError('Unexpected USB module staging status.')
    return phase, stage_id, size, offset, checksum, drive


def stage(directory, card):
    main_image, slave_image, result = read_pair(directory)
    bundle = struct.pack('<4sIII', b'Z72P', 1, len(main_image), len(slave_image)) + main_image + slave_image
    checksum = crc32(bundle)
    stage_id = secrets.randbelow(0xFFFFFFFE) + 1  # 0xFFFFFFFF selects the root module pair.
    slot = int(card == 'sd')
    drive = 'B' if slot else 'A'
    intended = f'{drive}:\\Z72DEV\\{stage_id:08X}.PAK'

    with usb_operation('stage'), Camera() as camera:
        try:
            state = stage_status(camera)
        except RuntimeError as error:
            if str(error) == 'PTP 0x94E4 returned 0x2005.':
                raise RuntimeError('Turn on Developer mode at the bottom of the camera Setup Menu before uploading.') from error
            raise
        if state[0] not in (STAGE_IDLE, STAGE_STAGED):
            raise RuntimeError('A module transfer is already in progress.')

        begun = False
        try:
            progress(f'upload {stage_id:08X}')
            state = stage_status(camera, STAGE_BEGIN, slot, stage_id, len(bundle), checksum)
            begun = True
            if state != (STAGE_WRITING, stage_id, len(bundle), 0, 0, ord(drive)):
                raise RuntimeError('The camera did not open the requested staging file.')
            for offset in range(0, len(bundle), STAGE_CHUNK):
                chunk = bundle[offset:offset + STAGE_CHUNK]
                camera.request(STAGE_PUT, (offset, len(chunk)), data_in=False, data_out=chunk)
            progress(f'verify {stage_id:08X}')
            for offset in range(0, len(bundle), STAGE_CHUNK):
                phase, received_id, size, checked, actual_crc, read_drive = stage_status(camera, STAGE_VERIFY)
                expected = min(offset + STAGE_CHUNK, len(bundle))
                if ((received_id, size, checked, read_drive) != (stage_id, len(bundle), expected, ord(drive))
                        or phase != (STAGE_STAGED if expected == len(bundle) else STAGE_READING)):
                    raise RuntimeError('Camera read-back progress does not match the staged package.')
            if actual_crc != checksum:
                raise RuntimeError('The staged package did not pass camera read-back verification.')
        except (RuntimeError, OSError) as error:
            if begun and camera.synchronized:
                try:
                    stage_status(camera, STAGE_ABORT)
                except (RuntimeError, OSError) as cleanup:
                    error.add_note(f'Could not close the interrupted transfer: {cleanup}')
            raise RuntimeError(f'USB module staging did not confirm {intended}. {error}') from error
    return {'staged_path': intended, 'package_id': f'{stage_id:08X}', 'bytes': len(bundle),
            'crc32': f'{checksum:08x}', **result}


def boot_status(action=BOOT_STATUS, *params):
    task = {BOOT_SELECT: 'activate', BOOT_ROLLBACK: 'rollback'}.get(action, 'boot-status')
    with usb_operation(task), Camera() as camera:
        try:
            raw = camera.request(STAGE_CONTROL, (action, *params), data_in=True)
        except RuntimeError as error:
            if action in (RESTART_CHECK, RESTART):
                if str(error) == 'Unexpected MTP reply size 0.':
                    raise RuntimeError('No restart acknowledgement. Check the auto-restart manager, camera activity and boot-status.') from error
                if str(error) == 'PTP 0x94E4 returned 0x201D.':
                    raise RuntimeError('Install the auto-restart card manager before using deploy or restart.') from error
                if str(error) == 'PTP 0x94E4 returned 0x2019.':
                    raise RuntimeError('Restart unavailable. Check boot-status, camera activity and scheduled wake-ups.') from error
            if str(error) in ('PTP 0x94E4 returned 0x2005.', 'PTP 0x94E4 returned 0x201D.'):
                raise RuntimeError('The developer trial boot manager is unavailable.') from error
            raise
    if len(raw) != STAGE_REPLY.size:
        raise RuntimeError('Incomplete developer boot status.')
    magic, version, drive, queued, trial, running, main, secondary = STAGE_REPLY.unpack(raw)
    if (magic, version) != (b'Z72D', 1) or drive not in (65, 66) or secondary not in (0, 1):
        raise RuntimeError('Unexpected developer boot protocol response.')
    return {'card': chr(drive), 'queued': f'{queued:08X}' if queued else None,
            'trial': f'{trial:08X}' if trial else None, 'running': f'{running:08X}' if running else None,
            'main_ready': main == 11, 'slave_ready': bool(secondary), 'main_loader_status': main}


def package_id(value):
    if len(value) == 8 and all(digit in '0123456789abcdefABCDEF' for digit in value):
        number = int(value, 16)
        if number:
            return number
    raise argparse.ArgumentTypeError('Expected a nonzero eight-digit hexadecimal package ID.')


def wait_boot(expected, timeout):
    deadline = time.monotonic() + timeout
    last = None
    while True:
        try:
            current = boot_status()
        except (RuntimeError, OSError) as error:
            last = str(error)
        else:
            if current['running'] == expected and current['queued'] is None and current['main_ready'] and current['slave_ready']:
                return current
            if expected and current['trial'] == expected and current['queued'] is None and current['running'] != expected:
                raise RuntimeError(f'Trial {expected} failed to become active. Boot status: {json.dumps(current)}')
            last = json.dumps(current)
        remaining = deadline - time.monotonic()
        if remaining <= 0:
            raise RuntimeError(f'Timed out waiting for both E6 modules. Latest state: {last}')
        time.sleep(min(1, remaining))


@usb_operation('restart')
def restart(current=None):
    if current is None:
        current = boot_status()
    expected = current['queued']
    if expected is None and current['running'] is None:
        raise RuntimeError('Already running the stable pair with no trial queued.')
    try:
        progress(f'restart {expected or "stable"}')
        accepted = boot_status(RESTART, package_id(expected) if expected else 0)
        if accepted != current:
            raise RuntimeError('Boot state changed at restart.')
        time.sleep(4)
        progress('wait for both E6 modules')
        result = wait_boot(expected, 90)
        if result['card'] != current['card'] or result['trial'] != expected:
            raise RuntimeError(f'Unexpected boot after restart: {result}')
        return result
    except (RuntimeError, OSError) as error:
        raise RuntimeError(f'{error} Check boot-status before retrying. Expected {expected or "stable"}.') from error


def select_and_restart(before, token):
    progress(f'select {token}')
    queued = boot_status(BOOT_SELECT, package_id(token))
    if queued != {**before, 'queued': token}:
        raise RuntimeError(f'Unexpected selection for {token}: {queued}')
    return restart(queued)


@usb_operation('deploy')
def deploy(directory):
    if (directory / 'Z72MAIN.BIN').exists() or (directory / 'Z72SMAIN.BIN').exists():
        raise RuntimeError('Supply a feature pair, not the card manager installation folder.')
    before = boot_status(RESTART_CHECK)
    if before['queued'] or not (before['main_ready'] and before['slave_ready']):
        raise RuntimeError(f'Camera is not ready for a new trial: {before}')
    upload = stage(directory, {'A': 'cfb', 'B': 'sd'}[before['card']])
    token = upload['package_id']
    if boot_status() != before:
        raise RuntimeError(f'Boot status changed during upload of {token}. No trial selected.')
    return {**upload, **select_and_restart(before, token)}


def expected_package(value):
    return None if value == 'stable' else f'{package_id(value):08X}'


def ensure_package(expected, restore=False):
    """Call within the same usb_operation as the dependent measurement."""
    progress('check running package')
    state = boot_status()
    if state['queued'] or not (state['main_ready'] and state['slave_ready']):
        raise RuntimeError(f'Camera not ready or another trial is queued: {state}')
    if state['running'] == expected and state['trial'] == expected:
        return state
    if not restore or not expected:
        raise RuntimeError(f'Expected {expected or "stable"}, found {state}.')
    if boot_status(RESTART_CHECK) != state:
        raise RuntimeError('Boot state changed before selecting the trial.')
    return select_and_restart(state, expected)


def run_usb(args):
    command = args.command
    if command[:1] == ['--']:
        command = command[1:]
    if not command:
        raise RuntimeError('Supply a foreground command after --.')
    if not shutil.which(command[0]):
        raise RuntimeError(f'Command not found: {command[0]}')
    if args.restore and args.expect in (None, 'stable'):
        raise RuntimeError('--restore requires --expect with a staged package ID.')
    expected = expected_package(args.expect) if args.expect is not None else None
    with usb_operation(args.task or Path(command[0]).name):
        if args.deploy:
            result = deploy(args.deploy)
            print(json.dumps(result), file=sys.stderr, flush=True)
        elif args.expect is not None:
            ensure_package(expected, args.restore)
        progress(args.task or Path(command[0]).name)
        return subprocess.run(command, env={**os.environ, 'Z72_USB_PARENT': str(os.getpid())}).returncode


def main():
    global Camera
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--gphoto2', default='gphoto2', help='Path to the gphoto2 executable.')
    commands = parser.add_subparsers(dest='action', required=True)
    files = commands.add_parser('file', help='Read any file or directory on A: or B:. End directory paths with /.')
    files.add_argument('path', help='Card path, relative to the startup card if no drive is specified.')
    files.add_argument('--list', action='store_true', help='Treat the path as a directory.')
    mode = files.add_mutually_exclusive_group()
    mode.add_argument('--download', type=Path, help='Save the entire file or directory tree to a new local path.')
    mode.add_argument('--follow', action='store_true', help='Watch file tail or directory changes once per second.')
    files.add_argument('--hex', action='store_true', help='Show a hexadecimal preview.')
    files.add_argument('--offset', type=int, default=0, help='First byte of the preview.')
    files.add_argument('--length', type=int, default=4096, help='Preview or tail window in bytes (1-65536).')
    logs = commands.add_parser('log', help='View, follow, export or download diagnostics and E6 exceptions.')
    mode = logs.add_mutually_exclusive_group()
    mode.add_argument('--list', action='store_true', help='List numbered logs and available attachments.')
    mode.add_argument('--export', action='store_true', help='Save one new numbered set on the startup card.')
    mode.add_argument('--id', type=int, help='Read an existing set (000-999) instead of live data.')
    mode.add_argument('--follow', action='store_true', help='Sample live diagnostics once per second until Ctrl+C.')
    logs.add_argument('--source', choices=('diagnostics', 'master', 'slave'), help='Select diagnostics or the master/slave exception.')
    logs.add_argument('--download', type=Path, help='Write to a new PC directory. Includes both available attachments.')
    commands.add_parser('usb-status', help='Show the local USB owner and FIFO queue without contacting the camera.')
    run = commands.add_parser('usb-run', help='Reserve USB for one foreground measurement command.')
    run.add_argument('--task', help='Label shown in usb-status.')
    target = run.add_mutually_exclusive_group()
    target.add_argument('--expect', help='Require this active package ID or stable before running.')
    target.add_argument('--deploy', type=Path, help='Deploy a pair and run the command without releasing USB.')
    run.add_argument('--restore', action='store_true', help='Allow selecting and restarting the expected staged package.')
    run.add_argument('command', nargs=argparse.REMAINDER)
    commands.add_parser('status', help='Read camera identity, PTP capabilities and GDB targets.')
    pair = commands.add_parser('check-pair', help='Validate an r5 main/slave module pair locally.')
    pair.add_argument('directory', type=Path, help='Directory containing Z72APP.BIN and Z72SLV.BIN.')
    upload = commands.add_parser('stage', help='Upload and verify a main/slave package on the selected card.')
    upload.add_argument('directory', type=Path, help='Directory containing Z72APP.BIN and Z72SLV.BIN.')
    upload.add_argument('--card', choices=('sd', 'cfb'), required=True)
    commands.add_parser('boot-status', help='Read queued and running developer package IDs.')
    deploy_pair = commands.add_parser('deploy', help='Upload to the boot card, restart once and verify both E6 modules.')
    deploy_pair.add_argument('directory', type=Path)
    commands.add_parser('restart', help='Boot the queued trial or return from the running trial to stable.')
    activate = commands.add_parser('activate', help='Queue a staged pair for a single startup trial.')
    activate.add_argument('package_id', type=package_id)
    commands.add_parser('rollback', help='Cancel a queued trial and report whether a restart is needed.')
    wait = commands.add_parser('wait-boot', help='Wait for the expected main and slave modules after startup.')
    wait.add_argument('expected', help='Eight-digit package ID or stable.')
    wait.add_argument('--timeout', type=int, default=90)
    for action, help_text in (('preview', 'Download the camera preview.'),
                              ('capture', 'Capture to the card and download the new image files.')):
        command = commands.add_parser(action, help=help_text)
        command.add_argument('output', type=Path, help='New output directory.')
    args = parser.parse_args()
    try:
        if os.name == 'nt' and (args.action in ('log', 'file', 'deploy', 'restart', 'boot-status', 'wait-boot', 'stage', 'activate', 'rollback')
                                or args.action == 'usb-run' and (args.expect or args.deploy)):
            try:
                from z72_wpd import Camera
            except ModuleNotFoundError as error:
                if error.name != 'comtypes':
                    raise
                # Windows installations using libusb can still use PyUSB.
        if args.action in ('file', 'log'):
            if args.action == 'file':
                from z72_files import run as run_reader
            else:
                from z72_log import run as run_reader
            try:
                return run_reader(args, Camera, boot_status)
            except KeyboardInterrupt:
                return 130
        if args.action == 'usb-status':
            result = usb_status()
        elif args.action == 'usb-run':
            return run_usb(args)
        elif args.action == 'status':
            result = status()
        elif args.action == 'check-pair':
            _, _, result = read_pair(args.directory)
        elif args.action == 'stage':
            result = stage(args.directory, args.card)
        elif args.action == 'boot-status':
            result = boot_status()
        elif args.action == 'deploy':
            result = deploy(args.directory)
        elif args.action == 'restart':
            result = restart()
        elif args.action == 'activate':
            result = {**boot_status(BOOT_SELECT, args.package_id), 'restart_required': True}
        elif args.action == 'rollback':
            result = boot_status(BOOT_ROLLBACK)
            result['restart_required'] = result['running'] is not None or not (result['main_ready'] and result['slave_ready'])
        elif args.action == 'wait-boot':
            result = wait_boot(expected_package(args.expected), args.timeout)
        else:
            result = imaging(args.action, args.output, args.gphoto2)
    except (RuntimeError, OSError, ImportError, UnicodeError, argparse.ArgumentTypeError) as error:
        print(json.dumps({'ok': False, 'action': args.action, 'error': str(error)}, ensure_ascii=False))
        return 1
    print(json.dumps({'ok': True, **result}, ensure_ascii=False))
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
