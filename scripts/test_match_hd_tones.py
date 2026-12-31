import unittest

import numpy as np
from PIL import Image

from match_hd_tones import match, lift_armor


class ToneTest(unittest.TestCase):
    def test_shadow_and_cutout(self):
        src = np.array([[[0, 0, 0, 143], [0, 0, 0, 0], [60, 60, 60, 255]]], dtype=np.uint8)
        hd = src.repeat(4, axis=1).repeat(4, axis=0)
        hd[..., :3] = 45
        out = np.asarray(match(Image.fromarray(src), Image.fromarray(hd)))
        np.testing.assert_array_equal(out[..., 3], hd[..., 3])
        self.assertFalse(out[:, :8, :3].any())
        self.assertTrue((out[:, 8:, :3] == 60).all())

    def test_armor_lift(self):
        levels = np.arange(256, dtype=np.uint8)
        pixels = np.tile(levels[None, :, None], (3, 1, 4))
        pixels[..., 3] = np.array([0, 143, 255])[:, None]
        result = np.asarray(lift_armor(Image.fromarray(pixels)))
        np.testing.assert_array_equal(result[:2], pixels[:2])
        np.testing.assert_array_equal(result[..., 3], pixels[..., 3])
        self.assertTrue(np.all(np.diff(result[2, :, 0].astype(int)) >= 0))
        self.assertEqual(result[2, 0, 0], 0)
        self.assertEqual(result[2, -1, 0], 255)
        self.assertGreater(result[2, 48, 0], 75)

    def test_detail(self):
        src = Image.new("RGBA", (2, 2), (42, 73, 94, 143))
        hd = np.array(Image.new("RGBA", (8, 8), (30, 58, 80, 143)))
        hd[::2, :, :3] += 4
        out = np.asarray(match(src, Image.fromarray(hd)))
        np.testing.assert_array_equal(out.mean((0, 1)), [42, 73, 94, 143])
        self.assertTrue((out[::2, :, :3] - out[1::2, :, :3] == 4).all())

    def test_reject_bad_size_and_masks(self):
        src = Image.new("RGBA", (2, 2))
        for hd in [Image.new("RGBA", (8, 7)), Image.new("RGBA", (8, 8), "white")]:
            with self.assertRaises(ValueError):
                match(src, hd)


if __name__ == "__main__":
    unittest.main()
