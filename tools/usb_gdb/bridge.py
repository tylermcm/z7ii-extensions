"""Connect ARM GDB to the Z 7II USB development module."""

import argparse
from contextlib import ExitStack
from pathlib import Path
import select
import socket
import struct
import sys
import time

if __name__ == '__main__' and not Path(__file__).with_name('z72_usb.py').exists():
    sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from z72_usb import Camera
from usb_scheduler import usb_operation


OPCODE = 0x94E3
STATUS, ATTACH, ADVANCE, DETACH, READ_IMAGE = range(5)
ENGINES = ('Main E6', 'Slave E6')
SYMBOL_FILES = ('Z72APP.elf', 'Z72SLV.elf')
HEADER = struct.Struct('<9I')
REGISTERS = struct.Struct('<17I')
MEMORY_CHUNK = 256
PACKET_SIZE = 1024
CLIENT_IDLE = 60
REG_NAMES = [*(f'r{i}' for i in range(13)), 'sp', 'lr', 'pc', 'cpsr']
REG_TYPES = {'sp': 'data_ptr', 'pc': 'code_ptr'}
TARGET_XML = ('<?xml version="1.0"?><!DOCTYPE target SYSTEM "gdb-target.dtd">'
              '<target><architecture>arm</architecture><feature name="org.gnu.gdb.arm.core">'
              + ''.join(f'<reg name="{name}" bitsize="32" type="{REG_TYPES.get(name, "uint32")}"/>'
                        for name in REG_NAMES) + '</feature></target>').encode('ascii')


class Target:
    def __init__(self, camera, engine):
        self.camera = camera
        self.engine = engine
        self.ticket = 0
        self.attached = False
        self.base = None
        self.poll()

    def poll(self, action=STATUS, *args):
        if action == ATTACH:
            self.attached = True
        raw = self.camera.request(OPCODE, (action, self.engine, *args), data_in=True)
        if len(raw) < HEADER.size:
            raise RuntimeError('USB GDB returned a truncated status.')
        magic, version, engine, base, end, ticket, counter_address, size, counter = HEADER.unpack_from(raw)
        if ((magic, version, engine) != (0x4742325A, 2, self.engine)
                or (not 0 < base < end and (base or end or ticket or counter_address))
                or (self.base is not None and (base, end) != (self.base, self.end))):
            raise RuntimeError(f'Unexpected {ENGINES[self.engine]} USB GDB module or protocol version.')
        expected = HEADER.size + (REGISTERS.size + size if ticket else 0)
        if len(raw) != expected or size > 512 or (not ticket and size):
            raise RuntimeError('USB GDB returned an invalid snapshot.')
        self.base, self.end = base, end
        self.ticket = ticket
        if action == DETACH:
            self.attached = False
        if ticket:
            self.register_data = raw[HEADER.size:HEADER.size + REGISTERS.size]
            self.stack_address = REGISTERS.unpack(self.register_data)[13]
            self.stack = raw[HEADER.size + REGISTERS.size:]
            self.counter_address = counter_address
            self.counter = struct.pack('<I', counter)
        return ticket

    def wait_for_stop(self, action, *args):
        previous = self.ticket if action == ADVANCE else 0
        self.poll(action, *args)
        deadline = time.monotonic() + 3
        while not self.ticket or self.ticket == previous:
            if time.monotonic() >= deadline:
                raise RuntimeError(f'{ENGINES[self.engine]} did not reach its checkpoint.')
            time.sleep(0.04)
            self.poll()
        return b'T05thread:1;'

    def read(self, address, size):
        if not self.ticket or not 0 <= size <= PACKET_SIZE // 2 or address < 0:
            return b'E01'
        if not size:
            return b''
        for base, data in ((self.stack_address, self.stack), (self.counter_address, self.counter)):
            if base <= address and address + size <= base + len(data):
                start = address - base
                return data[start:start + size].hex().encode('ascii')
        if self.base <= address and address + size <= self.end:
            data = bytearray()
            for offset in range(0, size, MEMORY_CHUNK):
                count = min(MEMORY_CHUNK, size - offset)
                part = self.camera.request(OPCODE, (READ_IMAGE, self.engine, address + offset, count), data_in=True)
                if len(part) != count:
                    raise RuntimeError('USB GDB returned a truncated image read.')
                data.extend(part)
            return data.hex().encode('ascii')
        return b'E01'


def dispatch(target, packet):
    if packet.startswith(b'qSupported'):
        return f'PacketSize={PACKET_SIZE:x};qXfer:features:read+'.encode('ascii')
    if packet.startswith(b'qXfer:features:read:target.xml:'):
        offset, count = (int(item, 16) for item in packet.rsplit(b':', 1)[1].split(b','))
        end = offset + min(count, PACKET_SIZE - 1)
        return (b'l' if end >= len(TARGET_XML) else b'm') + TARGET_XML[offset:end]
    if packet == b'?':
        return target.wait_for_stop(ATTACH) if not target.ticket else b'T05thread:1;'
    if packet == b'qAttached':
        return b'1'
    if packet in (b'qC', b'qfThreadInfo', b'qsThreadInfo'):
        return {b'qC': b'QC1', b'qfThreadInfo': b'm1', b'qsThreadInfo': b'l'}[packet]
    if packet in (b'Hg0', b'Hg1', b'Hg-1', b'Hc0', b'Hc1', b'Hc-1', b'T1'):
        return b'OK'
    if packet == b'g':
        return target.register_data.hex().encode('ascii') if target.ticket else b'E01'
    if packet.startswith(b'p'):
        index = int(packet[1:], 16)
        if target.ticket and 0 <= index < REGISTERS.size // 4:
            return target.register_data[index * 4:index * 4 + 4].hex().encode('ascii')
        return b'E01'
    if packet.startswith(b'm'):
        address, count = (int(item, 16) for item in packet[1:].split(b','))
        return target.read(address, count)
    if packet == b'vCont?':
        return b'vCont;c'
    if packet in (b'c', b'vCont;c', b'vCont;c:1') and target.ticket:
        return target.wait_for_stop(ADVANCE, target.ticket)
    if packet == b'D':
        target.poll(DETACH)
        return b'OK'
    return b''


def framed(payload):
    escaped = bytearray()
    for value in payload:
        if value in b'$#}*':
            escaped.extend((ord('}'), value ^ 0x20))
        else:
            escaped.append(value)
    return b'$' + escaped + f'#{sum(escaped) & 255:02x}'.encode('ascii')


def serve(client, target):
    pending = bytearray()
    last_reply = b''
    last_client = time.monotonic()
    next_poll = time.monotonic() + 1
    while True:
        if time.monotonic() - last_client >= CLIENT_IDLE:
            raise RuntimeError('Idle GDB client detached. Reconnect to resume debugging.')
        if time.monotonic() >= next_poll:
            if target.ticket and not target.poll():
                raise RuntimeError('USB GDB checkpoint expired or USB disconnected.')
            next_poll = time.monotonic() + 1
        ready, _, _ = select.select([client], [], [], max(0, next_poll - time.monotonic()))
        if not ready:
            continue
        block = client.recv(4096)
        if not block:
            return
        last_client = time.monotonic()
        pending.extend(block)
        while pending:
            if pending[0] != ord('$'):
                command = pending.pop(0)
                if command == ord('-') and last_reply:
                    client.sendall(last_reply)
                continue
            end = pending.find(b'#')
            if end < 0 or len(pending) < end + 3:
                if len(pending) > PACKET_SIZE + 3:
                    raise RuntimeError('Oversized GDB remote packet.')
                break
            payload = bytes(pending[1:end])
            checksum = bytes(pending[end + 1:end + 3]).lower()
            del pending[:end + 3]
            if checksum != f'{sum(payload) & 255:02x}'.encode('ascii'):
                client.sendall(b'-')
                continue
            client.sendall(b'+')
            try:
                result = dispatch(target, payload) if len(payload) <= PACKET_SIZE else b'E01'
            except ValueError:
                result = b'E01'
            last_reply = framed(result)
            client.sendall(last_reply)
            if payload == b'D':
                return


def show_commands(target, port=None):
    name = ENGINES[target.engine]
    if not target.base:
        print(f'{name}: module unavailable. Check the paired BIN files and r5 host.', flush=True)
        return
    symbols = Path(__file__).with_name(SYMBOL_FILES[target.engine]).resolve()
    print(f'\n{name}', flush=True)
    print(f'directory "{symbols.with_name("source").as_posix()}"', flush=True)
    print(f'exec-file "{symbols.as_posix()}"', flush=True)
    print(f'symbol-file -o 0x{target.base:x} "{symbols.as_posix()}"', flush=True)
    if port is not None:
        print(f'target remote 127.0.0.1:{port}', flush=True)


def serve_camera(first_port):
    with ExitStack() as stack:
        listeners = {}
        with usb_operation('GDB status'), Camera() as camera:
            for engine in range(len(ENGINES)):
                port = first_port + engine
                listener = stack.enter_context(socket.socket())
                listener.bind(('127.0.0.1', port))
                listener.listen(1)
                target = Target(camera, engine)
                listeners[listener] = engine, target.base
                show_commands(target, port)
        print('\nDetach in GDB before connecting to the other E6. Ctrl+C stops this bridge.', flush=True)

        while True:
            ready, _, _ = select.select(listeners, [], [])
            listener = ready[0]
            engine, base = listeners[listener]
            client, _ = listener.accept()
            with client, usb_operation(f'GDB {ENGINES[engine]}'), Camera() as camera:
                client.settimeout(CLIENT_IDLE)
                target = Target(camera, engine)
                if not target.base or target.base != base:
                    listeners[listener] = engine, target.base
                    show_commands(target, listener.getsockname()[1])
                    continue
                try:
                    serve(client, target)
                except (ConnectionError, TimeoutError, RuntimeError) as error:
                    if not camera.synchronized:
                        raise
                    print(f'{ENGINES[engine]}: {error}', flush=True)
                finally:
                    if camera.synchronized and target.attached:
                        target.poll(DETACH)


def main():
    global Camera
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--port', default=2331, type=int, help='Main E6 port. Slave E6 uses the next port.')
    parser.add_argument('--status', action='store_true', help='Check both modules and print their load addresses.')
    parser.add_argument('--wpd', action='store_true', help='Use Windows MTP directly without attaching USB to WSL.')
    args = parser.parse_args()
    if not 1 <= args.port < 65535:
        parser.error('--port must leave room for two ports in the range 1–65535.')
    try:
        if args.wpd:
            from z72_wpd import Camera
        if args.status:
            with Camera() as camera:
                for engine in range(len(ENGINES)):
                    show_commands(Target(camera, engine))
        else:
            serve_camera(args.port)
    except KeyboardInterrupt:
        return
    except (OSError, RuntimeError, ImportError) as error:
        parser.exit(1, f'USB GDB: {error}\n')


if __name__ == '__main__':
    main()
