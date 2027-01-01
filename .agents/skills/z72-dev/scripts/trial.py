"""Run one Z 7II trial, collect data, and automatically restart into the stable pair."""

import argparse
import json
import os
from pathlib import Path
import shutil
import sys

TOOLS = Path(__file__).resolve().parents[4] / 'tools'
sys.path.insert(0, str(TOOLS))
import z72_dev as dev


def run_trial(args):
    with dev.usb_operation('Z 7II automatic trial'):
        if args.deploy:
            active = dev.deploy(args.deploy)
            token = active['package_id']
        else:
            token = f'{args.package:08X}'
            # Even a matching trial needs automatic restart for the return trip.
            dev.boot_status(dev.RESTART_CHECK)
            active = dev.ensure_package(token, restore=True)
        print(json.dumps({'trial': token, 'card': active['card']}), file=sys.stderr, flush=True)

        measurement = argparse.Namespace(command=args.command, task=f'collect {token}',
                                         expect=token, restore=False, deploy=None)
        try:
            code = dev.run_usb(measurement)
            print(json.dumps({'measurement_exit': code}), file=sys.stderr, flush=True)
        finally:
            # restart() boots any queued pair. Never consume another task's selection.
            state = dev.boot_status(dev.RESTART_CHECK)
            if (state['card'] != active['card'] or state['queued'] is not None
                    or state['running'] != token or state['trial'] != token
                    or not state['main_ready'] or not state['slave_ready']):
                raise RuntimeError(f'Unsafe to return to stable. No restart sent. State: {state}')
            stable = dev.restart(state)
            print(json.dumps({'after_return': stable}), file=sys.stderr, flush=True)
        return code


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    target = parser.add_mutually_exclusive_group(required=True)
    target.add_argument('--deploy', type=Path, help='Directory with a new pair of feature images.')
    target.add_argument('--package', type=dev.package_id, help='Eight-digit trial ID on the startup card.')
    parser.add_argument('--logs', type=Path, help='Download diagnostics to a new PC directory.')
    parser.add_argument('command', nargs=argparse.REMAINDER, help='Alternatively, use -- followed by a foreground measurement command.')
    args = parser.parse_args()
    if args.command[:1] == ['--']:
        args.command = args.command[1:]
    if bool(args.logs) == bool(args.command):
        parser.error('Choose either --logs NEW_DIR or -- COMMAND [ARGS...].')
    if args.logs:
        if args.logs.exists():
            parser.error('Choose a new log directory.')
        if not (TOOLS / 'z72_log.py').is_file():
            parser.error('This checkout lacks USB log support. Use a measurement command instead.')
        args.command = [sys.executable, '-B', str(TOOLS / 'z72_dev.py'), 'log', '--download', str(args.logs)]
    if not shutil.which(args.command[0]):
        parser.error(f'Command not found: {args.command[0]}')
    if os.name == 'nt':
        try:
            from z72_wpd import Camera
        except ModuleNotFoundError as error:
            if error.name != 'comtypes':
                raise
        else:
            dev.Camera = Camera
    return run_trial(args)


if __name__ == '__main__':
    try:
        sys.exit(main())
    except (RuntimeError, OSError, ImportError) as error:
        sys.exit(f'{error}\nCheck usb-status and boot-status before retrying.')
