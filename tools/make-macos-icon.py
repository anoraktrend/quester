#!/usr/bin/env python3
"""Regenerate the macOS bundle icon (resources/Quester.icns) from resources/Quester.svg.

CMakeLists.txt names `Contents/Resources/Quester.icns` in the bundle's
CFBundleIconFile (resources/MacOSXBundleInfo.plist.in), and only adds the file to
the target if it exists. Without it macOS - and PureDarwin - has nothing to draw
in the Dock, so the app shows up as a blank tile.

The artwork stays exactly as the SVG has it: transparent background, no tile, no
shadow. Apple's own HIG tile is applied by the Dock at composite time, and
baking a rounded rectangle into the asset is what makes an icon look wrong on a
different background.

An .icns file is a plain big-endian container:

    'icns' | u32 total length | ( type | u32 entry length | payload ) *

and every payload from macOS 10.7 on may be PNG, so the whole file can be written
without Apple's `iconutil` (which does not exist on Linux, and does not exist on
PureDarwin either). The type codes carry the pixel size they are meant for, so
each one is rendered from the vector source rather than rescaled from a bitmap.

Usage:  python3 tools/make-macos-icon.py [--out resources/Quester.icns]
Requires: rsvg-convert (or inkscape).
"""

import argparse
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
SVG = REPO / "resources" / "Quester.svg"
DEFAULT_OUT = REPO / "resources" / "Quester.icns"

# (OSType, pixel size) for every entry to emit.  ic07..ic14 are the PNG-era codes;
# icp4 is the plain 16 px entry older code still asks for.  @2x variants repeat a
# pixel size under a different code because the Dock keys off the code, not the
# bitmap, when it decides what is a retina partner of what - which is why 512 and
# 1024 each appear twice, exactly as `iconutil` emits them.
ENTRIES = [
    ("icp4", 16),
    ("ic11", 32),
    ("ic07", 128),
    ("ic08", 256),
    ("ic09", 512),
    ("ic13", 512),
    ("ic10", 1024),
    ("ic14", 1024),
]


def render_svg(px: int) -> bytes:
    """Rasterise the source SVG to a transparent px x px PNG, returned as bytes."""
    with tempfile.NamedTemporaryFile(suffix=".png", delete=False) as tmp:
        out = Path(tmp.name)
    try:
        for cmd in (["rsvg-convert", "-w", str(px), "-h", str(px), "-b", "none",
                     str(SVG), "-o", str(out)],
                    ["inkscape", str(SVG), "--export-type=png",
                     f"--export-width={px}", f"--export-height={px}",
                     "--export-background-opacity=0",
                     f"--export-filename={out}"]):
            try:
                subprocess.run(cmd, check=True, capture_output=True)
            except (subprocess.CalledProcessError, FileNotFoundError):
                continue
            data = out.read_bytes()
            if data[:8] == b"\x89PNG\r\n\x1a\n":
                return data
            raise SystemExit(f"{cmd[0]} produced something that is not a PNG")
        raise SystemExit("need rsvg-convert or inkscape to rasterise the SVG")
    finally:
        out.unlink(missing_ok=True)


def pack_icns(entries) -> bytes:
    """Wrap (type, payload) pairs in an .icns container."""
    body = b"".join(
        t.encode("ascii") + struct.pack(">I", 8 + len(d)) + d for t, d in entries
    )
    return b"icns" + struct.pack(">I", 8 + len(body)) + body


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--out", type=Path, default=DEFAULT_OUT,
                    help="destination .icns (default: %(default)s)")
    args = ap.parse_args()

    if not SVG.exists():
        raise SystemExit(f"missing source artwork: {SVG}")

    # One render per distinct pixel size, reused by every entry that wants it.
    cache: dict[int, bytes] = {}
    entries = []
    for otype, px in ENTRIES:
        if px not in cache:
            cache[px] = render_svg(px)
        entries.append((otype, cache[px]))

    blob = pack_icns(entries)
    args.out.write_bytes(blob)

    print(f"wrote {args.out.relative_to(REPO)}: {len(blob):,} bytes, "
          f"{len(entries)} entries ({', '.join(sorted({str(p) for _, p in ENTRIES}))} px)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
