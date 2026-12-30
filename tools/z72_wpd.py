"""Z 7II vendor MTP commands through the stock Windows portable device driver."""

from contextlib import contextmanager
import ctypes as ct
import os
from pathlib import Path

from comtypes import COMError, GUID
from comtypes.client import CreateObject, GetModule

if __package__:
    from .usb_scheduler import progress, usb_operation
else:
    from usb_scheduler import progress, usb_operation


SYSTEM = Path(os.environ['SystemRoot']) / 'System32'
API = GetModule(str(SYSTEM / 'PortableDeviceApi.dll'))
TYPES = GetModule(str(SYSTEM / 'PortableDeviceTypes.dll'))
COMMON = GUID('{F0422A9C-5DC8-4440-B5BD-5DF28835658A}')
MTP = GUID('{4D545058-1A2E-4106-A357-771E0819FC56}')
EXECUTE_READ, EXECUTE_WRITE, READ, WRITE, END = range(13, 18)
FREE = ct.windll.ole32.CoTaskMemFree
FREE.argtypes = [ct.c_void_p]
FREE.restype = None


def key(pid, category=MTP):
    return API._tagpropertykey(category, pid)


def device_id():
    manager = CreateObject(API.PortableDeviceManager)
    count = ct.c_ulong()
    manager._IPortableDeviceManager__com_GetDevices(None, ct.byref(count))
    slots = (ct.c_void_p * count.value)()
    manager._IPortableDeviceManager__com_GetDevices(
        ct.cast(slots, ct.POINTER(ct.c_wchar_p)), ct.byref(count))
    try:
        devices = [ct.wstring_at(ptr) for ptr in slots if ptr]
    finally:
        for ptr in slots:
            FREE(ptr)
    matches = [item for item in devices if 'vid_04b0&pid_044b' in item.lower()]
    if len(matches) != 1:
        raise RuntimeError('Expected one Z 7II connected to Windows in MTP/PTP mode.')
    return matches[0]


@contextmanager
def Camera():
    with usb_operation(), _Camera() as camera:
        yield camera


class _Camera:
    def __enter__(self):
        try:
            self.device = CreateObject(API.PortableDevice)
            client = CreateObject(TYPES.PortableDeviceValues, interface=API.IPortableDeviceValues)
            self.device.Open(device_id(), client)
        except COMError as exc:
            raise RuntimeError(f'Windows MTP device is not ready: {exc}') from exc
        self.synchronized = True
        return self

    def __exit__(self, kind, error, traceback):
        try:
            self.device.Close()
        except COMError as exc:
            if error is None:
                raise RuntimeError(f'Closing Windows MTP failed: {exc}') from exc
            error.add_note(f'Closing Windows MTP failed: {exc}')
        finally:
            self.device = None

    def command(self, command, fields, buffer=None):
        values = CreateObject(TYPES.PortableDeviceValues, interface=API.IPortableDeviceValues)
        values.SetGuidValue(key(1001, COMMON), MTP)
        values.SetUnsignedIntegerValue(key(1002, COMMON), command)
        for pid, setter, item in fields:
            getattr(values, setter)(key(pid), item)
        if buffer is not None:
            values.SetBufferValue(key(1012), buffer, len(buffer))
        result = self.device.SendCommand(0, values)
        code = result.GetErrorValue(key(1003, COMMON))
        if code < 0:
            raise RuntimeError(f'Windows MTP command {command} failed (HRESULT 0x{code & 0xffffffff:08x}).')
        return result

    def request(self, opcode, args=(), *, data_in=False, data_out=None):
        if len(args) > 5 or data_in == (data_out is not None):
            raise ValueError('Expected either a data read or a data write phase.')
        params = CreateObject(TYPES.PortableDevicePropVariantCollection)
        for arg in args:
            value = TYPES.tag_inner_PROPVARIANT()
            value.vt = 19  # VT_UI4
            getattr(value, value._fields_[-1][0]).ulVal = arg
            params.Add(value)
        fields = [(1001, 'SetUnsignedIntegerValue', opcode), (1002, 'SetIUnknownValue', params)]
        if not data_in:
            fields.append((1007, 'SetUnsignedLargeIntegerValue', len(data_out)))
        self.synchronized = False
        try:
            started = self.command(EXECUTE_READ if data_in else EXECUTE_WRITE, fields)
            # comtypes converts LPWSTR out values to Python strings. Use the raw
            # method here to retain and free the original COM allocation.
            ptr = ct.c_void_p()
            started._IPortableDeviceValues__com_GetStringValue(
                ct.byref(key(1006)), ct.cast(ct.byref(ptr), ct.POINTER(ct.c_wchar_p)))
            try:
                context = ct.wstring_at(ptr)
            finally:
                FREE(ptr)
            fields = [(1006, 'SetStringValue', context)]
            try:
                if data_in:
                    data = self.read(started.GetUnsignedLargeIntegerValue(key(1007)), fields)
                else:
                    self.write(data_out, started.GetUnsignedIntegerValue(key(1013)), fields)
                    data = None
            except Exception as exc:
                try:
                    self.command(END, fields)
                    self.synchronized = True
                except (COMError, RuntimeError) as end_error:
                    exc.add_note(f'Closing MTP data phase failed: {end_error}')
                raise
            ended = self.command(END, fields)
            self.synchronized = True
            response = ended.GetUnsignedIntegerValue(key(1003))
            if response != 0x2001:
                raise RuntimeError(f'PTP 0x{opcode:04X} returned 0x{response:04X}.')
            progress()
            return data
        except COMError as exc:
            raise RuntimeError(f'Windows MTP failed for PTP 0x{opcode:04x}: {exc}') from exc

    def read(self, size, fields):
        if not 0 < size <= 100000:
            raise RuntimeError(f'Unexpected MTP reply size {size}.')
        result = self.command(READ, [*fields, (1008, 'SetUnsignedIntegerValue', size)],
                              (ct.c_ubyte * size)())
        count = result.GetUnsignedIntegerValue(key(1009))
        ptr, capacity = result.GetBufferValue(key(1012))
        try:
            if count != size or capacity < count:
                raise RuntimeError(f'Incomplete MTP reply {count}/{size}.')
            return ct.string_at(ptr, count)
        finally:
            FREE(ptr)

    def write(self, payload, limit, fields):
        if not limit:
            raise RuntimeError('Windows returned an empty MTP write capacity.')
        for offset in range(0, len(payload), limit):
            part = payload[offset:offset + limit]
            buffer = (ct.c_ubyte * len(part)).from_buffer_copy(part)
            result = self.command(WRITE, [*fields, (1010, 'SetUnsignedIntegerValue', len(part))], buffer)
            count = result.GetUnsignedIntegerValue(key(1011))
            if count != len(part):
                raise RuntimeError(f'Incomplete MTP write {count}/{len(part)} at offset {offset}.')
