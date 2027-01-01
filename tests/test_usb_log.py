# SPDX-License-Identifier: MIT
"""The USB log with a diagnostic log longer than one chunk, read by tools/z72_log.py. Compiled for ARM, no firmware bytes."""
from pathlib import Path
import struct
import sys
import unittest
from unicorn import Uc, UC_ARCH_ARM, UC_MODE_THUMB

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / 'tests/live_zoom'), str(ROOT / 'tools')]
import arm_build
import z72_log

REPLY, PACKET, LOG_BYTES, CHUNK = 0x32000000, 0x32100000, 48 * 1024, 16384
SOURCES = {'log': '''#include "extension_settings.h"
#include "card_read.h"
#include "usb_ptp.h"
#include "work_buffer.h"
#include "../plugins/diagnostics/exception.h"
typedef z72_u32 u32;
static void *native(void);
#define CALL(a,r,...) ((r (*)(__VA_ARGS__))native())
enum { LOG_BYTES=48*1024, FILE_OK=0x043a0080u, FILE_MISSING=0x043a0084u };
static struct { char bytes[LOG_BYTES]; u32 size; int overflow; } log;
struct export_file { const volatile unsigned char *data; u32 size; };
static const char *const names[]={"Z72DG000","EXMAS000","EXSLA000"};
static u32 collecting;
u32 test_size,test_full,test_snapshots,test_saves,test_refused;
static u32 refuse(void) { ++test_refused; return 0; }
static void *native(void) { return (void *)refuse; }
static const volatile unsigned char *slave_exception(void) { return 0; }
static void log_path(char *path,u32 kind,u32 index,const char *suffix) { (void)path; (void)kind; (void)index; (void)suffix; }
static void snapshot(char drive,struct export_file files[3])
{
    (void)drive;
    ++test_snapshots;
    for (u32 i=0;i<test_size;++i) log.bytes[i]=(char)(i/251+i+test_snapshots);
    log.size=test_size;
    log.overflow=(int)test_full;
    files[0].data=(const volatile unsigned char *)log.bytes;
    files[0].size=log.size;
}
static u32 save_log(char drive,struct export_file files[3]) { (void)drive; (void)files; return 7+test_saves++; }
char *extension_settings_path(char *path,const char *stem,const char *suffix) { (void)stem; (void)suffix; return path; }
char extension_settings_module_drive(void) { return 'B'; }
int z72_photo_powering_off(void) { return 0; }
int z72_buffer_acquire_local(struct z72_buffer *b,z72_u32 size,z72_u32 a,z72_u32 w) { (void)b; (void)size; (void)a; (void)w; return 0; }
void z72_buffer_release(struct z72_buffer *b) { (void)b; }
int z72_ptp_register(z72_u32 slot,const struct z72_ptp_operation *operation) { (void)slot; (void)operation; return 1; }
#include "../plugins/diagnostics/usb_log.h"
void __aeabi_memclr8(volatile void *p,u32 n) { while (n) ((volatile char *)p)[--n]=0; }
u32 test_request(const u32 *packet,struct log_reply *out)
{
    if (!log_prepare(0,packet)) return 0;
    out->magic=0x4c44375au; out->version=1; out->action=packet[3];
    out->index=packet[4]; out->kind=packet[5]; out->offset=packet[6];
    out->status=log_request(out,'B');
    return 1;
}
void test_install(void) { install_usb_log(); }
'''}


class Camera(arm_build.Program):
    def __init__(self, size, full=0):
        self.uc = Uc(UC_ARCH_ARM, UC_MODE_THUMB)
        for address, length in ((arm_build.BASE, 0x100000), (arm_build.STACK - 0x100000, 0x200000),
                                (arm_build.STOP, 0x1000), (REPLY, 0x200000)):
            self.uc.mem_map(address, length)
        for address, data in self.image:
            self.uc.mem_write(address, data)
        self.set('test_size', size)
        self.set('test_full', full)

    def poke(self, address, *words): self.uc.mem_write(address, struct.pack(f'<{len(words)}I', *words))
    def peek(self, address): return struct.unpack('<I', self.uc.mem_read(address, 4))[0]

    def request(self, opcode, words, data_in):
        assert opcode == 0x94e6 and data_in
        self.uc.mem_write(REPLY, bytes(64))
        self.poke(PACKET, 28, 0, 0, *words)
        if not self.call('test_request', PACKET, REPLY):
            raise RuntimeError('refused')
        total, offset = struct.unpack('<2I', self.uc.mem_read(REPLY + 24, 8))
        return bytes(self.uc.mem_read(REPLY, 64 + (min(CHUNK, total - offset) if not self.peek(REPLY + 8) else 0)))

    def text(self, snapshot=1):
        return bytes(i // 251 + i + snapshot & 255 for i in range(self.get('test_size')))


class UsbLogTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        arm_build.Program.build(SOURCES, ('test_request', 'test_install'), 1)

    def test_a_long_log_comes_from_one_snapshot(self):
        for size in (1, CHUNK, CHUNK + 1, 2 * CHUNK, 40000, LOG_BYTES):
            with self.subTest(size=size):
                camera = Camera(size)
                self.assertEqual(z72_log.read(camera, z72_log.SNAPSHOT), (0, camera.text()))
                self.assertEqual((camera.get('test_snapshots'), camera.get('test_saves')), (1, 0))

    def test_an_export_saves_once_and_tells_the_number(self):
        camera = Camera(40000)
        self.assertEqual(z72_log.read(camera, z72_log.EXPORT), (6, camera.text()))
        self.assertEqual((camera.get('test_snapshots'), camera.get('test_saves')), (1, 1))
        self.assertEqual(z72_log.read(camera, z72_log.EXPORT), (7, camera.text(2)))

    def test_a_full_log_is_an_error(self):
        with self.assertRaisesRegex(RuntimeError, 'overflow'):
            z72_log.read(Camera(LOG_BYTES, full=1), z72_log.SNAPSHOT)

    def test_no_chunk_starts_behind_the_log(self):
        camera = Camera(100)
        for words in ((1, 0, 0, LOG_BYTES), (2, 0, 0, LOG_BYTES), (1, 0, 0, 100)):
            with self.assertRaisesRegex(RuntimeError, 'refused'):
                camera.request(0x94e6, words, True)
        camera.request(0x94e6, (1, 0, 0, 0), True)
        camera.request(0x94e6, (1, 0, 0, CHUNK), True)
        self.assertEqual(camera.peek(REPLY + 8), 2)

    def test_both_sides_know_the_size(self):
        export = (ROOT / 'extensions/plugins/diagnostics/export.c').read_text(encoding='utf-8')
        self.assertIn('LOG_BYTES=48*1024', export)
        self.assertEqual(z72_log.DIAGNOSTICS, LOG_BYTES)


if __name__ == '__main__':
    unittest.main()
