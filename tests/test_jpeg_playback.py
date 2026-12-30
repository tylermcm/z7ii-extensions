# SPDX-License-Identifier: MIT
"""Playback with the crops of the teleconverter: the cases of test_playback_zoom.py, and the review after the shot.

Compiled for ARM, no firmware bytes."""
from pathlib import Path
import struct
import sys
import unittest
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parent))
import test_playback_zoom as zoom

FX, WIDE, DX = (8256, 5504), (8256, 4640), (5408, 3600)
TELE_1_4, TELE_2_0, SQUARE = 8, 9, 2
SIZES = {FX: ((5952, 3968), (4032, 2688)), WIDE: ((5952, 3344), (4032, 2264)), DX: ((3872, 2576), (2720, 1808))}
SHOT = 0x0333b560


def setUpModule():
    zoom.setUpModule()
    replaced = mock.patch.multiple(zoom, SIZES=SIZES, CROP=SIZES[FX][1])
    replaced.start()
    unittest.addModuleCleanup(replaced.stop)


class PlaybackSizeTests(zoom.PlaybackSizeTests):
    def test_a_crop_of_another_image_area_is_left_alone(self):
        for stock, crops in SIZES.items():
            for other in SIZES:
                for crop in crops if other != stock else ():
                    with self.subTest(crop=crop, photo=other):
                        self.assertEqual(zoom.Camera(crop, other).zoom_in(), (other, other))


class NewPhotoTests(zoom.NewPhotoTests):
    pass


class CaptureInfoTests(unittest.TestCase):
    def shoot(self, camera, area, stock, file=SHOT):
        camera.poke(camera.symbols['test_crop_area'], area)
        camera.poke(zoom.VIEW, 11, 22, 33, zoom.word(stock), 55, 66, 77)
        camera.call('test_shot_jpeg', zoom.RECORD, file, zoom.VIEW)
        return camera.published[-1]

    def review(self, camera, source, dest, file=SHOT):
        """The parts of the picture and of the screen that the review uses."""
        view, image = bytearray(0x30), bytearray(0x38)
        struct.pack_into('<I', view, 0, file)
        struct.pack_into('<H', view, 0xc, 2)
        struct.pack_into('<2H', view, 0x22, *dest)
        struct.pack_into('<4H', image, 0x2e, *source, *source)
        camera.uc.mem_write(zoom.FILE, bytes(view))
        camera.uc.mem_write(zoom.RECORD, bytes(image))
        camera.call('test_review_draw', zoom.FILE, zoom.RECORD)
        return camera.drawn[-1], (bytes(view), bytes(image))

    def test_a_new_jpeg_has_the_size_of_the_crop(self):
        for stock, crops in SIZES.items():
            for area, crop in zip((TELE_1_4, TELE_2_0), crops):
                with self.subTest(stock=stock, area=area):
                    camera = zoom.CaptureInfoCamera()
                    self.assertEqual(self.shoot(camera, area, stock), (zoom.RECORD, (11, 22, 33, zoom.word(crop), 55, 66, 77)))
        # The NEF of the same shot describes the whole photo.
        self.assertEqual(self.shoot(zoom.CaptureInfoCamera(), TELE_2_0, FX, SHOT | 1)[1][3], zoom.word(FX))

    def test_the_file_task_keeps_the_size_of_the_crop(self):
        parts, jpeg = zoom.RECORD + 0x100, zoom.RECORD + 0x200
        for stock, crops in SIZES.items():
            for crop in crops:
                with self.subTest(stock=stock, crop=crop):
                    camera = zoom.CaptureInfoCamera()
                    camera.poke(zoom.FILE, SHOT, 0, 0, parts)
                    camera.poke(parts + 0x28, jpeg)
                    camera.uc.mem_write(jpeg, struct.pack('<4HII', 0, *crop, 0, 0, 4096))
                    camera.poke(zoom.VIEW, 11, 22, 33, zoom.word(stock), 55, 66, 77)
                    camera.call('test_saved_jpeg', zoom.RECORD, zoom.FILE, zoom.VIEW)
                    self.assertEqual(camera.published[-1][1][3], zoom.word(crop))

    def test_the_review_does_not_crop_a_preview_a_second_time(self):
        """A preview with this crop has the shape of a whole picture, so its size does not show the crop."""
        for stock, source, dest in ((FX, (1620, 1080), (1024, 682)), (WIDE, (1620, 910), (1024, 576)), (DX, (1620, 1080), (1024, 682))):
            for area in (TELE_1_4, TELE_2_0):
                with self.subTest(stock=stock, area=area):
                    camera = zoom.CaptureInfoCamera()
                    self.shoot(camera, SQUARE, FX, SHOT + (16 << 5))  # An earlier photo with the same place in the list.
                    self.shoot(camera, area, stock)
                    drawn, given = self.review(camera, source, dest)
                    self.assertEqual(drawn, given)
        # The crops of Viewfinder area are still drawn cropped.
        camera = zoom.CaptureInfoCamera()
        self.shoot(camera, SQUARE, FX)
        drawn, given = self.review(camera, (1620, 1080), (1024, 682))
        self.assertNotEqual(drawn, given)


if __name__ == '__main__':
    unittest.main()
