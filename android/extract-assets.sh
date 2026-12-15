#!/bin/bash
# Extract the Breeze icon theme into the APK assets dir (android/assets/icons/breeze).
# The theme comes from the vendor/breeze-icons submodule, pinned to a release tag, so the
# version is a git fact rather than a file; the committed tarball is the fallback for a
# tree cloned without --recurse-submodules. Run by CMake at configure time on Android.
# Usage: extract-assets.sh <android-package-source-dir>
set -euo pipefail
SRC_DIR="$1"
OUT="$SRC_DIR/assets/icons/breeze"
if [ -f "$OUT/index.theme" ]; then
    exit 0 # already extracted
fi
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
SUBMODULE=$(readlink -f "$SRC_DIR/../vendor/breeze-icons/icons")
if [ -d "$SUBMODULE/actions" ]; then
    ICONS="$SUBMODULE"
else
    tar -xf $SRC_DIR/breeze-icons-*.tar.xz -C "$WORK"
    TOP=$(echo "$WORK"/breeze-icons-*)
    ICONS="$TOP/icons"
fi
mkdir -p "$OUT"
for d in actions animations applets apps categories devices emblems emotes mimetypes places preferences status; do
    cp -r "$ICONS/$d" "$OUT/$d"
done
python3 - "$OUT" <<'PYEOF'
import os, sys
root = sys.argv[1]
contexts = {
    "actions": "Actions", "animations": "Animations", "applets": "Applets",
    "apps": "Applications", "categories": "Categories", "devices": "Devices",
    "emblems": "Emblems", "emotes": "Emotes", "mimetypes": "MimeTypes",
    "places": "Places", "preferences": "Preferences", "status": "Status",
}
dirs, sections = [], []
for ctx in sorted(os.listdir(root)):
    cdir = os.path.join(root, ctx)
    if not os.path.isdir(cdir) or ctx not in contexts:
        continue
    for size in sorted(os.listdir(cdir)):
        if not os.path.isdir(os.path.join(cdir, size)):
            continue
        rel = f"{ctx}/{size}"
        dirs.append(rel)
        if "@" in size:
            base, scale = size.split("@")
            sections.append(f"[{rel}]\nSize={base}\nScale={scale}x\nType=Fixed\nContext={contexts[ctx]}\n")
        else:
            sections.append(f"[{rel}]\nSize={size}\nType=Fixed\nContext={contexts[ctx]}\n")
with open(os.path.join(root, "index.theme"), "w") as f:
    f.write("[Icon Theme]\nName=Breeze\nComment=Breeze by the KDE VDG\nInherits=hicolor\n")
    f.write("Directories=" + ",".join(dirs) + "\n\n")
    f.write("\n".join(sections))
PYEOF
echo "extract-assets: breeze theme from $ICONS -> $OUT"
