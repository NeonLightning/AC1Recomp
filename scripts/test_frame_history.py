"""Check the Unity temporal blend over all 8-bit channel differences."""
import re
import unittest
from pathlib import Path


class FrameHistory(unittest.TestCase):
    def test_temporal_weight(self):
        path = Path(__file__).resolve().parents[1] / 'unity/Bridge/Unity/Assets/Resources/AC1Present.shader'
        shader = path.read_text()
        body = shader.split('float4 sampleFrame(float2 uv) {')[1].split('}')[0]
        self.assertLess(body.index('if (_Blend>=1) return current'), body.index('tex2D(_Previous'))
        self.assertIn('max(delta.r,max(delta.g,delta.b))', body)
        self.assertIn('return lerp(current,previous,history)', body)
        lo, hi = map(float, re.search(
            r'float history=\(1.0-_Blend\)\*\(1.0-smoothstep\(([.0-9]+),([.0-9]+),change\)\)', body
        ).groups())
        self.assertLess(lo, hi)
        for age in (0, 0.125, 0.25, 0.5):
            for delta in range(256):
                t = max(0, min(1, (delta/255 - lo)/(hi - lo)))
                weight = age * (1 - t*t*(3 - 2*t))
                if delta <= 10:
                    self.assertEqual(weight, age)
                if delta >= 62:
                    self.assertEqual(weight, 0)
                self.assertLessEqual(delta * weight, 10.1)


if __name__ == '__main__':
    unittest.main()
