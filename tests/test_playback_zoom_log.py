# SPDX-License-Identifier: MIT
"""The playback part of Export log, and the crops of the teleconverter in playback with it. Compiled for ARM, no firmware bytes."""
from pathlib import Path
import itertools
import re
import struct
import sys
import unittest
from unicorn import Uc, UC_ARCH_ARM, UC_MODE_THUMB, UC_HOOK_CODE
from unicorn.arm_const import (UC_ARM_REG_CPSR, UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3,
                               UC_ARM_REG_R12, UC_ARM_REG_SP,
                               UC_CPU_ARM_CORTEX_A15)

sys.path.insert(0, str(Path(__file__).resolve().parent / 'live_zoom'))
import arm_build

FILE, VIEW, RECORD, ELSEWHERE, PAGE_TABLE = 0xb2001000, 0xb2002000, 0xb2003000, 0xb7001000, 0xb2b74000
SIZE_QUERY, CLOCK, MAIN, SMALL, LARGE, FULL = 0x1055dd58, 0x1062e59c, 1, 4, 5, 6
METADATA = 0x1060bf2b  # Where playback asks for the metadata of a file.
NATIVE_SIZE, NATIVE_DECODE = 0x1055f0ba, 0x1056587a
# The entry stubs continue in native code, which later pops these registers and the return address.
CONTINUED = {NATIVE_SIZE: 10, NATIVE_DECODE: 6}
SIZES = {(8256, 5504): ((5952, 3968), (4032, 2688)), (8256, 4640): ((5952, 3344), (4032, 2264)),
         (5408, 3600): ((3872, 2576), (2720, 1808))}
FX, TELE = (8256, 5504), (4032, 2688)
PREVIEWS = {SMALL: (640, 424), LARGE: (1620, 1080)}
GUESS = (1600, 1064)  # What native code infers for a preview.
RAW, THUMB = (8288, 5520), (160, 106)  # The RAW picture with its border. Both from a log of the camera.
JPEG, NEF = 0, 1
CALLS, FIRST_CALLS = 24, 8
MORE = (0x1111, 0x2222, 0x3333)  # Arguments that our hooks know nothing about.


SOURCES = {
    'playback': '''#include "../plugins/photo_xpan/jpeg_playback.c"
u32 test_size(u32 file,u32 b,u32 c,u32 d) { return playback_size((u8 *)file,b,c,d); }
u32 test_decode(u32 file,u32 b,u32 c,u32 d) { return playback_decode((u8 *)file,b,c,d); }
void test_ready(void) { ready=1; }
void test_before(u32 file,u32 caller) { before_metadata(file,caller); }
u32 test_target(u32 site,u32 target) { return z72_xpan_playback_client.target(site,target); }
''',
    'stubs': '''#include "features.h"
#include "diagnostics.h"
#include "services.h"
int z72_inline_entry_install(const z72_u32 *site,z72_u32 target);
int z72_inline_entry_install(const z72_u32 *site,z72_u32 target) { (void)site; (void)target; return 1; }
__attribute__((weak)) int z72_inline_call_install(const z72_u32 *site,z72_u32 target) { (void)site; (void)target; return 1; }
int z72_inline_replace_install(const z72_u32 *site,z72_u32 target) { (void)site; (void)target; return 1; }
z72_u32 z72_xpan_capture_area(void) { return 0; }
const struct z72_feature *z72_feature_registry[]={0};
static z72_u32 hook_state(z72_u32 *retries) { *retries=0; return 1; }
static const struct z72_services provided={.playback_hooks=hook_state};
__attribute__((weak)) const struct z72_services *const z72_services=&provided;
extern __attribute__((visibility("hidden"))) const struct z72_diagnostics_source z72_xpan_playback_diagnostics;
char text[65536];
z72_u32 text_size;
static void append(const char *from) { while (*from) text[text_size++]=*from++; }
void z72_diagnostics_text(struct z72_diagnostic_log *log,const char *key,const char *value)
{
    (void)log; append(key); append("="); append(value); append("\\r\\n");
}
void z72_diagnostics_u32(struct z72_diagnostic_log *log,const char *key,z72_u32 value)
{
    char digits[11],*digit=digits+10;
    *digit=0;
    do *--digit=(char)('0'+value%10); while (value/=10);
    z72_diagnostics_text(log,key,digit);
}
void test_export(void) { text_size=0; z72_xpan_playback_diagnostics.collect(0); }
'''}
EXPORTED = ('test_size', 'test_decode', 'test_ready', 'test_export', 'z72_xpan_jpeg_playback_ready',
            'z72_xpan_log_metadata', 'z72_xpan_stale_metadata')


def setUpModule():
    arm_build.Program.build(SOURCES, EXPORTED, 1)


class Camera(arm_build.Program):
    """Native code that takes every NEF for a whole photo of the stock size."""
    def __init__(self, embedded, stock=FX, kind=1, ready=True):
        self.uc, self.embedded, self.stock, self.kind = Uc(UC_ARCH_ARM, UC_MODE_THUMB), embedded, stock, kind
        self.now, self.queries, self.failing = 5000, [], ()
        self.keeps_size = False  # Native code leaves the size of the photo as it is.
        self.answers = {}        # Other answers to the size query.
        self.extra = []          # More decode records.
        self.uc.ctl_set_cpu_model(UC_CPU_ARM_CORTEX_A15)
        for address, size in ((arm_build.BASE, 0x100000), (arm_build.STACK - 0x100000, 0x200000),
                              (arm_build.STOP, 0x1000), (0x10000000, 0x1000000), (0xb2000000, 0x100000),
                              (0xb7000000, 0x100000), (PAGE_TABLE, 0x4000)):
            self.uc.mem_map(address, size)
        for address, data in self.image:
            self.uc.mem_write(address, data)
        self.poke(PAGE_TABLE + 4 * 0xb70, 0xb7014422)
        self.uc.hook_add(UC_HOOK_CODE, self.stand_in, begin=0x10000000, end=0x10ffffff)
        if ready:
            self.call('test_ready')

    def poke(self, address, *words): self.uc.mem_write(address, struct.pack(f'<{len(words)}I', *words))
    def peek(self, address, count=1): return struct.unpack(f'<{count}I', self.uc.mem_read(address, 4 * count))
    def pair(self, address): return struct.unpack('<2H', self.uc.mem_read(address, 4))
    def record(self, i): return self.peek(RECORD + 24 * i, 6)

    @property
    def photo(self): return self.pair(VIEW + 0x398)

    @property
    def preview(self): return self.pair(VIEW + 0x39c)

    def stand_in(self, uc, address, size, user):
        arguments = kind, file_type, photo, out = [uc.reg_read(UC_ARM_REG_R0 + i) for i in range(4)]
        back = uc.reg_read(UC_ARM_REG_LR)
        if address == SIZE_QUERY:
            self.queries.append(kind)
            assert (file_type, photo) == (uc.mem_read(FILE + 4, 1)[0], self.peek(FILE)[0])
            if kind not in self.failing:
                sizes = {**PREVIEWS, MAIN: RAW, FULL: self.embedded} if file_type == NEF else {**PREVIEWS, MAIN: self.embedded}
                uc.mem_write(out, struct.pack('<2H', *{**sizes, **self.answers}[kind]))
            uc.reg_write(UC_ARM_REG_R0, 5 if kind in self.failing else 0)
        elif address == CLOCK:
            uc.reg_write(UC_ARM_REG_R0, self.now)
        else:
            assert arguments == [FILE, *MORE]
            self.native(address)
            sp, count = uc.reg_read(UC_ARM_REG_SP), CONTINUED[address]
            back, = struct.unpack('<I', uc.mem_read(sp + 4 * (count - 1), 4))
            uc.reg_write(UC_ARM_REG_SP, sp + 4 * count)
            uc.reg_write(UC_ARM_REG_R0, 7)
        uc.reg_write(UC_ARM_REG_PC, back)
        uc.reg_write(UC_ARM_REG_CPSR, uc.reg_read(UC_ARM_REG_CPSR) | 0x20)

    def native(self, address):
        if address == NATIVE_SIZE:
            self.poke(FILE + 0xc, VIEW)
            if not self.keeps_size:
                self.uc.mem_write(VIEW + 0x398, struct.pack('<4H', *self.stock, *GUESS))
        else:
            # A log of the camera shows this order. The size of the photo is that of a whole one again.
            nef = self.uc.mem_read(FILE + 4, 1)[0] == NEF
            if self.peek(FILE + 0xc)[0] == 0:
                self.poke(FILE + 0xc, VIEW)
            if not self.keeps_size:
                self.uc.mem_write(self.peek(FILE + 0xc)[0] + 0x398, struct.pack('<4H', *self.stock, 0, 0))
            self.poke(FILE + 0x1c, RECORD)
            records = [(2, 1, *THUMB, 0, 0), (MAIN, self.kind, *(RAW if nef else self.stock), 0, 0),
                       (SMALL, 1, *GUESS, 0, 0), (LARGE, 1, *GUESS, 0, 0),
                       *([(FULL, self.kind, *self.stock, 0, 0)] if nef else []), *self.extra]
            self.poke(RECORD, *[word for r in range(6) for word in (records[r] if r < len(records) else (0,) * 6)])

    def open(self, file_type=NEF, request=0, number=1, flag=0, nibble=None):
        self.uc.mem_write(FILE, struct.pack('<IBBH', number << 4 | (file_type if nibble is None else nibble),
                                            file_type, 0, request))
        self.uc.mem_write(FILE + 0x24, bytes([flag]))

    def size(self, *args, **kwargs):
        self.open(*args, **kwargs)
        assert self.call('test_size', FILE, *MORE) == 7

    def decode(self): assert self.call('test_decode', FILE, *MORE) == 7

    def zoom_in(self):
        """The first view after opening the photo."""
        self.size()
        self.decode()
        return self.photo, self.record(4)[2:4]

    def export(self):
        """The section of the log: its head, and a list of calls."""
        self.call('test_export')
        text = bytes(self.uc.mem_read(self.symbols['text'], self.get('text_size')[0])).decode('ascii')
        head, calls = {}, []
        for line in text.split('\r\n')[:-1]:
            key, value = line.split('=')
            if key == 'call':
                calls.append({})
            if re.fullmatch('([0-9a-f]{8} ?)+', value):
                value = [int(word, 16) for word in value.split()]
            (calls[-1] if calls else head)[key] = value
        return head, calls


def word(size): return size[0] | size[1] << 16


class PlaybackSizeTests(unittest.TestCase):
    def test_teleconverter_crops_are_recognized(self):
        for stock, crops in SIZES.items():
            for crop in crops:
                for kind in (0, 1, 2):
                    with self.subTest(stock=stock, crop=crop, kind=kind):
                        self.assertEqual(Camera(crop, stock, kind).zoom_in(), (crop, crop))

    def test_the_calls_of_the_camera_log(self):
        """Exported after zooming in: the size query was never used, and nothing came before the decode."""
        camera = Camera(TELE)
        camera.open(request=0)
        camera.poke(FILE + 0xc, VIEW)
        camera.decode()
        self.assertEqual(camera.queries, [FULL, SMALL, LARGE])
        self.assertEqual((camera.photo, camera.preview), (TELE, (0, 0)))
        self.assertEqual([camera.record(i) for i in range(6)],
                         [(2, 1, *THUMB, 0, 0), (MAIN, 1, *RAW, 0, 0), (SMALL, 1, *PREVIEWS[SMALL], 0, 0),
                          (LARGE, 1, *PREVIEWS[LARGE], 0, 0), (FULL, 1, *TELE, 0, 0), (0,) * 6])
        camera.decode()  # Native code describes the whole photo again.
        self.assertEqual((camera.photo, camera.record(4)[2:4]), (TELE, TELE))

    def test_other_sizes_are_left_alone(self):
        for stock in SIZES:
            for embedded in (stock, (6192, 4128), (4128, 2752), RAW, (0, 0)):
                with self.subTest(stock=stock, embedded=embedded):
                    camera = Camera(embedded, stock)
                    self.assertEqual(camera.zoom_in(), (stock, stock))
                    self.assertEqual([camera.record(i)[2:4] for i in (0, 1, 2, 3)],
                                     [THUMB, RAW, PREVIEWS[SMALL], PREVIEWS[LARGE]])

    def test_a_crop_of_another_image_area_is_left_alone(self):
        camera = Camera((3872, 2576), FX)
        camera.open()
        camera.poke(FILE + 0xc, VIEW)
        camera.decode()
        self.assertEqual((camera.photo, camera.record(4)[2:4]), (FX, FX))

    def test_every_request_gives_the_real_size(self):
        for request, photo, preview in ((0, TELE, GUESS), (1, FX, PREVIEWS[SMALL]), (2, FX, PREVIEWS[LARGE]), (3, FX, GUESS)):
            with self.subTest(request=request):
                camera = Camera(TELE)
                camera.size(request=request)
                self.assertEqual((camera.photo, camera.preview), (photo, preview))
                camera.decode()
                self.assertEqual((camera.photo, camera.record(4)[2:4]), (TELE, TELE))

    def test_a_size_that_native_code_kept_does_not_hide_the_record(self):
        camera = Camera(TELE)
        camera.zoom_in()
        camera.keeps_size = True
        self.assertEqual(camera.photo, TELE)
        camera.decode()
        self.assertEqual((camera.photo, camera.record(4)[2:4]), (TELE, TELE))
        # A 16:9 crop has the size of a whole 16:9 photo. Native code may keep the size, the record, or neither.
        for kept in ('size', 'record', 'nothing'):
            with self.subTest(kept=kept):
                wide = Camera((8256, 4640))
                wide.zoom_in()
                wide.keeps_size = kept == 'size'
                if kept == 'record':
                    wide.native = lambda address: (Camera.native(wide, address),
                                                   wide.poke(RECORD + 24 * 4 + 8, 8256, 4640))
                wide.decode()
                self.assertEqual((wide.photo, wide.record(4)[2:4]), ((8256, 4640),) * 2)
        # A size that is neither is not ours to change.
        camera.uc.mem_write(VIEW + 0x398, struct.pack('<2H', 1620, 1080))
        camera.decode()
        self.assertEqual((camera.photo, camera.record(4)[2:4]), ((1620, 1080), TELE))

    def test_a_preview_described_as_the_whole_photo_gets_its_own_size(self):
        class Whole(Camera):
            def native(self, address):
                super().native(address)
                if address == NATIVE_DECODE:
                    for i in (2, 3):
                        self.poke(RECORD + 24 * i + 8, *FX)
        camera = Whole(TELE)
        camera.zoom_in()
        self.assertEqual([camera.record(i)[2:4] for i in (2, 3, 4)], [PREVIEWS[SMALL], PREVIEWS[LARGE], TELE])

    def test_records_of_other_pictures_are_left_alone(self):
        camera = Camera(TELE)
        camera.extra = [(3, 1, *FX, 0, 0)]
        camera.zoom_in()
        self.assertEqual((camera.record(5), camera.record(1)[2:4]), (camera.extra[0], RAW))
        self.assertEqual(camera.export()[1][-1]['reason'], 'other_stream')

    def test_jpeg_files_keep_their_behavior(self):
        # A 16:9 photo has the size of a cropped FX photo. That was always so.
        for cropped, stock, embedded in ((True, TELE, TELE), (True, (8256, 4640), (4032, 2264)), (False, FX, TELE),
                                         (False, (6192, 4128), TELE)):
            for request in range(4):
                for kind in (0, 1):
                    with self.subTest(stock=stock, request=request, kind=kind):
                        camera = Camera(embedded, stock, kind)
                        camera.size(JPEG, request)
                        asked = [request + 3] if cropped and request in (1, 2) else []
                        self.assertEqual(camera.queries, asked)
                        self.assertEqual((camera.photo, camera.preview), (stock, PREVIEWS[asked[0]] if asked else GUESS))
                        camera.queries = []
                        camera.decode()
                        self.assertEqual(camera.queries, [SMALL, LARGE] if cropped else [])
                        self.assertEqual(camera.photo, stock)
                        previews = [PREVIEWS[s] if cropped else GUESS for s in (SMALL, LARGE)]
                        self.assertEqual([camera.record(i) for i in range(1, 4)],
                                         [(MAIN, kind, *stock, 0, 0), (SMALL, 1, *previews[0], 0, 0),
                                          (LARGE, 1, *previews[1], 0, 0)])

    def test_the_third_file_type_keeps_its_behavior(self):
        for kind, size in ((1, TELE), (0, FX)):
            camera = Camera(TELE, kind=kind)
            camera.size(2, nibble=1)
            self.assertEqual((camera.queries, camera.photo), ([MAIN], TELE))
            camera.decode()
            self.assertEqual((camera.photo, camera.record(1)[2:4]), (FX, size))

    def test_a_jpeg_of_the_whole_photo_next_to_a_cropped_nef(self):
        """Both files of a pair have the same number. Only the NEF is corrected."""
        camera = Camera(TELE)
        for file_type, size, record in ((JPEG, FX, 1), (NEF, TELE, 4), (JPEG, FX, 1), (NEF, TELE, 4)):
            for request in (1, 0):
                camera.size(file_type, request, number=7)
                camera.decode()
                self.assertEqual((camera.photo, camera.record(record)[2:4]), (size, size))

    def test_a_failed_question_changes_nothing(self):
        camera = Camera(TELE)
        camera.failing = (FULL,)
        self.assertEqual(camera.zoom_in(), (FX, FX))
        call = camera.export()[1][-1]
        self.assertEqual((call['reason'], call['query'][:3]), ('query_failed', [7, 1, 5]))
        self.assertEqual([camera.record(i)[2:4] for i in (2, 3)], [PREVIEWS[SMALL], PREVIEWS[LARGE]])
        camera.failing = ()
        self.assertEqual(camera.zoom_in(), (TELE, TELE))

    def test_other_files_are_left_alone(self):
        for reason, ready, options in (('flag', True, dict(flag=1)), ('file_type', True, dict(nibble=4)),
                                       ('file_type', True, dict(file_type=5, nibble=1)), ('not_ready', False, {})):
            with self.subTest(reason=reason, options=options):
                camera = Camera(TELE, ready=ready)
                camera.size(**options)
                self.assertEqual((camera.photo, camera.preview), (FX, GUESS))
                camera.decode()
                self.assertEqual((camera.photo, camera.queries), (FX, []))
                self.assertEqual([camera.record(i)[2:4] for i in (2, 3)], [GUESS, GUESS])
                self.assertEqual([call['reason'] for call in camera.export()[1]], [reason] * 2)


class PlaybackLogTests(unittest.TestCase):
    def test_one_export_shows_every_size_before_and_after(self):
        camera = Camera(TELE)
        camera.size(request=2, number=0x123)
        camera.now += 40
        camera.decode()
        head, (size, decode) = camera.export()
        self.assertEqual([head[key] for key in ('exported_ms', 'size_calls', 'decode_calls', 'missed')],
                         ['5040', '1', '1', '0'])
        self.assertEqual((size['call'], decode['call']), ('size', 'decode'))
        self.assertEqual((size['reason'], decode['reason']), ('checked', 'checked'))
        self.assertEqual((size['seen'], decode['seen']), ([1, 5000, 5000, 1], [2, 5040, 5040, 1]))
        self.assertEqual(size['from'], [4, arm_build.STOP | 1, FILE, 7])
        self.assertEqual(size['file'], [0x1231, 1 | 2 << 16, 0, VIEW, 0, 0, 0, 0, 0, 0])
        self.assertEqual(size['sizes'], [0, 0, word(FX), word(GUESS), word(FX), word(PREVIEWS[LARGE])])
        self.assertEqual(size['query'], [4, 0, 0, 0, word(PREVIEWS[LARGE])])
        self.assertEqual(decode['from'], [2 | 0x400 | 0x800 | 0x1000, arm_build.STOP | 1, FILE, 7])
        self.assertEqual(decode['sizes'], [word(FX), word(PREVIEWS[LARGE]), word(FX), 0, word(TELE), 0])
        self.assertEqual(decode['query'], [7, 0, word(TELE), word(PREVIEWS[SMALL]), word(PREVIEWS[LARGE])])
        self.assertEqual(decode['record1'], [MAIN, 1, *RAW, 0, 0])
        self.assertEqual(decode['record2'], [SMALL, 1, *GUESS, 0, 0, word(PREVIEWS[SMALL])])
        self.assertEqual(decode['record4'], [FULL, 1, *FX, 0, 0, word(TELE)])
        self.assertNotIn('record5', decode)
        self.assertNotIn('whole', decode)

    def test_the_log_shows_where_a_whole_photo_is_left(self):
        camera = Camera(TELE)
        camera.poke(VIEW + 0x10, word((8256, 4640)))
        camera.poke(VIEW + 0x20, *FX)
        camera.uc.mem_write(VIEW + 0x32, struct.pack('<2H', *FX))  # Not at the start of a word.
        camera.size()
        self.assertEqual(camera.export()[1][-1]['whole'], [0x1000010, 0x2000020])
        camera.embedded = FX
        camera.poke(VIEW, *[word(FX)] * 20)
        camera.size(number=2)
        self.assertEqual(camera.export()[1][-1]['whole'], [0x1000000 + 4 * i for i in range(8)])

    def test_important_calls_stay_longer(self):
        camera = Camera(FX)
        for number in range(1, 1 + FIRST_CALLS):
            camera.size(number=number, request=1)
        camera.failing = (FULL,)
        camera.size(number=50)
        camera.decode()
        camera.failing, camera.embedded = (), TELE
        camera.size(number=51)
        camera.decode()
        camera.stock = camera.embedded
        for number in range(100, 100 + 2 * CALLS):
            camera.size(number=number, request=1)
        numbers = [call['file'][0] >> 4 for call in camera.export()[1]]
        self.assertEqual(numbers, [*range(1, 1 + FIRST_CALLS), 50, 50, 51, 51,
                                   *range(100 + CALLS + FIRST_CALLS + 4, 100 + 2 * CALLS)])

    def test_metadata_requests_are_listed_in_the_same_order(self):
        camera = Camera(TELE, ready=False)
        camera.call('z72_xpan_log_metadata', 0x1066e2fb, 0x11, 0, 0)
        for i in range(3):
            camera.now += 10
            camera.call('z72_xpan_log_metadata', 0x1055f1a3, 0x11, 1, word(FX))
        camera.size()
        head, calls = camera.export()
        self.assertEqual(head['metadata'], [4, 5010, 5030, 3, 0x1055f1a3, 0x11, 1, word(FX)])  # The last line.
        self.assertEqual((calls[0]['seen'], head['ready_ms']), ([5, 5030, 5030, 1], '0'))
        text = bytes(camera.uc.mem_read(camera.symbols['text'], camera.get('text_size')[0]))
        self.assertIn(b'metadata=00000001 00001388 00001388 00000001 1066e2fb 00000011 00000000 00000000\r\n', text)

    def test_repeated_calls_are_counted_and_the_first_and_latest_stay(self):
        camera = Camera(TELE)
        for turn in range(5):
            camera.now += 10
            camera.zoom_in()
        # The first request differs from the others: it found nothing in memory yet.
        self.assertEqual([(call['call'], call['seen']) for call in camera.export()[1]],
                         [('size', [1, 5010, 5010, 1]), ('size', [9, 5020, 5050, 4]), ('decode', [10, 5010, 5050, 5])])
        for number in range(100, 100 + 2 * CALLS):
            camera.now += 10
            camera.size(number=number)
        head, calls = camera.export()
        # Three calls from above and the next ones, then the latest.
        first, end = FIRST_CALLS - 3, 100 + 2 * CALLS
        self.assertEqual([call['file'][0] >> 4 for call in calls],
                         [1] * 3 + [*range(100, 100 + first)] + [*range(end - CALLS + FIRST_CALLS, end)])
        self.assertEqual(head['size_calls'], str(5 + 2 * CALLS))

    def test_playback_and_export_never_wait_for_each_other(self):
        camera = Camera(TELE)
        camera.size()
        camera.set('zoom_log_busy', 1)
        self.assertEqual(camera.zoom_in(), (TELE, TELE))
        head, calls = camera.export()
        self.assertEqual((head['missed'], head['incomplete'], calls), ('2', 'busy', []))
        camera.set('zoom_log_busy', 0)
        self.assertEqual(len(camera.export()[1]), 1)

    def test_only_mapped_memory_is_read(self):
        """The simulator stops at any access outside its memory."""
        for pointer in (0, 0xb2002002, 0xb8000000, 0xb70ffe00, 0xbffffff0, 0xffffffff):
            for file_type in (JPEG, NEF):
                with self.subTest(pointer=hex(pointer), file_type=file_type):
                    camera = Camera(TELE)
                    camera.open(file_type)
                    camera.poke(FILE + 0xc, pointer)
                    camera.poke(FILE + 0x1c, pointer)
                    camera.call('test_size', FILE, *MORE)
                    self.assertEqual(camera.export()[1][0]['sizes'][:2], [0, 0])
        camera = Camera(TELE)
        camera.open()
        camera.poke(FILE + 0xc, ELSEWHERE)
        camera.uc.mem_write(ELSEWHERE + 0x398, struct.pack('<4H', *FX, *GUESS))
        camera.decode()
        self.assertEqual(camera.pair(ELSEWHERE + 0x398), TELE)
        self.assertEqual(camera.export()[1][0]['sizes'], [word(FX), word(GUESS), word(FX), 0, word(TELE), 0])

    def test_a_full_log_fits_into_the_export(self):
        """An export that does not fit is not saved at all. The other sections had 16 KB before."""
        class Busy(Camera):
            def native(self, address):
                super().native(address)
                if address == NATIVE_DECODE:
                    self.poke(RECORD, *[word for _ in range(6) for word in (SMALL, 1, *GUESS, ~0 & 0xffffffff, 1)])
        camera = Busy(TELE)
        camera.poke(VIEW, *[word(FX)] * 20)
        for number in range(1, 1 + CALLS):
            camera.call('z72_xpan_log_metadata', number, 1, 1, 1)
            camera.open(number=number)
            camera.poke(FILE + 0xc, VIEW)
            camera.uc.mem_write(VIEW + 0x398, struct.pack('<2H', *FX))
            camera.decode()
        for number in range(1, 9):  # Cropped photos, and the start of the metadata of two.
            camera.poke(camera.symbols['known_crops'] + 16 * (number - 1), 0xfffffff1 - 16 * number, word(TELE), ~0 & 0xffffffff, 1)
        for number in range(8):
            camera.poke(camera.symbols['waits'] + 20 * number, *[0xffffffff - number] * 5)
        for size in (FX, TELE):
            camera.poke(VIEW, *[0xffffffff] * 3, word(size), *[0xffffffff] * 60)
            camera.call('z72_xpan_stale_metadata', 0xffffffe1, VIEW)
        self.assertEqual(len(camera.export()[1]), CALLS)
        text = bytes(camera.uc.mem_read(camera.symbols['text'], camera.get('text_size')[0]))
        self.assertEqual((text.count(b'memory='), text.count(b'known=')), (18, 8))
        export = (arm_build.ROOT / 'extensions/plugins/diagnostics/export.c').read_text(encoding='utf-8')
        room = int(re.search(r'LOG_BYTES=(\d+)\*1024', export)[1]) * 1024 - 16 * 1024
        self.assertGreater(camera.get('text_size')[0], 20 * 1024)
        self.assertLess(camera.get('text_size')[0], room)

    def test_the_time_of_the_installation_is_noted(self):
        camera = Camera(TELE, ready=False)
        self.assertEqual(camera.export()[0]['ready_ms'], '0')
        self.assertEqual(camera.call('z72_xpan_jpeg_playback_ready'), 1)
        self.assertEqual(camera.export()[0]['ready_ms'], '5000')
        self.assertEqual(camera.zoom_in(), (TELE, TELE))


def open_gate():
    """The metadata hook of Open Gate, with what it needs from the rest of the module."""
    source = (arm_build.ROOT / 'extensions/plugins/movie_open_gate/playback.c').read_text(encoding='utf-8')
    line = '#include "open_gate_playback_preview.h"'
    assert source.count(line) == 1
    source = source.replace(line, 'static const unsigned char preview_data[300]={0};')
    return source + """
#include "../plugins/photo_xpan/xpan.h"
struct z72_services provided={
    .stale_photo=z72_xpan_stale_metadata,.photo_metadata=z72_xpan_log_metadata,.playback_hooks=hook_state
};
const struct z72_services *const z72_services=&provided;
u32 service_words=sizeof(provided)/4;
u32 z72_playback_translate(u32 address) { return address>=0x1063dc00 && address<0x10674000 ? address+0x9cb83540 : address; }
u32 test_cached(u32 entry,u32 file,u32 caller) { return metadata_cached(entry,file,caller); }
enum z72_inline_result z72_inline_call_install(const struct z72_inline_site *s,u32 t) { (void)s; (void)t; return 1; }
enum z72_inline_result z72_inline_entry_restore(const struct z72_inline_site *s,u32 t) { (void)s; (void)t; return 1; }
enum z72_inline_result z72_inline_call_restore(const struct z72_inline_site *s,u32 t) { (void)s; (void)t; return 1; }
"""


class NewPhotoTests(unittest.TestCase):
    """Camera logs: for a photo taken since power-on, the size in the camera's memory is that of the whole one.
    Writing the real one there is lost before the next question. Read from the card, it is right."""
    ENTRY, INFO, LOADED, GET_INFO, FORGET = 0xb2000100, 0xb2000200, 0x10567fb8, 0x105294b0, 0x10567ffe
    OPEN, REOPEN, ZOOM, LIST = 0xad1f1231, 0xad1f183b, 0xad1f6045, 0x105a22c1

    @classmethod
    def setUpClass(cls):
        class Memory(Camera):
            card_ready = True  # Whether the camera can read the whole file.

            def stand_in(self, uc, address, size, user):
                if address == METADATA & ~1:
                    self.passed = [uc.reg_read(r) for r in (UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3,
                                                            UC_ARM_REG_R12, UC_ARM_REG_LR, UC_ARM_REG_SP)]
                    uc.reg_write(UC_ARM_REG_PC, uc.reg_read(UC_ARM_REG_LR))
                    return uc.reg_write(UC_ARM_REG_CPSR, uc.reg_read(UC_ARM_REG_CPSR) | 0x20)
                if address not in (cls.LOADED, cls.GET_INFO, cls.FORGET):
                    return super().stand_in(uc, address, size, user)
                assert uc.reg_read(UC_ARM_REG_R0) == cls.ENTRY
                if address == cls.GET_INFO:
                    uc.mem_write(cls.INFO, bytes(self.memory))
                if address == cls.FORGET:
                    self.loaded = 0
                uc.reg_write(UC_ARM_REG_R0, self.loaded if address == cls.LOADED else cls.INFO)
                uc.reg_write(UC_ARM_REG_PC, uc.reg_read(UC_ARM_REG_LR))
                uc.reg_write(UC_ARM_REG_CPSR, uc.reg_read(UC_ARM_REG_CPSR) | 0x20)

            def size(self):
                return struct.unpack_from('<2H', self.memory, 12)

            def native(self, address):
                """The size of the photo comes from the metadata in memory. The record always has the whole one."""
                self.stock = self.size()
                super().native(address)
                if address == NATIVE_DECODE and self.uc.mem_read(FILE + 4, 1)[0] == NEF:
                    self.poke(RECORD + 24 * 4 + 8, *self.whole)

            def asks(self, caller, file):
                """What native code gets from the metadata for one view."""
                if caller in (cls.OPEN, cls.REOPEN, cls.ZOOM):  # These calls are ours.
                    self.call('test_before', file, caller)
                if self.call('test_cached', cls.ENTRY, file, caller) != 1:
                    self.reads += 1
                    self.loaded = 1
                    self.memory[12:16] = struct.pack('<2H', *(self.embedded if self.card_ready else (0, 0)))
                return self.size()

            def take(self, size, embedded, file_type=NEF, number=0x37a100, whole=None):
                self.loaded, self.reads, self.embedded, self.whole = 1, 0, embedded, whole or size
                self.memory = bytearray(range(64)) + bytes(192)
                self.memory[12:16] = struct.pack('<2H', *size)
                self.open(file_type, number=number)
                self.poke(FILE + 0xc, VIEW)
                return number << 4 | file_type

            def writing(self, still=True):
                """Right after the shot nothing in the file can be read."""
                self.card_ready, self.failing = not still, (SMALL, LARGE, FULL) if still else ()

            def views(self, file, *callers):
                """The camera asks for the metadata first, then decodes."""
                sizes = []
                for caller in callers:
                    sizes.append(self.asks(caller, file))
                    self.decode()
                return sizes
        cls.Memory = Memory
        Memory.build(dict(SOURCES, cache=open_gate()),
                     (*EXPORTED, 'test_cached', 'test_before', 'test_target', 'photo_metadata'), 1)

    def camera(self, **options):
        camera = self.Memory(FX, **options)
        camera.poke(camera.symbols['playback_installed'], 1)
        return camera

    def test_every_zoom_of_a_new_photo_gets_the_real_size(self):
        for whole, crops in SIZES.items():
            for crop in (*crops, *([(8256, 4640)] if whole == FX else [])):
                with self.subTest(whole=whole, crop=crop):
                    camera = self.camera()
                    file = camera.take(whole, crop)
                    self.assertEqual(camera.asks(self.OPEN, file), whole)  # Nothing is known yet.
                    camera.decode()
                    self.assertEqual((camera.photo, camera.record(4)[2:4], camera.reads), (crop, crop, 0))
                    for caller in (self.REOPEN, *[self.ZOOM] * 6, self.OPEN, self.REOPEN, self.ZOOM):
                        self.assertEqual(camera.asks(caller, file), crop)
                        camera.decode()
                        # As for a photo from the card: native code itself has the real size now.
                        self.assertEqual((camera.stock, camera.photo, camera.record(4)[2:4]), (crop, crop, crop))
                    self.assertEqual(camera.reads, 1)

    def test_the_first_zoom_is_right_if_the_photo_was_opened_while_it_was_written(self):
        for whole, crops in SIZES.items():
            for crop in (*crops, *([(8256, 4640)] if whole == FX else [])):
                with self.subTest(whole=whole, crop=crop):
                    camera = self.camera()
                    file = camera.take(whole, crop)
                    camera.writing()
                    self.assertEqual(camera.views(file, self.OPEN, self.REOPEN), [whole] * 2)
                    self.assertEqual(camera.reads, 0)  # The camera would keep the error.
                    camera.writing(False)
                    self.assertEqual(camera.views(file, *[self.ZOOM] * 4, self.OPEN, self.REOPEN), [crop] * 6)
                    self.assertEqual((camera.reads, camera.photo, camera.record(4)[2:4]), (1, crop, crop))

    def test_a_file_that_is_finished_between_the_two_steps_of_opening(self):
        camera = self.camera()
        file = camera.take(FX, TELE)
        camera.writing()
        self.assertEqual(camera.views(file, self.OPEN), [FX])
        camera.writing(False)
        self.assertEqual(camera.views(file, self.REOPEN, self.ZOOM, self.ZOOM), [TELE] * 3)
        self.assertEqual(camera.reads, 1)

    def test_a_whole_photo_is_not_read_again_after_waiting(self):
        for whole in SIZES:
            with self.subTest(whole=whole):
                camera = self.camera()
                file = camera.take(whole, whole)
                camera.writing()
                self.assertEqual(camera.views(file, self.OPEN, self.REOPEN), [whole] * 2)
                camera.writing(False)
                self.assertEqual(camera.views(file, *[self.ZOOM] * 3, self.OPEN), [whole] * 4)
                self.assertEqual(camera.reads, 0)

    def test_a_file_that_cannot_be_read_keeps_the_native_behavior(self):
        camera = self.camera()
        file = camera.take(FX, TELE)
        camera.writing()
        self.assertEqual(camera.views(file, self.OPEN, self.REOPEN, *[self.ZOOM] * 9), [FX] * 11)
        self.assertEqual(camera.reads, 0)
        camera.writing(False)
        self.assertEqual(camera.views(file, self.ZOOM), [TELE])

    def test_the_number_of_a_deleted_photo_is_used_again(self):
        """The new file is still being written when it is opened, and the old crop is known."""
        for crop in (TELE, (5952, 3968), FX):
            with self.subTest(crop=crop):
                camera = self.camera()
                camera.views(camera.take(FX, TELE), self.OPEN, self.ZOOM)
                file = camera.take(FX, crop)
                camera.writing()
                self.assertEqual(camera.views(file, self.OPEN, self.REOPEN, self.ZOOM), [FX] * 3)
                self.assertEqual(camera.reads, 0)
                camera.writing(False)
                self.assertEqual(camera.views(file, self.ZOOM, self.ZOOM), [crop] * 2)
                self.assertEqual(camera.reads, crop != FX)

    def test_the_log_shows_what_a_waiting_photo_got(self):
        camera = self.camera()
        file = camera.take(FX, TELE)
        camera.writing()
        camera.views(file, self.OPEN)
        camera.now += 40
        camera.views(file, self.REOPEN)
        self.assertEqual(camera.export()[0]['waited'], [file, 5040, self.REOPEN, 5040, 5])
        camera.writing(False)
        camera.now += 1000
        camera.views(file, self.ZOOM)
        camera.now += 1000
        camera.views(file, self.ZOOM)
        head = camera.export()[0]
        self.assertEqual((head['waited'], head['known']), ([file, 5040, self.ZOOM, 6040, word(TELE)], [file, word(TELE), 0, 1]))

    def test_several_photos_wait_at_the_same_time(self):
        camera = self.camera()
        crops = [(TELE, FX, (5952, 3968))[number % 3] for number in range(8)]
        for number, crop in enumerate(crops, 1):
            file = camera.take(FX, crop, number=number)
            camera.writing()
            camera.views(file, self.OPEN)
        camera.writing(False)
        for number, crop in enumerate(crops, 1):
            file = camera.take(FX, crop, number=number)
            self.assertEqual((camera.views(file, self.ZOOM), camera.reads), ([crop], crop != FX))

    def test_a_known_crop_costs_no_question_for_each_zoom(self):
        camera = self.camera()
        file = camera.take(FX, TELE)
        camera.views(file, self.OPEN, self.REOPEN)
        camera.queries = []
        for _ in range(3):
            camera.asks(self.ZOOM, file)
        self.assertEqual(camera.queries, [])
        camera.call('test_before', file ^ NEF ^ JPEG, self.OPEN)  # The JPEG with the same number.
        self.assertEqual(camera.queries, [])

    def test_playback_goes_on_with_the_registers_it_had(self):
        camera = self.camera()
        file = camera.take(FX, TELE)
        camera.writing()
        camera.decode()
        camera.writing(False)
        camera.uc.reg_write(UC_ARM_REG_R12, 0x1212)
        camera.queries = []
        camera.call('photo_metadata', file, *MORE)
        self.assertEqual(camera.passed, [file, *MORE, 0x1212, arm_build.STOP | 1, arm_build.STACK])
        self.assertEqual(camera.queries, [FULL])

    def test_only_the_three_calls_for_a_photo_are_redirected(self):
        camera = self.camera()
        ours = camera.symbols['photo_metadata'] | 1
        for site in (0x1066dcec, 0x1066e2f6, 0x10672b00):
            self.assertEqual(camera.call('test_target', site, METADATA), ours)
            self.assertEqual(camera.call('test_target', site, 0x1060bf27), 0x1060bf27)
            branches = (arm_build.SDK / 'playback/playback_shadow_native.h').read_text(encoding='utf-8')
            self.assertIn('{0x%xu,0x1060bf2bu,1u}' % (site - 0x1063dc00), branches)
        for site in (0x10660d2c, 0x106622c4, 0x10662a5a, 0x1066dcf0):
            self.assertEqual(camera.call('test_target', site, METADATA), METADATA)

    def test_a_zoom_as_the_first_step_is_right_from_the_second_one_on(self):
        camera = self.camera()
        file = camera.take(FX, TELE)
        sizes = []
        for _ in range(3):
            sizes.append(camera.asks(self.ZOOM, file))
            camera.decode()
        self.assertEqual(sizes, [FX, TELE, TELE])

    def test_only_playback_of_a_photo_reads_it_again(self):
        for caller in (self.OPEN, self.REOPEN, self.ZOOM, 0x1066dcf1, 0x1066e2fb, 0x10672b05, self.LIST, 0x1055f1a3):
            camera = self.camera()
            file = camera.take(FX, TELE)
            camera.decode()
            wrong = caller in (self.LIST, 0x1055f1a3)
            self.assertEqual((camera.asks(caller, file), camera.reads), (FX, 0) if wrong else (TELE, 1))

    def test_other_photos_are_left_alone(self):
        for size, embedded, file_type in ((FX, FX, NEF), (FX, TELE, JPEG), ((8256, 4640), (8256, 4640), NEF),
                                          (TELE, TELE, NEF), (FX, (3872, 2576), NEF), ((6192, 4128), TELE, NEF)):
            with self.subTest(size=size, embedded=embedded, file_type=file_type):
                camera = self.camera()
                file = camera.take(size, embedded, file_type, whole=FX if size == TELE else None)
                for caller in (self.OPEN, self.REOPEN, self.ZOOM, self.ZOOM):
                    self.assertEqual(camera.asks(caller, file), size)
                    camera.decode()
                self.assertEqual(camera.reads, 0)

    def test_a_file_that_could_not_be_read_is_read_again(self):
        camera = self.camera()
        file = camera.take(FX, TELE)
        camera.decode()
        camera.card_ready = False
        self.assertEqual([camera.asks(self.ZOOM, file) for _ in range(2)], [(0, 0)] * 2)
        camera.card_ready = True
        self.assertEqual([camera.asks(self.ZOOM, file) for _ in range(5)], [TELE] * 5)
        self.assertEqual(camera.reads, 3)

    def test_it_gives_up_if_reading_does_not_help(self):
        camera = self.camera()
        file = camera.take(FX, TELE)
        camera.decode()
        camera.embedded = FX  # What the metadata would get. The query still knows the crop.
        for _ in range(9):
            self.assertEqual(camera.asks(self.ZOOM, file), FX)
        self.assertEqual(camera.reads, 3)

    def test_another_photo_with_the_same_number_keeps_its_own_size(self):
        """From another card, or taken after the first one was deleted."""
        for known in (TELE, (5952, 3968)):
            for real in (FX, TELE, (5952, 3968)):
                for size in {FX, real}:
                    with self.subTest(known=known, real=real, size=size):
                        camera = self.camera()
                        camera.take(FX, known)
                        camera.decode()
                        file = camera.take(size, real, whole=FX)
                        for caller in (self.OPEN, self.REOPEN, self.ZOOM, self.ZOOM):
                            got = camera.asks(caller, file)
                            self.assertIn(got, (size, real))
                            camera.decode()
                            self.assertEqual((camera.photo, camera.record(4)[2:4]), (real, real))
                        self.assertEqual(got, real)
                        self.assertLessEqual(camera.reads, 2)

    def test_the_last_eight_cropped_photos_are_known(self):
        camera = self.camera()
        for number in range(1, 12):
            camera.take(FX, TELE if number % 2 else (5952, 3968), number=number)
            camera.decode()
            camera.decode()
        for number in range(1, 12):
            crop = TELE if number % 2 else (5952, 3968)
            file = camera.take(FX, crop, number=number)
            self.assertEqual(camera.asks(self.ZOOM, file), crop if number > 3 else FX)

    def test_metadata_that_is_not_loaded_is_left_alone(self):
        for loaded, ready in ((0, 1), (2, 1), (1, 0)):
            camera = self.camera()
            camera.poke(camera.symbols['playback_installed'], ready)
            file = camera.take(FX, TELE)
            camera.decode()
            camera.loaded = loaded
            self.assertEqual(camera.call('test_cached', self.ENTRY, file, self.ZOOM), loaded)
            self.assertEqual(camera.loaded, loaded)  # Not invalidated.

    def test_the_log_shows_the_metadata_before_and_after(self):
        camera = self.camera()
        file = camera.take(FX, TELE)
        camera.decode()
        for _ in range(3):
            camera.asks(self.ZOOM, file)
        camera.call('test_export')
        text = bytes(camera.uc.mem_read(camera.symbols['text'], camera.get('text_size')[0])).decode('ascii')
        lines = [line.split('=') for line in text.split('\r\n') if line.startswith(('memory=', 'known='))]
        lines = [(key, [int(word, 16) for word in words.split()]) for key, words in lines]
        words = [*struct.unpack('<16I', bytes(range(64))), *[0] * 48]
        expected = []
        for size in (FX, TELE):
            words[3] = word(size)
            expected += [('memory', [file, self.INFO]), *(('memory', words[i:i + 8]) for i in range(0, 64, 8))]
        self.assertEqual(lines, [*expected, ('known', [file, word(TELE), 0, 1])])


class MetadataCacheTests(unittest.TestCase):
    """The hook of Open Gate that also feeds the log. For movies it must answer as it did before."""
    ENTRY, INFO, HANDLE = 0xb2000100, 0xb2000200, 0x77
    LOADED, GET_INFO, GET_TYPE, FORGET = 0x10567fb8, 0x105294b0, 0x1055df28, 0x10567ffe

    def test_only_a_movie_without_a_size_or_a_stale_photo_is_loaded_again(self):
        class Cache(arm_build.Program):
            peek, poke, stand_in = Camera.peek, Camera.poke, arm_build.Program._native
        Cache.build({'cache': open_gate() + """
u32 noted[4],stale;
void z72_xpan_log_metadata(u32 a,u32 b,u32 c,u32 d) { noted[0]=a; noted[1]=b; noted[2]=c; noted[3]=d; }
int z72_xpan_stale_metadata(u32 file,const u32 *info) { return stale && file==0x77 && (u32)info==0xb2000200; }
enum z72_inline_result z72_inline_entry_install(const struct z72_inline_site *s,u32 t) { (void)s; (void)t; return 1; }
"""}, ('test_cached', 'service_words'), 1)
        movie = (0x1066e2fb, 0x1066dcf1, 0x1055f1a3)
        # The last three are the copied code, as in a log of the camera.
        photo = (0x1066e2fb, 0x1066dcf1, 0x10672b05, 0xad1f183b, 0xad1f1231, 0xad1f6045)
        # With neither photo crop nor teleconverter in Feature modules, only the movies are left.
        for ready, cached, stale, crops in itertools.product((0, 1), (0, 1, 2), (0, 1), (1, 0)):
            for caller in (0x10123457, *{*movie, *photo}):
                for state, size, kind in ((0x80, 0, 4), (0x80, 0, 1), (0x80, word(FX), 4), (0, 0, 4)):
                    with self.subTest(ready=ready, cached=cached, caller=hex(caller), stale=stale, crops=crops, state=state, size=size, kind=kind):
                        cache, asked, forgotten = Cache(), [], []
                        cache.uc = Uc(UC_ARCH_ARM, UC_MODE_THUMB)
                        cache.uc.ctl_set_cpu_model(UC_CPU_ARM_CORTEX_A15)
                        for address, length in ((arm_build.BASE, 0x100000), (arm_build.STACK - 0x100000, 0x200000),
                                                (arm_build.STOP, 0x1000), (0x10000000, 0x1000000), (0xb2000000, 0x1000)):
                            cache.uc.mem_map(address, length)
                        for address, data in cache.image:
                            cache.uc.mem_write(address, data)
                        cache.native = {self.LOADED: lambda r: cached, self.GET_TYPE: lambda r: kind,
                                        self.FORGET: lambda r: forgotten.append(r[0]) or 0,
                                        self.GET_INFO: lambda r: asked.append(r[0]) or self.INFO}
                        cache.uc.hook_add(UC_HOOK_CODE, cache.stand_in, begin=0x10000000, end=0x10ffffff)
                        cache.poke(cache.symbols['playback_installed'], ready)
                        cache.poke(self.INFO + 0xc, size)
                        cache.byte(self.INFO + 0x16, state)
                        cache.poke(cache.symbols['stale'], stale)
                        if not crops:
                            cache.poke(cache.symbols['provided'], *[0] * cache.peek(cache.symbols['service_words'])[0])
                        looked = ready and cached == 1 and caller != 0x10123457
                        again = looked and caller in movie and (state, size, kind) == (0x80, 0, 4)
                        forget = looked and stale and crops and caller in photo
                        answer = [cache.call('test_cached', self.ENTRY, self.HANDLE, caller) for _ in range(2)]
                        self.assertEqual(answer, [0, 0] if forget else [0 if again else cached, cached])
                        self.assertEqual(forgotten, [self.ENTRY] * 2 if forget else [])
                        self.assertEqual(asked, [self.ENTRY] * 2 if looked else [])
                        self.assertEqual(cache.peek(cache.symbols['noted'], 4),
                                         (caller, self.HANDLE, cached, size if looked else 0) if crops else (0,) * 4)
                        self.assertEqual(cache.peek(self.INFO + 0xc)[0], size)


    def test_a_busy_core_does_not_leave_the_hooks_out(self):
        class Hooks(arm_build.Program):
            peek, poke = Camera.peek, Camera.poke
        source = open_gate()
        stub = "enum z72_inline_result z72_inline_call_install(const struct z72_inline_site *s,u32 t) { (void)s; (void)t; return 1; }"
        self.assertEqual(source.count(stub), 1)
        Hooks.build({'cache': source.replace(stub, """
u32 busy,wrong,installs,removed;
static enum z72_inline_result change(const struct z72_inline_site *s)
{
    ++installs;
    if (s->site==wrong) return Z72_INLINE_MISMATCH;
    if (s->site!=0x1055e1eau || !busy) return Z72_INLINE_READY;
    --busy;
    return Z72_INLINE_BUSY;
}
enum z72_inline_result z72_inline_call_install(const struct z72_inline_site *s,u32 t) { (void)t; return change(s); }
enum z72_inline_result z72_inline_entry_install(const struct z72_inline_site *s,u32 t) { (void)t; return change(s); }
void z72_xpan_log_metadata(u32 a,u32 b,u32 c,u32 d) { (void)a; (void)b; (void)c; (void)d; }
int z72_xpan_stale_metadata(u32 file,const u32 *info) { (void)file; (void)info; return 0; }
u32 told[2];
void test_install(void) { install_playback_hooks(); told[0]=hook_state(&told[1]); }
""")}, ('test_install',), 1)
        # The third hook has photos read again. Eight tries, then none of the nine stays.
        for busy, wrong, installed, told, installs in ((0, 0, 1, (1, 0), 9), (3, 0, 1, (1, 3), 12), (7, 0, 1, (1, 7), 16),
                                                       (99, 0, 0, (0x120, 7), 10), (0, 0x1055e1ea, 0, (0x122, 0), 3)):
            with self.subTest(busy=busy, wrong=wrong):
                hooks = Hooks()
                hooks.uc = Uc(UC_ARCH_ARM, UC_MODE_THUMB)
                hooks.uc.ctl_set_cpu_model(UC_CPU_ARM_CORTEX_A15)
                for address, length in ((arm_build.BASE, 0x100000), (arm_build.STACK - 0x100000, 0x200000), (arm_build.STOP, 0x1000)):
                    hooks.uc.mem_map(address, length)
                for address, data in hooks.image:
                    hooks.uc.mem_write(address, data)
                hooks.poke(hooks.symbols['busy'], busy)
                hooks.poke(hooks.symbols['wrong'], wrong)
                hooks.call('test_install')
                self.assertEqual(hooks.peek(hooks.symbols['told'], 2), told)
                self.assertEqual(hooks.peek(hooks.symbols['playback_installed'])[0], installed)
                self.assertEqual(hooks.peek(hooks.symbols['installs'])[0], installs)


if __name__ == '__main__':
    unittest.main()
