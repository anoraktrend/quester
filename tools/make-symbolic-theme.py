#!/usr/bin/env python3
"""Regenerate the bundled icon theme resources/icons/quester-symbolic.

Why a bundled theme at all: on PureDarwin, Android, Windows and macOS there is no
system icon theme to answer QIcon::fromTheme(), so the chrome would be icon-less
(PD only got icons because the DMG bundle step happened to copy a whole Breeze
theme in from the build machine - unversioned, 30 MB, and different artwork from
the 63 MB theme the APK extracts). The theme therefore ships with the repository
and is installed by the build, so every platform sees the same glyphs.

Why the *symbolic* artwork: Quester paints its header, drawer and player footer
with the style's foreground/accent colour (ToolButton.icon.color, Material.foreground).
Qt implements that by rendering the icon and flattening it to one colour, which
turns Breeze's duotone action icons (ColorScheme-Text over ColorScheme-Background)
into solid discs - the same failure measured for isMask on Oxygen. The symbolic
variants are single-path artwork drawn with fill="currentColor", so they take the
tint exactly. Both spellings are emitted (<name>.svg and <name>-symbolic.svg)
because the app, Kirigami's templates and the tray mix the two conventions.

Provenance: icons come from the pinned vendor/breeze-icons submodule (tag v6.32.0,
see `git submodule status`), falling back to the committed android/breeze-icons-*.tar.xz
for a tree cloned without --recurse-submodules. Upstream licence is CC-BY-4.0 (the
artwork) and LGPL-2.1 (the repository); ATTRIBUTION.md is written next to the icons
so the notice travels into the DMG and the APK.

Usage:
    python3 tools/make-symbolic-theme.py             # rewrite the theme
    python3 tools/make-symbolic-theme.py --check     # report names the UI asks for
                                                     # that the theme cannot answer

--check scans qml/ and src/ for icon-name literals (breezeName:, icon.name:,
Kirigami.Icon source:, QIcon::fromTheme:) and compares them with what the theme
provides; it also lists theme entries nothing asks for, which is how the list below
is kept honest instead of accreting.
Requires: nothing but the standard library.
"""

import argparse
import os
import re
import shutil
import subprocess
import sys
import tarfile
import tempfile

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT_DEFAULT = os.path.join(REPO, "resources", "icons", "quester-symbolic")

# Names the UI can ask for, in the order the artwork should be looked for. The
# leading comment on each line says who asks, so removing an entry can be checked
# against the code rather than guessed at.
ICONS = [
    # --- player transport (footer, tray, notification) ---
    ("media-playback-start", ("actions", "status")),  # footer play, tray
    ("media-playback-pause", ("actions", "status")),  # footer pause
    ("media-playback-playing", ("status",)),  # tray play/pause state
    ("media-playback-paused", ("status",)),  # tray play/pause state
    ("media-skip-forward", ("actions",)),  # footer next
    ("media-skip-backward", ("actions",)),  # footer previous
    ("media-playlist-shuffle", ("actions",)),  # header + drawer toggle
    ("media-playlist-repeat", ("actions",)),  # repeat toggle
    ("media-playlist-repeat-song", ("actions",)),  # repeat-one mode
    # --- header + drawer chrome ---
    ("application-menu", ("actions",)),  # drawer handle, Kirigami global drawer
    ("go-previous", ("actions",)),  # album detail / wrapped back button
    ("go-next", ("actions",)),
    ("edit-find", ("actions",)),  # search field
    ("overflow-menu", ("actions",)),  # Kirigami action overflow
    ("view-list-icons", ("actions",)),  # grid view
    # view-list-details, not view-media-track: Oxygen ships the latter only in
    # simbolicActions/, which it lists under X-KDE-OptionalDirectories - a key Qt
    # does not read - so the name would fall through Inherits=breeze and paint
    # Breeze art instead of the user's theme.
    ("view-list-details", ("actions",)),  # track list view
    ("view-media-artist", ("actions",)),  # artist view
    ("view-media-playlist", ("actions",)),  # playlists (was: playlist-editor)
    ("view-statistics", ("actions",)),  # Wrapped
    ("view-refresh", ("actions",)),  # rescan library
    ("configure", ("actions",)),  # settings
    ("document-properties", ("actions",)),  # album details
    ("edit-rename", ("actions",)),
    ("edit-delete", ("actions",)),  # playlist / queue removal
    ("list-add", ("actions",)),  # add to playlist
    ("list-remove", ("actions",)),
    ("document-save", ("actions",)),  # save queue
    ("document-open-folder", ("actions",)),  # library folder
    ("document-import", ("actions",)),
    ("document-export", ("actions",)),
    ("document-new", ("actions",)),
    ("edit-clear", ("actions",)),  # clear filter / queue
    ("edit-clear-all", ("actions",)),
    ("edit-copy", ("actions",)),
    ("edit-paste", ("actions",)),
    ("edit-select-all", ("actions",)),
    ("edit-find-replace", ("actions",)),
    ("window-close", ("actions",)),  # sheets, dialogs
    ("dialog-ok", ("actions",)),  # confirmations
    ("dialog-cancel", ("actions",)),  # Breeze draws this as a crossed circle
    ("dialog-information", ("status",)),  # Kirigami InlineMessage
    ("dialog-warning", ("status",)),
    ("dialog-error", ("status",)),
    ("help-about", ("actions",)),  # about sheet
    ("help-contextual", ("actions",)),
    ("application-exit", ("actions",)),  # tray quit
    ("folder", ("places",)),
    ("folder-music", ("places",)),
    ("network-server", ("devices", "apps")),  # Jellyfin source
    ("network-connect", ("actions",)),
    ("starred", ("actions", "status")),  # favourites
    ("non-starred", ("actions", "status")),
    # --- placeholders that are deliberately not monochrome ---
    ("media-optical-audio", ("devices", "apps")),  # album roulette
    ("audio-x-generic", ("mimetypes", "apps")),  # missing cover art
]

# Context names as they appear in the source theme.
CONTEXTS = ("actions", "apps", "status", "places", "preferences", "devices",
            "categories", "emblems", "mimetypes", "applets", "animations")
# Grid order: 22 is Breeze's chrome grid, so it is the one the theme declares.
SIZES = ("22", "32", "16", "24", "48", "64")


def source_tree():
    """breeze-icons' icons/ dir: the pinned submodule, else the committed tarball."""
    sub = os.path.join(REPO, "vendor", "breeze-icons", "icons")
    if os.path.isdir(os.path.join(sub, "actions")):
        return sub, submodule_revision()
    tarballs = sorted(f for f in os.listdir(os.path.join(REPO, "android"))
                      if f.startswith("breeze-icons-") and f.endswith(".tar.xz"))
    if not tarballs:
        sys.exit("no breeze-icons found: neither vendor/breeze-icons nor "
                 "android/breeze-icons-*.tar.xz")
    work = tempfile.mkdtemp(prefix="breeze-icons-")
    with tarfile.open(os.path.join(REPO, "android", tarballs[0])) as tf:
        tf.extractall(work)
    top = os.path.join(work, os.listdir(work)[0], "icons")
    return top, tarballs[0].replace("breeze-icons-", "").replace(".tar.xz", "")


def submodule_revision():
    try:
        out = subprocess.run(["git", "-C", os.path.join(REPO, "vendor", "breeze-icons"),
                              "describe", "--tags", "--always"],
                             capture_output=True, text=True, check=True)
        return out.stdout.strip()
    except Exception:
        return "unknown"


def find_artwork(src, name, preferred):
    """(path, is_symbolic) for one icon name: the symbolic drawing first."""
    for suffix, symbolic in (("-symbolic.svg", True), (".svg", False)):
        order = list(preferred) + [c for c in CONTEXTS if c not in preferred]
        for size in SIZES:
            for ctx in order:
                cand = os.path.join(src, ctx, size, name + suffix)
                if os.path.isfile(cand):
                    # Upstream ships -symbolic names as symlinks onto the plain
                    # file; resolve so the theme holds real bytes.
                    return os.path.realpath(cand), symbolic
    return None, False


def licence_header(version):
    return (f"quester-symbolic - bundled icon theme\n"
            f"\n"
            f"Generated by tools/make-symbolic-theme.py from breeze-icons "
            f"{version} (upstream: https://invent.kde.org/frameworks/breeze-icons).\n"
            f"\n"
            f"The icon artwork is Copyright KDE e.V. and the respective authors and\n"
            f"is licensed under the Creative Commons Attribution 4.0 International\n"
            f"Public License (CC-BY-4.0). Upstream licence texts: COPYING-ICONS.\n"
            f"\n"
            f"Only the single-colour `*-symbolic' drawings are taken, so that the\n"
            f"application chrome can be tinted by the style; both spellings of each\n"
            f"name are provided because callers mix them.\n")


def build(out_dir, src, version, verbose=True):
    icon_dir = os.path.join(out_dir, "scalable", "actions")
    shutil.rmtree(out_dir, ignore_errors=True)
    os.makedirs(icon_dir)
    rows, missing = [], []
    for name, preferred in ICONS:
        path, symbolic = find_artwork(src, name, preferred)
        if path is None:
            missing.append(name)
            continue
        with open(path, "rb") as f:
            data = f.read()
        with open(os.path.join(icon_dir, name + ".svg"), "wb") as f:
            f.write(data)
        if symbolic:
            with open(os.path.join(icon_dir, name + "-symbolic.svg"), "wb") as f:
                f.write(data)
        rows.append((name, os.path.relpath(path, src), len(data), symbolic))
    with open(os.path.join(out_dir, "index.theme"), "w") as f:
        # One scalable directory carries everything: Qt's theme lookup matches on
        # file name, so the freedesktop Context only matters for tools that browse
        # the theme, and MaxSize lets the 48 px player button use the same vector.
        f.write("[Icon Theme]\nName=quester-symbolic\n"
                "Comment=Breeze symbolic icons bundled with Quester\n"
                "Directories=scalable/actions\n\n"
                "[scalable/actions]\nContext=Actions\nSize=22\nMinSize=8\n"
                "MaxSize=512\nType=Scalable\n")
    with open(os.path.join(out_dir, "ATTRIBUTION.md"), "w") as f:
        f.write(licence_header(version))
    if verbose:
        total = sum(r[2] * (2 if r[3] else 1) for r in rows)
        print(f"quester-symbolic: {len(rows)} names, {len(rows) + sum(1 for r in rows if r[3])}"
              f" files, {total / 1024:.0f} KiB from breeze-icons {version} -> {out_dir}")
        for name, rel, size, symbolic in rows:
            print(f"  {'sym ' if symbolic else 'flat'} {name:<26} {rel:<44} {size}B")
        if missing:
            print("  NOT IN BREEZE: " + " ".join(missing))
    return rows, missing


USED_RE = re.compile(
    r"""(?:breezeName|icon\.name|iconName|source|fromTheme)\s*(?:[:=(]\s*)?"""
    r"""\x22([a-z][a-z0-9]*(-[a-z0-9]+)+(-symbolic)?)\x22""")


def used_names():
    """Icon-name literals the QML and C++ actually ask for."""
    found = set()
    for root, dirs, files in os.walk(REPO):
        dirs[:] = [d for d in dirs if d not in ("build", ".git", "vendor", "android",
                                                "presets", "docs")]
        for fn in files:
            if not fn.endswith((".qml", ".cpp", ".h")):
                continue
            with open(os.path.join(root, fn), encoding="utf-8", errors="replace") as f:
                for m in USED_RE.finditer(f.read()):
                    found.add(m.group(1))
    return found


def check(out_dir):
    have = {fn[:-4] for fn in os.listdir(os.path.join(out_dir, "scalable", "actions"))
            if fn.endswith(".svg")}
    ask = used_names()
    # -symbolic spellings resolve to the same entry we ship under the plain name.
    unmet = sorted(n for n in ask if n not in have and n.replace("-symbolic", "") not in have)
    extra = sorted(n for n in have if n.replace("-symbolic", "") not in
                   {a.replace("-symbolic", "") for a in ask})
    print(f"theme answers {len(have)} file names; code asks for {len(ask)}")
    if unmet:
        print("asked for but NOT in the theme: " + " ".join(unmet))
    if extra:
        print("in the theme but not statically referenced (kept on purpose for "
              "Kirigami/style internals): " + " ".join(extra))
    return 0


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--out", default=OUT_DEFAULT)
    ap.add_argument("--check", action="store_true", help="only audit name coverage")
    args = ap.parse_args()
    if args.check:
        return check(args.out)
    src, version = source_tree()
    build(args.out, src, version)
    return 0


if __name__ == "__main__":
    sys.exit(main())
