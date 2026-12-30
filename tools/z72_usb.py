"""USB PTP transport shared by the Z 7II development tools."""

from contextlib import contextmanager
import os
import struct

if __package__:
    from .usb_scheduler import progress, usb_operation
else:
    from usb_scheduler import progress, usb_operation


DEVICE = (0x04B0, 0x044B)
EXCHANGE = 0x94E0
PTP_OK = 0x2001
CONTAINER = struct.Struct('<IHHI')
MAX_PAYLOAD = 13 * 4 + 384 * 256


@contextmanager
def Camera():
    with usb_operation(), _Camera() as camera:
        yield camera


class _Camera:
    def __init__(self):
        import usb.core
        import usb.util

        self.util = usb.util
        backend = None
        if os.name == 'nt':
            try:
                from libusb_package import get_libusb1_backend
            except ImportError:
                pass
            else:
                backend = get_libusb1_backend()
        self.device = usb.core.find(idVendor=DEVICE[0], idProduct=DEVICE[1], backend=backend)
        if self.device is None:
            raise RuntimeError('Z 7II USB 04b0:044b not found. Check the cable and MTP/PTP mode.')
        self.pending = bytearray()
        self.transaction = 0
        self.synchronized = True
        self.open = False
        try:
            self.claim()
        except Exception:
            self.util.dispose_resources(self.device)
            raise

    def claim(self):
        interfaces = [item for item in self.device.get_active_configuration()
                      if (item.bInterfaceClass, item.bInterfaceSubClass, item.bInterfaceProtocol,
                          item.bAlternateSetting) == (6, 1, 1, 0)]
        if len(interfaces) != 1:
            raise RuntimeError('Expected one USB PTP interface.')
        interface = interfaces[0]
        self.interface = interface.bInterfaceNumber
        endpoints = [item.bEndpointAddress for item in interface if item.bmAttributes & 3 == 2]
        self.input = next(address for address in endpoints if address & 0x80)
        self.output = next(address for address in endpoints if not address & 0x80)
        self.util.claim_interface(self.device, self.interface)

    def container(self):
        def fill(size):
            empty = 0
            while len(self.pending) < size:
                block = self.device.read(self.input, 16384, timeout=3500)
                empty = 0 if len(block) else empty + 1
                if empty > 1:
                    raise RuntimeError('PTP returned consecutive empty USB packets.')
                self.pending.extend(block)

        fill(CONTAINER.size)
        size, kind, code, transaction = CONTAINER.unpack_from(self.pending)
        if not CONTAINER.size <= size <= CONTAINER.size + MAX_PAYLOAD:
            raise RuntimeError(f'Unexpected PTP container size {size}.')
        fill(size)
        payload = bytes(self.pending[CONTAINER.size:size])
        del self.pending[:size]
        return kind, code, transaction, payload

    def request(self, opcode, args=(), *, data_in=None, data_out=None):
        if data_in is None:
            data_in = opcode == EXCHANGE
        if len(args) > 5 or (data_out is not None and (data_in or not self.open)):
            raise ValueError('Invalid USB PTP transaction shape.')
        self.synchronized = False
        if self.open:
            self.transaction += 1
        transaction = self.transaction
        packet = CONTAINER.pack(CONTAINER.size + 4 * len(args), 1, opcode, transaction)
        packet += struct.pack(f'<{len(args)}I', *args)
        if self.device.write(self.output, packet, timeout=3500) != len(packet):
            raise RuntimeError('Incomplete USB write.')
        if data_out is not None:
            packet = CONTAINER.pack(CONTAINER.size + len(data_out), 2, opcode, transaction) + data_out
            if self.device.write(self.output, packet, timeout=3500) != len(packet):
                raise RuntimeError('Incomplete USB data write.')
        kind, code, received, payload = self.container()
        data = None
        if kind == 2 and data_in and code == opcode and received == transaction:
            data = payload
            kind, code, received, payload = self.container()
        if kind != 3 or received != transaction or len(payload) % 4 or len(payload) > 20:
            raise RuntimeError('Unexpected PTP response or transaction number.')
        self.synchronized = True
        if code != PTP_OK:
            hint = ' Enable Bird USB AF v1 on the camera.' if opcode == EXCHANGE and code == 0x2005 else ''
            raise RuntimeError(f'PTP 0x{opcode:04X} returned 0x{code:04X}.{hint}')
        if data_in and data is None:
            raise RuntimeError(f'PTP 0x{opcode:04X} omitted the data container.')
        progress()
        return data

    def __enter__(self):
        try:
            self.request(0x1002, (1,))
            self.open = True
            return self
        except BaseException:
            self.util.dispose_resources(self.device)
            raise

    def __exit__(self, kind, error, traceback):
        try:
            if self.open and self.synchronized:
                self.request(0x1003)
        except Exception as exc:
            if error is None:
                raise
            error.add_note(f'PTP session close failed: {exc}')
        finally:
            self.util.dispose_resources(self.device)
