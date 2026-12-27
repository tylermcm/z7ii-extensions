# SPDX-License-Identifier: MIT
"""Playback uses the real size of a cropped full-size JPEG inside a NEF. Compiled for ARM, no firmware bytes."""
from pathlib import Path
import re
import struct
import sys
import unittest
from unicorn import Uc, UC_ARCH_ARM, UC_MODE_THUMB, UC_HOOK_CODE
from unicorn.arm_const import (UC_ARM_REG_CPSR, UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_R0, UC_ARM_REG_SP,
                               UC_CPU_ARM_CORTEX_A15)

sys.path.insert(0, str(Path(__file__).resolve().parent / 'live_zoom'))
import arm_build

FILE, VIEW, RECORD, ELSEWHERE, PAGE_TABLE = 0xb2001000, 0xb2002000, 0xb2003000, 0xb7001000, 0xb2b74000
SIZE_QUERY, CLOCK, FULL, SMALL, LARGE = 0x1055dd58, 0x1062e59c, 1, 4, 5
NATIVE_SIZE, NATIVE_DECODE = 0x1055f0ba, 0x1056587a
# The entry stubs continue in native code, which later pops these registers and the return address.
CONTINUED = {NATIVE_SIZE: 10, NATIVE_DECODE: 6}
SIZES = {(8256, 5504): ((5952, 3968), (4032, 2688)), (8256, 4640): ((5952, 3344), (4032, 2264)),
         (5408, 3600): ((3872, 2576), (2720, 1808))}
FX, TELE = (8256, 5504), (4032, 2688)
PREVIEWS = {SMALL: (640, 424), LARGE: (1620, 1080)}
GUESS = (1600, 1064)  # What native code infers for a preview.
JPEG, NEF = 0, 1
CALLS, FIRST_CALLS = 24, 8
MORE = (0x1111, 0x2222, 0x3333)  # Arguments that our hooks know nothing about.


def setUpModule():
    arm_build.Program.build({
        'playback': '''#include "../plugins/photo_xpan/jpeg_playback.c"
u32 test_size(u32 file,u32 b,u32 c,u32 d) { return playback_size((u8 *)file,b,c,d); }
u32 test_decode(u32 file,u32 b,u32 c,u32 d) { return playback_decode((u8 *)file,b,c,d); }
void test_ready(void) { ready=1; }
''',
        'stubs': '''#include "features.h"
#include "diagnostics.h"
int z72_inline_entry_install(const z72_u32 *site,z72_u32 target);
int z72_inline_entry_install(const z72_u32 *site,z72_u32 target) { (void)site; (void)target; return 1; }
const struct z72_feature *const z72_feature_registry[]={0};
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
'''}, ('test_size', 'test_decode', 'test_ready', 'test_export', 'z72_xpan_jpeg_playback_ready',
          'z72_xpan_log_metadata'), 1)


class Camera(arm_build.Program):
    """Native code that takes every NEF for a whole photo of the stock size."""
    def __init__(self, embedded, stock=FX, kind=1, ready=True):
        self.uc, self.embedded, self.stock, self.kind = Uc(UC_ARCH_ARM, UC_MODE_THUMB), embedded, stock, kind
        self.now, self.queries, self.failing, self.decoded = 5000, [], (), None
        self.keeps_size = False  # Native code leaves the size of the photo as it is.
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
                uc.mem_write(out, struct.pack('<2H', *{FULL: self.embedded}.get(kind) or PREVIEWS[kind]))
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
            # Everything in a record comes from the size of the photo or of the preview.
            self.decoded = self.photo
            self.poke(FILE + 0x1c, RECORD)
            records = [(FULL, self.kind, *self.photo, *self.photo), (SMALL, 1, *GUESS, 0, 0), (LARGE, 1, *GUESS, 0, 0),
                       *self.extra]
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
        return self.photo, self.record(0)[2:4]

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
                with self.subTest(stock=stock, crop=crop):
                    self.assertEqual(Camera(crop, stock).zoom_in(), (crop, crop))

    def test_other_sizes_are_left_alone(self):
        for stock in SIZES:
            for embedded in (stock, (6192, 4128), (4128, 2752)):
                with self.subTest(stock=stock, embedded=embedded):
                    self.assertEqual(Camera(embedded, stock).zoom_in(), (stock, stock))

    def test_every_request_gives_the_real_size_of_a_nef(self):
        for request in range(4):
            with self.subTest(request=request):
                camera = Camera(TELE)
                camera.size(request=request)
                self.assertEqual(camera.photo, TELE)
                self.assertEqual(camera.preview, PREVIEWS[request + 3] if request in (1, 2) else GUESS)

    def test_a_size_kept_from_before_is_corrected(self):
        """Zooming in may use what the preview or the time before our hooks left in memory."""
        for before in ('preview', 'no request'):
            for kind in (0, 1, 2, 0x101):
                with self.subTest(before=before, kind=kind):
                    camera = Camera(TELE, kind=kind)
                    if before == 'preview':
                        camera.size(request=2)
                    camera.keeps_size = True
                    camera.open()
                    camera.poke(FILE + 0xc, VIEW)
                    camera.uc.mem_write(VIEW + 0x398, struct.pack('<4H', *FX, *GUESS))
                    camera.decode()
                    # Native code already works with the real size, also for words that nobody corrects.
                    # Without an earlier answer for this photo, that begins with the next decode.
                    known = TELE if before == 'preview' else FX
                    self.assertEqual((camera.decoded, camera.photo), (known, TELE))
                    self.assertEqual(camera.record(0), (FULL, kind, *TELE, *known))
                    self.assertEqual(camera.export()[1][-1]['reason'], 'checked' if known == TELE else 'size_left')
                    camera.decode()
                    self.assertEqual(camera.record(0), (FULL, kind, *TELE, *TELE))
                    camera.size()
                    self.assertEqual(camera.photo, TELE)

    def test_a_record_of_another_kind_needs_a_size_of_the_whole_photo(self):
        class Fixed(Camera):  # Native code that takes the sizes for a decode from somewhere else.
            def native(self, address):
                super().native(address)
                if address == NATIVE_DECODE:
                    self.uc.mem_write(VIEW + 0x398, struct.pack('<2H', *FX))
                    self.poke(RECORD, *self.first)
        for kind in (0, 2, 0x10001):
            for size, real in ((FX, TELE), ((8256, 4640), (8256, 4640)), ((8288, 5520), (8288, 5520)),
                               ((4128, 2752), (2016, 1344)), ((4120, 2752), (4120, 2752)), ((8256, 0x15580), (8256, 0x15580))):
                with self.subTest(kind=kind, size=size):
                    camera = Fixed(TELE)
                    camera.first = (0x700 | FULL, kind, *size, *FX)
                    camera.size()
                    camera.decode()
                    self.assertEqual(camera.record(0), (0x700 | FULL, kind, *real, *FX))
                    self.assertEqual(camera.photo, TELE)

    def test_a_reduced_record_gets_the_same_part_of_the_real_size(self):
        class Reduced(Camera):  # Native code that decodes the full JPEG smaller, whatever size the photo has.
            def native(self, address):
                super().native(address)
                if address == NATIVE_DECODE:
                    self.poke(RECORD, *self.first)
        for stock, crops in SIZES.items():
            for crop in (*crops, stock):
                for shift in (1, 2, 3):
                    for kind in (0, 1, 2):
                        with self.subTest(stock=stock, crop=crop, shift=shift, kind=kind):
                            camera = Reduced(crop, stock)
                            small = [side >> shift for side in stock]
                            camera.first = (FULL, kind, *small, *small)
                            camera.size(request=2)
                            camera.decode()
                            real = [side >> shift for side in crop]
                            if kind == 1:  # As before: always the size of the file, if that is a crop.
                                real = crop if crop != stock or crop == (8256, 4640) else small
                            self.assertEqual(camera.record(0), (FULL, kind, *real, *small))
                            self.assertEqual(camera.photo, crop)
                            reason = 'whole_photo' if crop == stock else 'size_left'  # Words 4 and 5.
                            self.assertEqual(camera.export()[1][-1]['reason'], reason)
        # The same width and height, but nothing says that this photo is one of our crops.
        camera = Reduced(TELE, (4128, 2752))
        camera.first = (FULL, 2, 4128, 2752, 0, 0)
        camera.size(request=2)
        camera.decode()
        self.assertEqual(camera.record(0), camera.first)

    def test_a_photo_cropped_to_16_9_is_not_taken_for_a_whole_16_9_photo(self):
        for kind in (0, 1, 2):
            camera = Camera((8256, 4640), kind=kind)
            for request in (2, 2, 1, 0, 2):
                with self.subTest(kind=kind, request=request):
                    camera.now += 50
                    camera.size(request=request)
                    self.assertEqual(camera.photo, (8256, 4640))
                    camera.now += 50
                    camera.decode()
                    self.assertEqual((camera.photo, camera.decoded), ((8256, 4640),) * 2)
                    self.assertEqual(camera.record(0), (FULL, kind, 8256, 4640, 8256, 4640))

    def test_an_answer_from_before_the_file_was_loaded_is_not_kept(self):
        class Late(Camera):  # The file tells its real size only after native code has decoded something.
            def native(self, address):
                if address == NATIVE_DECODE:
                    self.embedded = TELE
                super().native(address)
        for kind in (0, 1, 2):
            for pause in (0, 1500):
                with self.subTest(kind=kind, pause=pause):
                    camera = Late(FX, kind=kind)
                    camera.size(request=2)
                    self.assertEqual(camera.photo, FX)
                    camera.now += pause
                    camera.decode()
                    self.assertEqual((camera.photo, camera.record(0)[2:4]), (TELE, TELE))
                    camera.now += 20
                    camera.size(request=2)
                    self.assertEqual(camera.photo, TELE)
        camera = Camera(FX)
        camera.size(request=2)
        camera.embedded = TELE
        for request in (0, 2):  # Request 0 always asks, and what it hears counts for the others.
            camera.size(request=request)
            self.assertEqual(camera.photo, TELE)

    def test_before_a_decode_only_our_own_correction_is_put_back(self):
        for size, elsewhere, seen in ((FX, False, TELE), (FX, True, FX), ((1620, 1080), False, (1620, 1080))):
            with self.subTest(size=size, elsewhere=elsewhere):
                camera = Camera(TELE)
                camera.size(request=2)
                view, before = ELSEWHERE if elsewhere else VIEW, []
                camera.poke(FILE + 0xc, view)
                camera.uc.mem_write(view + 0x398, struct.pack('<2H', *size))
                camera.native = lambda address: before.append(camera.pair(view + 0x398))
                camera.poke(FILE + 0x1c, RECORD)
                camera.decode()
                self.assertEqual(before, [seen])

    def test_the_size_of_another_photo_is_left_alone(self):
        """When a decode starts, the file can still point to the size of the photo before it."""
        class Moving(Camera):
            def native(self, address):
                if address == NATIVE_DECODE:
                    self.asked_before = list(self.queries)
                    self.poke(FILE + 0xc, ELSEWHERE)
                    self.uc.mem_write(ELSEWHERE + 0x398, struct.pack('<4H', *FX, *GUESS))
                    return self.poke(FILE + 0x1c, RECORD)
                super().native(address)
        for seen_before in (False, True):
            with self.subTest(seen_before=seen_before):
                camera = Moving(TELE)
                if seen_before:  # The cropped photo used the same structure earlier.
                    camera.size(request=2, number=2)
                camera.embedded = FX
                camera.size(request=2, number=1)
                camera.embedded, camera.queries = TELE, []
                camera.open(number=2, request=2)
                camera.poke(FILE + 0xc, VIEW)
                camera.decode()
                self.assertEqual((camera.photo, camera.pair(ELSEWHERE + 0x398)), (FX, TELE))
                self.assertEqual(camera.asked_before, [])

    def test_a_record_of_another_stream_that_native_code_takes_from_our_size(self):
        """A choice: the size of the photo is the real one after every request, not only after request 0 as
        before. If native code derives the RAW picture from it, the log says so."""
        class Derived(Camera):
            def native(self, address):
                if address == NATIVE_DECODE:
                    self.extra = [(0, 1, *self.photo, 0, 0)]
                super().native(address)
        for request in range(4):
            for embedded, reason in ((TELE, 'other_crop'), (FX, 'whole_photo')):
                with self.subTest(request=request, embedded=embedded):
                    camera = Derived(embedded)
                    camera.size(request=request)
                    camera.decode()
                    self.assertEqual(camera.record(3)[2:4], embedded)
                    self.assertEqual(camera.export()[1][-1]['reason'], reason)

    def test_records_of_other_streams_are_left_alone(self):
        camera = Camera(TELE)
        camera.extra = [(stream, kind, *FX, 0, 0) for stream, kind in ((0, 1), (2, 1), (3, 0))]
        camera.zoom_in()
        self.assertEqual([camera.record(i) for i in (3, 4, 5)], camera.extra)
        self.assertEqual(set(camera.queries), {FULL, SMALL, LARGE})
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
                        self.assertEqual((camera.photo, camera.decoded), (stock, stock))
                        previews = [PREVIEWS[s] if cropped else GUESS for s in (SMALL, LARGE)]
                        self.assertEqual([camera.record(i) for i in range(3)],
                                         [(FULL, kind, *stock, *stock), (SMALL, 1, *previews[0], 0, 0),
                                          (LARGE, 1, *previews[1], 0, 0)])

    def test_a_jpeg_of_the_whole_photo_next_to_a_cropped_nef(self):
        """Both files of a pair have the same number. Only the NEF is corrected."""
        camera = Camera(TELE)
        for file_type, size in ((JPEG, FX), (NEF, TELE), (JPEG, FX), (NEF, TELE)):
            for request in (1, 0):
                camera.size(file_type, request, number=7)
                camera.decode()
                self.assertEqual((camera.photo, camera.record(0)[2:4]), (size, size))

    def test_a_whole_photo_is_asked_for_once(self):
        camera = Camera(FX)
        for request in (1, 2):
            camera.size(request=request)
            camera.decode()
            self.assertEqual((camera.photo, camera.preview), (FX, PREVIEWS[request + 3]))
        # A decode always asks, as it did before for the record of the full JPEG.
        self.assertEqual(camera.queries.count(FULL), 1 + 2)
        # Another photo, and later another one with the same number.
        camera.embedded = TELE
        camera.size(request=2, number=2)
        self.assertEqual(camera.photo, TELE)
        camera.now += 1001
        camera.size(request=2, number=1)
        self.assertEqual(camera.photo, TELE)

    def test_only_the_size_of_a_whole_photo_needs_another_question(self):
        for stock in ((6192, 4128), (4128, 2752), (5504, 5504), TELE):
            with self.subTest(stock=stock):
                camera = Camera(TELE, stock, kind=0)
                camera.size(request=2)
                camera.decode()
                self.assertNotIn(FULL, camera.queries)
                self.assertEqual((camera.photo, camera.record(0)[2:4]), (stock, stock))

    def test_a_failed_question_changes_nothing(self):
        camera = Camera(TELE)
        camera.failing = (FULL,)
        self.assertEqual(camera.zoom_in(), (FX, FX))
        call = camera.export()[1][-1]
        self.assertEqual((call['reason'], call['query'][:3]), ('query_failed', [7, 1, 5]))
        camera.failing = ()
        self.assertEqual(camera.zoom_in(), (TELE, TELE))
        camera = Camera(TELE)
        for camera.failing, size in ((FULL,), FX), ((), TELE):  # No answer is not kept as one.
            camera.size(request=2)
            self.assertEqual(camera.photo, size)

    def test_other_files_are_left_alone(self):
        for reason, ready, options in (('flag', True, dict(flag=1)), ('file_type', True, dict(nibble=4)),
                                       ('file_type', True, dict(file_type=5, nibble=1)), ('not_ready', False, {})):
            with self.subTest(reason=reason, options=options):
                camera = Camera(TELE, ready=ready)
                camera.size(**options)
                camera.decode()
                self.assertEqual((camera.photo, camera.preview, camera.queries), (FX, GUESS, []))
                self.assertEqual([camera.record(i)[2:4] for i in range(3)], [FX, GUESS, GUESS])
                self.assertEqual([call['reason'] for call in camera.export()[1]], [reason] * 2)


class PlaybackLogTests(unittest.TestCase):
    def test_one_export_shows_every_size_before_and_after(self):
        camera = Camera(TELE, kind=2)
        camera.size(request=2, number=0x123)
        camera.now += 40
        camera.keeps_size = True
        camera.uc.mem_write(VIEW + 0x398, struct.pack('<2H', *FX))
        camera.decode()
        head, (size, decode) = camera.export()
        self.assertEqual([head[key] for key in ('exported_ms', 'size_calls', 'decode_calls', 'missed')],
                         ['5040', '1', '1', '0'])
        self.assertEqual((size['call'], decode['call']), ('size', 'decode'))
        self.assertEqual((size['reason'], decode['reason']), ('checked', 'checked'))
        self.assertEqual((size['seen'], decode['seen']), ([1, 5000, 5000, 1], [2, 5040, 5040, 1]))
        self.assertEqual(size['from'], [2 | 4, arm_build.STOP | 1, FILE, 7])
        self.assertEqual(size['file'], [0x1231, 1 | 2 << 16, 0, VIEW, 0, 0, 0, 0, 0, 0])
        self.assertEqual(size['sizes'], [0, 0, word(FX), word(GUESS), word(TELE), word(PREVIEWS[LARGE])])
        self.assertEqual(size['query'], [1 | 4, 0, word(TELE), 0, word(PREVIEWS[LARGE])])
        # The size was right before native code ran, so only the previews needed a correction.
        self.assertEqual(decode['from'], [1 | 0x200 | 0x400, arm_build.STOP | 1, FILE, 7])
        self.assertEqual(decode['sizes'][::2], [word(FX), word(TELE), word(TELE)])
        self.assertEqual(decode['record0'], [FULL, 2, *TELE, *TELE])
        self.assertEqual(decode['record1'], [SMALL, 1, *GUESS, 0, 0, word(PREVIEWS[SMALL])])
        self.assertEqual(decode['record2'], [LARGE, 1, *GUESS, 0, 0, word(PREVIEWS[LARGE])])
        self.assertNotIn('record3', decode)
        self.assertNotIn('whole', size)

    def test_the_log_shows_where_a_whole_photo_is_left(self):
        camera = Camera(TELE)
        camera.poke(VIEW + 0x10, word((4128, 2752)))
        camera.poke(VIEW + 0x20, *FX)
        camera.poke(VIEW + 0x100, *(side >> 3 for side in FX))
        camera.uc.mem_write(VIEW + 0x32, struct.pack('<2H', *FX))  # Not at the start of a word.
        camera.size()
        self.assertEqual(camera.export()[1][-1]['whole'], [0x1010010, 0x2000020, 0x2030100])
        camera.embedded = FX
        camera.poke(VIEW, *[word(FX)] * 20)
        camera.size(number=2)
        self.assertEqual(camera.export()[1][-1]['whole'], [0x1000000 + 4 * i for i in range(8)])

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
        self.assertEqual(camera.export()[1][0]['sizes'],
                         [*[word(FX), word(GUESS)] * 2, word(TELE), word(GUESS)])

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
        self.assertEqual(len(camera.export()[1]), CALLS)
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


class MetadataCacheTests(unittest.TestCase):
    """The hook of Open Gate that also feeds the log. It must answer as it did before."""
    ENTRY, INFO, HANDLE, LOADED, GET_INFO, GET_TYPE = 0xb2000100, 0xb2000200, 0x77, 0x10567fb8, 0x105294b0, 0x1055df28

    def test_only_a_movie_without_a_size_is_loaded_again(self):
        source = (arm_build.ROOT / 'extensions/plugins/movie_open_gate/playback.c').read_text(encoding='utf-8')
        for line, instead in (('#include "open_gate_playback_preview.h"', 'static const unsigned char preview_data[300]={0};'),
                              ('#include "../photo_xpan/xpan.h"', '#include "../plugins/photo_xpan/xpan.h"')):
            self.assertEqual(source.count(line), 1)
            source = source.replace(line, instead)

        class Cache(arm_build.Program):
            peek, poke, stand_in = Camera.peek, Camera.poke, arm_build.Program._native
        Cache.build({'cache': source + """
u32 noted[4];
void z72_xpan_log_metadata(u32 a,u32 b,u32 c,u32 d) { noted[0]=a; noted[1]=b; noted[2]=c; noted[3]=d; }
u32 test_cached(u32 entry,u32 file,u32 caller) { return metadata_cached(entry,file,caller); }
enum z72_inline_result z72_inline_entry_install(const struct z72_inline_site *s,u32 t) { (void)s; (void)t; return 1; }
enum z72_inline_result z72_inline_call_install(const struct z72_inline_site *s,u32 t) { (void)s; (void)t; return 1; }
enum z72_inline_result z72_inline_entry_restore(const struct z72_inline_site *s,u32 t) { (void)s; (void)t; return 1; }
enum z72_inline_result z72_inline_call_restore(const struct z72_inline_site *s,u32 t) { (void)s; (void)t; return 1; }
"""}, ('test_cached',), 1)
        for ready in (0, 1):
            for cached in (0, 1, 2):
                for caller in (0x1066e2fb, 0x1066dcf1, 0x1055f1a3, 0x10123457):
                    for state, size, kind in ((0x80, 0, 4), (0x80, 0, 1), (0x80, word(FX), 4), (0, 0, 4)):
                        with self.subTest(ready=ready, cached=cached, caller=hex(caller), state=state, size=size, kind=kind):
                            cache, asked = Cache(), []
                            cache.uc = Uc(UC_ARCH_ARM, UC_MODE_THUMB)
                            cache.uc.ctl_set_cpu_model(UC_CPU_ARM_CORTEX_A15)
                            for address, length in ((arm_build.BASE, 0x100000), (arm_build.STACK - 0x100000, 0x200000),
                                                    (arm_build.STOP, 0x1000), (0x10000000, 0x1000000), (0xb2000000, 0x1000)):
                                cache.uc.mem_map(address, length)
                            for address, data in cache.image:
                                cache.uc.mem_write(address, data)
                            cache.native = {self.LOADED: lambda r: cached, self.GET_TYPE: lambda r: kind,
                                            self.GET_INFO: lambda r: asked.append(r[0]) or self.INFO}
                            cache.uc.hook_add(UC_HOOK_CODE, cache.stand_in, begin=0x10000000, end=0x10ffffff)
                            cache.poke(cache.symbols['playback_installed'], ready)
                            cache.poke(self.INFO + 0xc, size)
                            cache.byte(self.INFO + 0x16, state)
                            looked = ready and cached == 1 and caller != 0x10123457
                            again = looked and (state, size, kind) == (0x80, 0, 4)
                            answer = [cache.call('test_cached', self.ENTRY, self.HANDLE, caller) for _ in range(2)]
                            self.assertEqual(answer, [0 if again else cached, cached])
                            self.assertEqual(asked, [self.ENTRY] * 2 if looked else [])
                            self.assertEqual(cache.peek(cache.symbols['noted'], 4),
                                             (caller, self.HANDLE, cached, size if looked else 0))


if __name__ == '__main__':
    unittest.main()
