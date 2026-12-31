"""Match upscaled PSX texture pages to original colors offline. Requires NumPy and Pillow."""
import argparse
from pathlib import Path
import shutil

import numpy as np
from PIL import Image


def match(original, upscale):
    """Correct low-frequency RGB drift without blurring fine detail or resampling alpha."""
    width, height = original.size
    scale = upscale.width // width
    if scale < 2 or upscale.size != (width * scale, height * scale):
        raise ValueError("Expected a uniform integer upscale of at least 2x")
    src = np.asarray(original.convert("RGBA"))
    hd = np.array(upscale.convert("RGBA"))
    alpha = hd[..., 3]
    expected = np.asarray(original.convert("RGBA").getchannel("A").resize(
        upscale.size, Image.Resampling.NEAREST))
    if not np.array_equal(expected, alpha):
        raise ValueError("Upscaled alpha differs from source. Exclude custom masks with --keep.")
    rgb = hd[..., :3].astype(np.float32)
    visible = src[..., 3] != 0
    # Interpolate the correction field, not the image. Normalize at cutout edges
    # so transparent black never affects a neighboring visible texel.
    def expand(field):
        return np.asarray(Image.fromarray(field).resize(upscale.size, Image.Resampling.BILINEAR))

    weight = np.maximum(expand(visible.astype(np.float32)), 1e-6)
    for _ in range(2):
        means = rgb.reshape(height, scale, width, scale, 3).mean(axis=(1, 3))
        error = (src[..., :3] - means) * visible[..., None]
        for c in range(3):
            rgb[..., c] += expand(error[..., c]) / weight
        np.clip(rgb, 0, 255, out=rgb)
    hd[..., :3] = np.rint(rgb).astype(np.uint8)
    hd[alpha == 0] = 0
    # Preserve pure black semitransparent shadows even next to bright details.
    black = visible & (src[..., 3] < 255) & ~src[..., :3].any(axis=2)
    hd[black.repeat(scale, axis=0).repeat(scale, axis=1), :3] = 0
    # Opaque black is a discard key for PSX texture pages.
    keyed = (alpha == 255) & ~hd[..., :3].any(axis=2)
    hd[keyed, 2] = 1
    return Image.fromarray(hd)


def lift_armor(image):
    """Lift dark painted panels while keeping highlights, hue and transparency."""
    data = np.array(image.convert("RGBA"))
    opaque = data[..., 3] == 255
    rgb = data[opaque, :3].astype(np.float32)
    peak = rgb.max(axis=1, keepdims=True)
    gain = 1 + 1.25 * (1 - peak / 255) ** 2
    data[opaque, :3] = np.rint(rgb * gain).astype(np.uint8)
    return Image.fromarray(data)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("dumps", "upscales", "output"):
        parser.add_argument(name, type=Path)
    parser.add_argument("--keep", action="append", default=[], help="Copy this filename unchanged")
    parser.add_argument("--lift-armor", action="append", default=[], metavar="FILENAME",
                        help="Lift shaded armor on this page only. Repeat for more pages.")
    args = parser.parse_args()
    pages = sorted(args.dumps.glob("texpage-*.png"))
    if not pages:
        parser.error("No dumped texture pages found")
    unknown = set(args.lift_armor) - {page.name for page in pages}
    if unknown or set(args.lift_armor).intersection(args.keep):
        parser.error("Armor pages must exist in the dumps and cannot also use --keep")
    args.output.mkdir(parents=True, exist_ok=False)
    for page in pages:
        replacement = args.upscales / page.name
        target = args.output / page.name
        if page.name in args.keep:
            shutil.copyfile(replacement, target)
            continue
        with Image.open(page) as source, Image.open(replacement) as hd:
            try:
                corrected = match(source, hd)
                if page.name in args.lift_armor:
                    corrected = lift_armor(corrected)
                corrected.save(target)
            except ValueError as exc:
                raise ValueError(f"{page.name}: {exc}") from exc
    print(f"Wrote {len(pages)} pages to {args.output}")


if __name__ == "__main__":
    main()
