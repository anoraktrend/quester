#!/usr/bin/env python3
"""Regenerate the Android launcher icons from resources/Quester.svg.

Adaptive icons (API 26+, which is every device Quester runs on: minSdk 28) put
the foreground layer behind a mask that keeps only the central 72 dp of the
108 dp canvas, with 66 dp as the guaranteed-safe area. A glyph that fills more
than ~61 % of the canvas is therefore cropped by the mask and reads as cramped.
The assets generated before this script filled 71 %, so the whole set is
regenerated here from the SVG at an explicit, documented scale.

Layers, and what each one is allowed to change:

* `ic_launcher.png` / `ic_launcher_round.png` — the full-colour artwork, for
  launchers that predate adaptive icons. The artwork is never recoloured here.
* `ic_launcher_foreground.png` — the adaptive foreground: the logo as a single
  flat silhouette (monochrome), dark on the light day field and light on the
  dark night field. Day and night are separate density buckets
  (mipmap-* / mipmap-night-*), which the launcher resolves against its own
  configuration, so the icon follows the system theme.
* `ic_launcher_monochrome.png` — the themed-icon layer Android 13+ tints with the
  user's accent colour. Always the white silhouette.
* `ic_launcher_background` — a colour resource in values/ and values-night/.

Usage:  python3 tools/make-android-icons.py
Requires: rsvg-convert (or inkscape) and Pillow.
"""

import argparse
import subprocess
import sys
import tempfile
from pathlib import Path

from PIL import Image, ImageDraw

REPO = Path(__file__).resolve().parent.parent
SVG = REPO / "resources" / "Quester.svg"
RES = REPO / "android" / "res"

# Launcher icon sizes per density bucket: (dir suffix, legacy px, adaptive px).
BUCKETS = [
    ("mdpi", 48, 108),
    ("hdpi", 72, 162),
    ("xhdpi", 96, 216),
    ("xxhdpi", 144, 324),
    ("xxxhdpi", 192, 432),
]

# Fraction of the canvas the artwork occupies. The SVG's own artwork already
# carries a little margin, measured at 0.71 when rendered edge to edge, so these
# factors are relative to that.
ADAPTIVE_FILL = 0.58   # inside the 66 dp safe zone, with room to spare
LEGACY_FILL = 0.76     # legacy icons show the whole square, so slightly larger


def render_svg(px: int) -> Image.Image:
    """Rasterise the source SVG to an RGBA image of px x px."""
    with tempfile.NamedTemporaryFile(suffix=".png", delete=False) as tmp:
        out = Path(tmp.name)
    try:
        for cmd in (["rsvg-convert", "-w", str(px), "-h", str(px), "-b", "none",
                     str(SVG), "-o", str(out)],
                    ["inkscape", str(SVG), "--export-type=png",
                     f"--export-width={px}", f"--export-height={px}",
                     f"--export-filename={out}"]):
            try:
                subprocess.run(cmd, check=True, capture_output=True)
            except (subprocess.CalledProcessError, FileNotFoundError):
                continue
            return Image.open(out).convert("RGBA")
    finally:
        out.unlink(missing_ok=True)
    sys.exit("no SVG renderer found (need rsvg-convert or inkscape)")


def scaled_glyph(px: int, fill: float) -> Image.Image:
    """Render the artwork and centre it so the canvas is `fill` covered."""
    source = render_svg(px)
    box = source.getbbox() or (0, 0, source.width, source.height)
    art = source.crop(box)
    side = round(px * fill)
    art = art.resize((side, side), Image.LANCZOS)
    canvas = Image.new("RGBA", (px, px), (0, 0, 0, 0))
    canvas.paste(art, ((px - side) // 2, (px - side) // 2), art)
    return canvas


def hex_rgb(value: str) -> tuple:
    v = value.lstrip("#")
    return tuple(int(v[i:i + 2], 16) for i in (0, 2, 4))


def silhouette(art: Image.Image, color: str) -> Image.Image:
    """The logo's outline, painted in one flat colour.

    Only the RGB is replaced; the source alpha (including antialiasing) is kept,
    so the edge is as smooth as the original artwork.
    """
    flat = Image.new("RGBA", art.size, (*hex_rgb(color), 0))
    flat.putalpha(art.getchannel("A"))
    return flat


def legacy_icon(px: int, fill: float, background: str, round_icon: bool) -> Image.Image:
    """Full-colour square/round icon for launchers without adaptive support."""
    bg = hex_rgb(background)
    img = Image.new("RGBA", (px, px), (*bg, 255))
    if round_icon:
        mask = Image.new("L", (px, px), 0)
        ImageDraw.Draw(mask).ellipse((0, 0, px - 1, px - 1), fill=255)
        img.putalpha(mask)
    img.alpha_composite(scaled_glyph(px, fill))
    return img


def write_colors(path: Path, background: str, glyph: str) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(
        '<?xml version="1.0" encoding="utf-8"?>\n'
        "<resources>\n"
        f"    <color name=\"ic_launcher_background\">{background.upper()}</color>\n"
        f"    <color name=\"ic_launcher_glyph\">{glyph.upper()}</color>\n"
        "</resources>\n", encoding="utf-8")
    print(f"wrote {path.relative_to(REPO)} -> field {background.upper()}, "
          f"glyph {glyph.upper()}")


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--background", default="#F5F3F7",
                    help="day field. The red/black artwork needs a light one: "
                         "4.4:1 worst case here, under 1.5:1 for the old #B42D2D")
    ap.add_argument("--background-night", default="#2E2E36",
                    help="dark-mode field; pass '' for a single-variant icon")
    ap.add_argument("--glyph", default="#852121",
                    help="adaptive foreground colour by day (the logo's own dark "
                         "red, 8.5:1 on the day field)")
    ap.add_argument("--glyph-night", default="#F5F3F7",
                    help="adaptive foreground colour at night")
    args = ap.parse_args()

    write_colors(RES / "values" / "colors.xml", args.background, args.glyph)
    night_field = (args.background_night or "").strip()
    if night_field:
        write_colors(RES / "values-night" / "colors.xml", night_field, args.glyph_night)

    for name, legacy_px, adaptive_px in BUCKETS:
        art = scaled_glyph(adaptive_px, ADAPTIVE_FILL)
        day = RES / f"mipmap-{name}"
        day.mkdir(parents=True, exist_ok=True)
        silhouette(art, args.glyph).save(day / "ic_launcher_foreground.png")
        # Android tints this layer itself in themed-icon mode, so it stays white.
        silhouette(art, "#FFFFFF").save(day / "ic_launcher_monochrome.png")

        targets = [(name, args.background)]
        if night_field:
            targets.append(("night-" + name, night_field))
        for suffix, field in targets:
            target = RES / f"mipmap-{suffix}"
            target.mkdir(parents=True, exist_ok=True)
            legacy_icon(legacy_px, LEGACY_FILL, field, False).save(target / "ic_launcher.png")
            legacy_icon(legacy_px, LEGACY_FILL, field, True).save(target / "ic_launcher_round.png")
            if night_field and suffix.startswith("night-"):
                silhouette(art, args.glyph_night).save(target / "ic_launcher_foreground.png")
        print(f"mipmap-{name}: {adaptive_px}px adaptive, {legacy_px}px legacy"
              + (", + mipmap-night-" if night_field else ""))


if __name__ == "__main__":
    main()
