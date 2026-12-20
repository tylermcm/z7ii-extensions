# SPDX-License-Identifier: MIT
"""Run the Auto capture decision code (extensions/plugins/auto_capture/auto_logic.h).

The header has no camera addresses, so it is compiled for the host as a small
shared library (clang on PATH, or Z72_ZIG pointing at Zig) and driven with
synthetic 384 x 256 recognition frames and subject boxes.
"""
import ctypes
import os
import random
import re
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
WIDTH, HEIGHT = 384, 256

HARNESS = r'''
#include "auto_logic.h"
#define EXPORT __attribute__((visibility("default")))
#ifdef _WIN32
#undef EXPORT
#define EXPORT __declspec(dllexport)
#endif
static struct ac_motion_state motion;
static struct ac_trigger trigger;
static struct ac_pause pause;
static struct ac_focus focus;
static int unfocused,dropped;
static struct ac_motion_sample last;
EXPORT int t_valid(uint32_t v) { return ac_settings_valid(v); }
EXPORT int t_criteria(uint32_t v) { return ac_has_criteria(v); }
EXPORT uint32_t t_default(void) { return AC_DEFAULT; }
EXPORT uint32_t t_fields(uint32_t v,unsigned which)
{
    switch (which) {
    case 0: return ac_subject_size(v);
    case 1: return ac_motion(v);
    case 2: return ac_speed(v);
    case 3: return ac_target(v);
    case 4: return ac_shots(v);
    default: return ac_wait(v);
    }
}
EXPORT int t_subject(const uint16_t *boxes,unsigned count,unsigned size,unsigned target)
{
    return ac_subject_hit((const struct ac_box *)boxes,count,size,target);
}
EXPORT void t_reset(void) { ac_motion_reset(&motion); ac_trigger_reset(&trigger); ac_pause_reset(&pause); focus=(struct ac_focus){0,0}; unfocused=0; dropped=0; }
EXPORT void t_focus(int ready,uint32_t tick) { focus=(struct ac_focus){(uint32_t)ready,tick&AC_FOCUS_TICK_MASK}; }
EXPORT void t_unfocused(int fire) { unfocused=fire; }
EXPORT int t_dropped(void) { return dropped; }
/* One armed recognition frame as capture.c handles it: pause, resume, decide.
 * ready: the camera reports focus on this frame. */
EXPORT int t_frame(unsigned blocker,int met,uint32_t tick,int busy,uint32_t wait,int ready)
{
    if (ready) t_focus(1,tick);
    unsigned state=ac_pause_step(&pause,blocker,tick);
    if (state==AC_PAUSE_STARTED) dropped+=ac_trigger_pause(&trigger);
    if (state==AC_PAUSED || state==AC_PAUSE_STARTED) return -(int)state;
    if (state==AC_RESUMED) { ac_motion_reset(&motion); ac_trigger_rearm(&trigger); }
    return (int)ac_trigger_step(&trigger,met,tick,busy,wait,&focus,unfocused);
}
EXPORT unsigned t_pause(unsigned blocker,uint32_t tick) { return ac_pause_step(&pause,blocker,tick); }
EXPORT unsigned t_pause_reason(void) { return pause.reason; }
EXPORT int t_motion(const uint8_t *image,uint32_t tick,unsigned target,unsigned direction,unsigned speed)
{
    uint16_t grid[AC_CELLS];
    ac_grid(image,AC_WIDTH,grid);
    last=ac_motion_measure(&motion,grid,tick,target);
    return ac_motion_update(&motion,&last,tick,direction,speed);
}
EXPORT unsigned t_last(unsigned which) { return which==0 ? last.valid : which==1 ? last.cells : last.global; }
EXPORT int t_trigger(int met,uint32_t tick,int busy,uint32_t wait) { return (int)ac_trigger_step(&trigger,met,tick,busy,wait,&focus,unfocused); }
static struct ac_frame detections;
EXPORT int t_met(uint32_t settings,unsigned hits) { return ac_criteria_met(settings,hits); }
/* capture.c: a job's boxes join the open frame until a new sequence closes it. */
EXPORT unsigned t_frame_begin(uint32_t sequence) { return ac_frame_begin(&detections,sequence); }
EXPORT void t_frame_hit(unsigned hit) { detections.hits|=hit; }
EXPORT void t_frame_reset(void) { detections=(struct ac_frame){0,0}; }
'''

ANY, LEFT, RIGHT, UP, DOWN = 1, 2, 3, 4, 5
NONE, VIEW, HOLD, CAPTURE, GAP = 0, 1, 2, 3, 4
WATCHING, PAUSED, PAUSE_STARTED, RESUMED = 0, 1, 2, 3
FRAME_SEEN, FRAME_SUBJECT, FRAME_MOTION, FRAME_REPEAT = 1, 2, 4, 8
ACT_NONE, ACT_FOCUS, ACT_RELEASE, ACT_FIRE, ACT_FIRE_UNFOCUSED, ACT_SKIP = 0, 1, 2, 3, 4, 5


def compiler():
    zig = os.environ.get('Z72_ZIG')
    if zig:
        return [zig, 'cc']
    clang = shutil.which('clang')
    return [clang] if clang else None


def settings(subject=0, motion=0, speed=3, target=0, shots=2, wait=2):
    return subject | motion << 3 | (speed - 1) << 6 | target << 9 | shots << 11 | wait << 14


def frame(squares=(), background=60, value=200):
    image = bytearray([background]) * (WIDTH * HEIGHT)
    for x, y, side in squares:
        x0, y0 = max(0, int(x)), max(0, int(y))
        x1, y1 = min(WIDTH, int(x + side)), min(HEIGHT, int(y + side))
        for row in range(y0, y1):
            image[row * WIDTH + x0:row * WIDTH + x1] = bytes([value]) * (x1 - x0)
    return bytes(image)


class AutoCaptureLogicTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cc = compiler()
        if not cc:
            raise unittest.SkipTest('needs clang on PATH or Z72_ZIG')
        cls.temp = tempfile.TemporaryDirectory(prefix='z72-auto-capture-')
        source = Path(cls.temp.name) / 'harness.c'
        source.write_text(HARNESS, encoding='ascii')
        library = Path(cls.temp.name) / ('harness.dll' if os.name == 'nt' else 'harness.so')
        subprocess.run([*cc, '-shared', '-O2', '-std=c11', '-Wall', '-Werror', '-Wno-unused-const-variable',
                        # -iquote: <stdint.h> pulls in glibc's <features.h>, which
                        # sdk/core/features.h would shadow on a plain -I path.
                        '-iquote', str(ROOT / 'extensions/sdk/core'),
                        '-iquote', str(ROOT / 'extensions/plugins/auto_capture'),
                        str(source), '-o', str(library)], check=True)
        cls.lib = ctypes.CDLL(str(library))
        for name in ('t_default', 't_fields'):
            getattr(cls.lib, name).restype = ctypes.c_uint32

    @classmethod
    def tearDownClass(cls):
        handle = cls.lib._handle
        del cls.lib
        if os.name == 'nt':
            ctypes.windll.kernel32.FreeLibrary(ctypes.c_void_p(handle))
        cls.temp.cleanup()

    def setUp(self):
        self.lib.t_reset()

    # Settings word

    def test_default_settings(self):
        value = self.lib.t_default()
        self.assertTrue(self.lib.t_valid(value))
        self.assertTrue(self.lib.t_criteria(value))
        fields = [self.lib.t_fields(value, i) for i in range(6)]
        self.assertEqual(fields, [1, 0, 3, 0, 3, 5000])

    def test_rejects_out_of_range_settings(self):
        self.assertTrue(self.lib.t_valid(settings(5, DOWN, 5, 2, 6, 6) | 1 << 17))
        for bad in (1 << 18, 6, 6 << 3, 5 << 6, 3 << 9, 7 << 11, 7 << 14):
            self.assertFalse(self.lib.t_valid(bad), hex(bad))
        self.assertFalse(self.lib.t_criteria(settings()))
        self.assertEqual(self.lib.t_fields(settings(wait=6), 5), 300000)
        self.assertEqual(self.lib.t_fields(settings(shots=6), 4), 20)

    # Subject detection

    def subject(self, boxes, size, target=0):
        array = (ctypes.c_uint16 * (4 * max(1, len(boxes))))(*[v for box in boxes for v in box])
        return self.lib.t_subject(array, len(boxes), size, target)

    def test_subject_size_levels(self):
        box = [(192, 128, 64, 40)]          # 2560 px, 2.6 % of the frame
        self.assertTrue(self.subject(box, 1))
        self.assertFalse(self.subject(box, 2))
        self.assertTrue(self.subject([(192, 128, 176, 112)], 5))   # 20.05 %
        self.assertFalse(self.subject([(192, 128, 170, 112)], 5))
        self.assertFalse(self.subject(box, 0))
        self.assertFalse(self.subject([], 1))

    def test_subject_target_area(self):
        corner = [(40, 30, 64, 64)]
        self.assertTrue(self.subject(corner, 1, 0))
        self.assertFalse(self.subject(corner, 1, 1))
        self.assertFalse(self.subject(corner, 1, 2))
        both = [(40, 30, 64, 64), (190, 130, 64, 64)]
        self.assertTrue(self.subject(both, 1, 2))
        self.assertTrue(self.subject([(100, 70, 64, 64)], 1, 1))
        self.assertFalse(self.subject([(100, 70, 64, 64)], 1, 2))

    def test_subject_ignores_broken_boxes(self):
        self.assertFalse(self.subject([(192, 128, 1, 4000)], 1))
        self.assertFalse(self.subject([(500, 128, 80, 80)], 1))
        many = [(10, 10, 0, 0)] * 4 + [(192, 128, 80, 80)]
        self.assertFalse(self.subject(many, 1))     # only the first four records are read

    # Motion

    def run_motion(self, positions, direction, speed, fps=20, side=40, target=0, start=1000):
        fired = []
        for i, (x, y) in enumerate(positions):
            fired.append(self.lib.t_motion(frame([(x, y, side)]), start + i * 1000 // fps, target, direction, speed))
        return fired

    def sweep(self, speed_px, dx=1, dy=0, frames=12, fps=20, x=60, y=100):
        step = speed_px / fps
        return [(x + dx * step * i, y + dy * step * i) for i in range(frames)]

    def test_fast_subject_moving_right(self):
        path = self.sweep(400)   # just under 1 s across the frame
        self.assertTrue(any(self.run_motion(path, RIGHT, 5)))
        self.lib.t_reset()
        self.assertFalse(any(self.run_motion(path, LEFT, 1)))
        self.lib.t_reset()
        self.assertFalse(any(self.run_motion(path, UP, 1)))
        self.lib.t_reset()
        self.assertTrue(any(self.run_motion(path, ANY, 5)))

    def test_motion_speed_threshold(self):
        slow = self.sweep(100, x=40)    # 3.8 s across: speed 1 and 2, not 3
        for speed, expected in ((1, True), (2, True), (3, False), (5, False)):
            self.lib.t_reset()
            self.assertEqual(any(self.run_motion(slow, RIGHT, speed)), expected, speed)

    def test_motion_down_and_left(self):
        down = self.sweep(300, dx=0, dy=1, x=170, y=10, frames=10)
        self.assertTrue(any(self.run_motion(down, DOWN, 4)))
        self.lib.t_reset()
        self.assertFalse(any(self.run_motion(down, RIGHT, 1)))
        self.lib.t_reset()
        left = self.sweep(300, dx=-1, x=300)
        self.assertTrue(any(self.run_motion(left, LEFT, 4)))

    def test_still_scene_and_exposure_change(self):
        still = frame([(100, 100, 40)])
        for i in range(10):
            self.assertFalse(self.lib.t_motion(still, 1000 + 50 * i, 0, ANY, 1))
        self.assertEqual(self.lib.t_last(1), 0)
        brighter = frame([(100, 100, 40)], background=90, value=230)
        self.assertFalse(self.lib.t_motion(brighter, 1500, 0, ANY, 1))
        self.assertEqual(self.lib.t_last(1), 0)      # uniform change is compensated

    def test_whole_frame_change_is_camera_movement(self):
        rng = random.Random(7)
        tiles = [[rng.choice((30, 220)) for _ in range(WIDTH // 8 + 4)] for _ in range(HEIGHT // 8)]

        def scene(offset):
            return bytes(tiles[y // 8][(x + offset) // 8] for y in range(HEIGHT) for x in range(WIDTH))
        self.lib.t_motion(scene(0), 1000, 0, ANY, 1)
        self.assertFalse(self.lib.t_motion(scene(12), 1050, 0, ANY, 1))   # the camera panned
        self.assertEqual(self.lib.t_last(2), 1)
        self.assertEqual(self.lib.t_last(0), 0)

    def test_motion_outside_target_area_is_ignored(self):
        path = self.sweep(400, y=10, frames=12)     # along the top edge
        self.assertTrue(any(self.run_motion(path, RIGHT, 5, target=0)))
        self.lib.t_reset()
        self.assertFalse(any(self.run_motion(path, RIGHT, 1, target=1)))

    def test_frame_gap_restarts_motion(self):
        path = self.sweep(400, frames=4)
        fired = self.run_motion(path, RIGHT, 5)
        self.assertFalse(any(fired))     # 150 ms of history is needed first
        fired = self.run_motion(self.sweep(400, frames=3, x=200), RIGHT, 5, start=5000)
        self.assertFalse(any(fired))

    # Trigger state

    def test_focus_then_fire_and_wait(self):
        t, f = self.lib.t_trigger, self.lib.t_focus
        self.assertEqual(t(1, 1000, 0, 2000), ACT_FOCUS)       # first frame takes the half-press
        self.assertEqual(t(1, 1050, 0, 2000), ACT_NONE)        # no focus report yet
        f(1, 1080)
        self.assertEqual(t(1, 1100, 0, 2000), ACT_FIRE)
        self.assertEqual(t(1, 1150, 1, 2000), ACT_NONE)        # burst running, half-press held
        self.assertEqual(t(1, 1200, 0, 2000), ACT_RELEASE)     # burst done: release, then wait 2 s
        self.assertEqual(t(1, 3199, 0, 2000), ACT_NONE)
        self.assertEqual(t(1, 3200, 0, 2000), ACT_FOCUS)       # the 1080 report is too old now
        self.assertEqual(t(1, 3250, 0, 2000), ACT_NONE)
        f(1, 3260)
        self.assertEqual(t(1, 3300, 0, 2000), ACT_FIRE)

    def test_needs_two_frames_even_when_already_in_focus(self):
        t = self.lib.t_trigger
        self.lib.t_focus(1, 1000)
        self.assertEqual(t(1, 1000, 0, 0), ACT_FOCUS)
        self.assertEqual(t(1, 1050, 0, 0), ACT_FIRE)

    def test_no_focus_skips_by_default(self):
        t = self.lib.t_trigger
        self.lib.t_focus(1, 900)                                 # before the half-press: does not count
        self.assertEqual(t(1, 1000, 0, 5000), ACT_FOCUS)
        for tick in range(1050, 1500, 50):
            self.assertEqual(t(1, tick, 0, 5000), ACT_NONE)
        self.assertEqual(t(1, 1500, 0, 5000), ACT_SKIP)        # 500 ms limit: release, no burst
        self.assertEqual(t(1, 2450, 0, 5000), ACT_NONE)        # 1 s pause after a skip, not the 5 s wait
        self.assertEqual(t(1, 2500, 0, 5000), ACT_FOCUS)

    def test_fire_anyway_after_the_limit(self):
        t = self.lib.t_trigger
        self.lib.t_unfocused(1)
        self.assertEqual(t(1, 1000, 0, 0), ACT_FOCUS)
        for tick in range(1050, 1500, 50):
            self.assertEqual(t(1, tick, 0, 0), ACT_NONE)
        self.assertEqual(t(1, 1500, 0, 0), ACT_FIRE_UNFOCUSED)

    def test_lost_focus_report_does_not_count(self):
        t, f = self.lib.t_trigger, self.lib.t_focus
        t(1, 1000, 0, 0)
        f(0, 1020)
        self.assertEqual(t(1, 1050, 0, 0), ACT_NONE)

    def test_criteria_drop_or_gap_releases_the_half_press(self):
        t = self.lib.t_trigger
        self.assertEqual(t(1, 1000, 0, 0), ACT_FOCUS)
        self.assertEqual(t(0, 1050, 0, 0), ACT_RELEASE)
        self.assertEqual(t(0, 1100, 0, 0), ACT_NONE)
        self.assertEqual(t(1, 1150, 0, 0), ACT_FOCUS)
        self.assertEqual(t(1, 1600, 0, 0), ACT_RELEASE)        # 450 ms without frames

    def test_burst_that_never_starts_times_out(self):
        t = self.lib.t_trigger
        self.lib.t_focus(1, 1000)
        t(1, 1000, 0, 0)
        self.assertEqual(t(1, 1050, 0, 0), ACT_FIRE)
        self.assertEqual(t(1, 1500, 0, 0), ACT_NONE)
        self.assertEqual(t(1, 2049, 0, 0), ACT_NONE)
        self.assertEqual(t(1, 2050, 0, 0), ACT_RELEASE)        # gave up
        self.assertEqual(t(1, 2100, 0, 0), ACT_FOCUS)

    def test_focus_tick_wraps(self):
        t, f = self.lib.t_trigger, self.lib.t_focus
        start = (1 << 30) - 20
        self.assertEqual(t(1, start, 0, 0), ACT_FOCUS)
        f(1, start + 30)                                         # wraps to 10 in the 30-bit report
        self.assertEqual(t(1, start + 50, 0, 0), ACT_FIRE)

    def test_criteria_combination(self):
        both = settings(subject=2, motion=ANY)
        self.assertTrue(self.lib.t_met(both, FRAME_SEEN | FRAME_SUBJECT | FRAME_MOTION))
        self.assertFalse(self.lib.t_met(both, FRAME_SEEN | FRAME_SUBJECT))   # no motion on this frame
        self.assertFalse(self.lib.t_met(both, FRAME_SEEN | FRAME_MOTION))
        self.assertTrue(self.lib.t_met(settings(subject=2), FRAME_SEEN | FRAME_SUBJECT))
        self.assertTrue(self.lib.t_met(settings(motion=LEFT), FRAME_SEEN | FRAME_MOTION))
        self.assertFalse(self.lib.t_met(settings(), FRAME_SEEN | FRAME_SUBJECT | FRAME_MOTION))

    def test_frame_closes_on_a_new_sequence(self):
        """Jobs 200 and 203 can report one frame separately: both count for it."""
        self.lib.t_frame_reset()
        self.assertEqual(self.lib.t_frame_begin(7), 0)                  # nothing open yet
        self.lib.t_frame_hit(FRAME_SUBJECT)
        self.assertEqual(self.lib.t_frame_begin(7), FRAME_REPEAT)       # same frame, second job
        self.lib.t_frame_hit(FRAME_MOTION)
        hits = self.lib.t_frame_begin(8)                                # next frame closes frame 7
        self.assertEqual(hits, FRAME_SEEN | FRAME_SUBJECT | FRAME_MOTION)
        self.assertTrue(self.lib.t_met(settings(subject=2, motion=ANY), hits))
        self.assertEqual(self.lib.t_frame_begin(9), FRAME_SEEN)         # frame 8 had no hits


    # Arming and pausing

    def watch(self, start=0):
        """Arm, then one second of idle live view at 20 fps."""
        for tick in range(start, start + 1001, 50):
            self.lib.t_frame(NONE, 0, tick, 0, 0, 0)

    def idle(self, start, end, blocker=NONE):
        """Recognition frames every 50 ms from start to end (inclusive); the states seen."""
        return [self.lib.t_pause(blocker, tick) for tick in range(start, end + 1, 50)]

    def test_fresh_arm_waits_one_second(self):
        states = self.idle(0, 950)
        self.assertEqual(set(states), {PAUSED})
        self.assertEqual(self.lib.t_pause(NONE, 1000), RESUMED)
        self.assertEqual(self.lib.t_pause(NONE, 1050), WATCHING)

    def test_blockers_pause_and_resume_after_one_second(self):
        for blocker in (VIEW, HOLD, CAPTURE):
            self.lib.t_reset(); self.watch()
            self.assertEqual(self.lib.t_pause(blocker, 1050), PAUSE_STARTED)
            self.assertEqual(self.lib.t_pause_reason(), blocker)
            self.assertEqual(set(self.idle(1100, 3000, blocker)), {PAUSED})   # held for two seconds
            self.assertEqual(set(self.idle(3050, 4000)), {PAUSED})
            self.assertEqual(self.lib.t_pause(NONE, 4050), RESUMED)
            self.assertEqual(self.lib.t_pause(NONE, 4100), WATCHING)

    def test_blocker_during_resume_restarts_the_second(self):
        self.watch()
        self.lib.t_pause(HOLD, 1050)
        self.idle(1100, 1850)
        self.assertEqual(self.lib.t_pause(HOLD, 1900), PAUSED)   # pressed again
        self.assertEqual(set(self.idle(1950, 2900)), {PAUSED})
        self.assertEqual(self.lib.t_pause(NONE, 2950), RESUMED)

    def test_frame_gap_is_a_pause(self):
        """No recognition frames while a menu or playback is open."""
        self.watch()
        self.assertEqual(self.lib.t_pause(NONE, 9000), PAUSE_STARTED)
        self.assertEqual(self.lib.t_pause_reason(), GAP)
        self.assertEqual(set(self.idle(9050, 10000)), {PAUSED})
        self.assertEqual(self.lib.t_pause(NONE, 10050), RESUMED)

    def test_resume_resets_confirmation(self):
        self.watch()
        self.assertEqual(self.lib.t_frame(NONE, 1, 1050, 0, 0, 1), ACT_FOCUS)   # first of two frames
        self.assertLess(self.lib.t_frame(HOLD, 1, 1100, 0, 0, 1), 0)            # user half-press: paused
        self.assertEqual(self.lib.t_dropped(), 1)                                # our half-press let go
        for tick in range(1150, 2101, 50):
            self.assertLess(self.lib.t_frame(NONE, 1, tick, 0, 0, 1), 0)
        self.assertEqual(self.lib.t_frame(NONE, 1, 2150, 0, 0, 1), ACT_FOCUS)   # starts over
        self.assertEqual(self.lib.t_frame(NONE, 1, 2200, 0, 0, 1), ACT_FIRE)

    def test_pause_during_burst_keeps_its_timing(self):
        self.watch()
        self.lib.t_frame(NONE, 1, 1050, 0, 3000, 1)
        self.assertEqual(self.lib.t_frame(NONE, 1, 1100, 0, 3000, 1), ACT_FIRE)
        self.lib.t_frame(NONE, 1, 1150, 1, 3000, 1)
        self.assertLess(self.lib.t_frame(VIEW, 1, 1200, 1, 3000, 1), 0)        # image review
        self.assertEqual(self.lib.t_dropped(), 0)
        for tick in range(1250, 2201, 50):
            self.lib.t_frame(NONE, 1, tick, 0, 3000, 1)
        self.assertEqual(self.lib.t_frame(NONE, 1, 2250, 0, 3000, 1), ACT_RELEASE)

    def test_stays_armed_across_shots_and_pauses(self):
        """Bursts, a menu visit and a held shutter button never end the session."""
        self.watch()
        fired, tick = 0, 1100
        for blocker in (NONE, VIEW, NONE, HOLD, NONE, GAP, NONE):
            for _ in range(60):
                tick += 50
                result = self.lib.t_frame(VIEW if blocker == GAP else blocker, 1, tick, 0, 0, 1)
                fired += result == ACT_FIRE
            if blocker == GAP:
                tick += 5000
        self.assertGreaterEqual(fired, 4)
        self.assertEqual(self.lib.t_pause(NONE, tick + 50), WATCHING)

    def test_only_the_menu_disarms(self):
        """Buttons, half-press and AF-ON pause; only Disable or a setting with no criterion disarms."""
        plugin = ROOT / 'extensions/plugins/auto_capture'
        capture = (plugin / 'capture.c').read_text(encoding='utf-8')
        self.assertNotIn('.observe_input', capture)
        self.assertNotIn('.update_live', capture)
        calls = {path.name: re.findall(r'\bauto_disarm\(([A-Z_]+)\)', path.read_text(encoding='utf-8'))
                 for path in plugin.glob('*.c')}
        self.assertEqual({name: c for name, c in calls.items() if c},
                         {'menu.c': ['AUTO_DISARM_MENU'], 'settings.c': ['AUTO_DISARM_SETTINGS']})

    def test_focus_hold_drives_af_on(self):
        """AF starts through AF-ON too, so it works with half-press AF turned off."""
        trap = (ROOT / 'extensions/plugins/trap_focus/capture.c').read_text(encoding='utf-8')
        self.assertIn('AFON_DOWN=0x1022d0a7u', trap)
        self.assertIn('AFON_UP=0x1022d08fu', trap)
        hold = trap[trap.index('static void trap_set_hold'):]
        hold = hold[:hold.index('\n}\n')]
        self.assertIn('trap_press_afon();', hold)
        self.assertIn('trap_release_focus();', hold)
        ours = trap[trap.index('int trap_half_ours(void)'):]
        self.assertIn('trap_afon_owned', ours[:ours.index('}')])
        capture = (ROOT / 'extensions/plugins/auto_capture/capture.c').read_text(encoding='utf-8')
        # v0.39.x: a manual press is counted by trap focus (manual epoch), so our own
        # half-press/AF-ON is not mistaken for the user holding the button.
        blocker = capture[capture.index('static unsigned blocker(int manual_press)'):]
        blocker = blocker[:blocker.index('\n}\n')]
        self.assertNotIn('WORD(AF_ON)', blocker)
        self.assertLess(blocker.index('trap_manual_input()'), blocker.index('trap_half_ours()'))
        self.assertIn('return AC_PAUSE_HOLD', blocker[:blocker.index('trap_half_ours()')])

    def test_status_icons_repaint_only_on_page_change(self):
        """Builds 04/05 repainted while AF ran and made the icon flash: repaint
        only after a DISP page change, output or orientation change."""
        status = (ROOT / 'extensions/sdk/display/photo_status.c').read_text(encoding='utf-8')
        update = status[status.index('void z72_live_status_update'):]
        trigger = update[update.index('if (page!=last_page'):update.index('repaint_passes=REPAINT_PASSES;')]
        self.assertNotIn('focus', trigger)
        self.assertNotIn('check_icon', status)
        header = (ROOT / 'extensions/sdk/display/photo_status.h').read_text(encoding='utf-8')
        self.assertIn('Z72_PHOTO_STATUS_LCD_Y=90', header)

    def test_armed_watching_does_not_own_capture(self):
        """Screenshots refuse while a feature owns capture: only focusing or shooting owns it."""
        capture = (ROOT / 'extensions/plugins/auto_capture/capture.c').read_text(encoding='utf-8')
        owns = capture[capture.index('static int auto_owns_capture(void)'):]
        owns = owns[:owns.index('\n}\n')]
        self.assertIn('trap_burst_busy()', owns)
        self.assertIn('trigger.phase==AC_FOCUS', owns)
        self.assertNotIn('return auto_armed();', owns)

    def test_trap_focus_stays_out_while_armed(self):
        """Auto capture no longer owns capture while watching, so trap focus checks it directly."""
        trap = (ROOT / 'extensions/plugins/trap_focus/capture.c').read_text(encoding='utf-8')
        enabled = trap[trap.index('static z72_u32 trap_detection_enabled'):]
        self.assertIn('auto_armed()', enabled[:enabled.index('switch')])

if __name__ == '__main__':
    unittest.main()
