# Quester 2

A lightweight, native music player for the KDE Plasma desktop, built with
C++, Qt 6, and Kirigami. Quester 2 automatically scans your XDG music
directory, reads track metadata and embedded cover art, and integrates with
Plasma over MPRIS (media keys, the media controller applet, …).

## Features

- Kirigami UI that follows your Plasma color scheme, fonts, and icons
- Music Library, Artists, Albums, and Now Playing views (GlobalDrawer navigation)
- Live search (Ctrl+F), sort modes, and section headers for large libraries
- Play, pause, stop, next, previous, seek, shuffle, and repeat
- Space toggles playback from anywhere
- Automatic scan of `XDG_MUSIC_DIR`, plus folder/file pickers
- `mp3`, `flac`, `ogg`, `oga`, `opus`, `wav`, and `m4a` support
- Metadata and embedded cover art via `QMediaMetaData` (filename and
  `media-optical-audio` fallbacks included)
- Now Playing bar with album art, transport controls, seek and volume sliders
- Real-time 60 FPS spectrum visualizer in the Now Playing view, fed by
  `QAudioBufferOutput` (Hann-windowed FFT, log-spaced bands) and tinted with
  an accent color extracted from the current album art
- iPod-style footer cover with glass shine and mirrored reflection that
  transitions only when playback moves to a different album
- MPRIS2 D-Bus interface (`org.mpris.MediaPlayer2.quester2`) for the Plasma
  Media Controller widget and hardware media keys
- Session persistence with `QSettings`: playlist, volume, shuffle/repeat,
  and last track position are restored on the next start
- Open audio files from the command line or a file manager

## Dependencies

- CMake ≥ 3.24 and Ninja (or Make)
- Qt 6.8+ with the `Multimedia` module (`qt6-base`, `qt6-multimedia`,
  `qt6-declarative`, `qt6-5compat` on Arch-based distros)
- KDE Frameworks 6.10+: Kirigami, I18n, CoreAddons, IconThemes
- Extra CMake Modules (ECM)

## Build

```sh
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build
```

## Run (without installing)

```sh
./build/bin/quester2
```

## Install

```sh
sudo cmake --install build
```

This installs the `quester2` binary, the `org.kde.quester2.desktop` file, and
the application icon. Run `kbuildsycoca6` once afterwards if your application
launcher does not pick up the new entry immediately.

## Usage

- Click a track in the library to play it; right-click for Play/Remove.
- Use the GlobalDrawer (hamburger menu) to switch between Music Library and
  Now Playing, add folders or files, and shuffle everything.
- `quester2 [files…]` adds files to the playlist and starts playing the first.
