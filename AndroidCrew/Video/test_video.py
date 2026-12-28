"""Offline monitor checks. Never load a vendor DLL, discover or subscribe to NDI."""
import ctypes as c
import io
import unittest

from PIL import Image

import ndi_return as ndi
import patterns


class MonitorTest(unittest.TestCase):
    def test_motion(self):
        for name in patterns.VIEWS.values():
            p = patterns.Pattern(name)
            a, b = p.frame(12.5), p.frame(13.5)
            self.assertNotEqual(a, b)
            self.assertEqual(Image.open(io.BytesIO(a)).size, patterns.SIZE)

    def test_sender_selection(self):
        left = ndi.Sender(b"Stage (PGM)", b"local")
        right = ndi.Sender(b"Stage (PVW)", b"local")
        self.assertIs(ndi.choose([right, left], "Stage (PGM)"), left)
        for items, query in (([left, right], "Stage"), ([left, left], "Stage (PGM)"), ([], "")):
            with self.assertRaises(ValueError):
                ndi.choose(items, query)
        self.assertNotEqual(ndi.Return().path, ndi.Return().path)

    def test_buffers(self):
        self.assertEqual([c.sizeof(x) for x in (ndi.Sender, ndi.Settings, ndi.Frame)], [16, 40, 72])
        # Blue-filled stride padding must never bleed into the red image.
        row = b"\x00\x00\xff\xff" * 1280 + b"\xff\x00\x00\xff" * 8
        pixels = c.create_string_buffer(row * 720)
        for fmt in [b"BGRA", b"BGRX"]:
            f = ndi.Frame(width=1280, height=720, data=c.addressof(pixels),
                          stride=len(row), fourcc=int.from_bytes(fmt, "little"))
            picture = Image.open(io.BytesIO(ndi.convert(f)))
            self.assertEqual(picture.size, (960, 540))
            self.assertGreater(picture.getpixel((1, 530))[0], 245)
            f.stride = 5
            with self.assertRaises(ValueError):
                ndi.convert(f)
        empty = ndi.Frame()
        with self.assertRaises(ValueError):
            ndi.convert(empty)

    def test_invalid_frame_released(self):
        class Fake:
            freed = False

            def NDIlib_recv_capture_v3(self, *args):
                return 1

            def NDIlib_recv_free_video_v2(self, *args):
                self.freed = True

        source = Fake()
        feed = ndi.Return()
        feed.capture(source, None)
        self.assertTrue(source.freed)
        self.assertTrue(feed.stop.is_set())
        self.assertIsInstance(feed.failure, ValueError)


if __name__ == "__main__":
    unittest.main()
