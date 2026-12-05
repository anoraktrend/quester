# Quester [![License](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)

> ## A modern, visually rich music player for your local library — built with Qt 6 and QML

## Table of Contents

- [About](#about)
- [Features](#features)
- [Gallery](#gallery)
- [Prerequisites](#prerequisites)
- [Installation](#installation)
- [Prebuilt Binaries](#prebuilt-binaries)
- [Usage](#usage)
- [Visualizer](#visualizer)
- [Statistics & Scrobbling](#statistics--scrobbling)
- [Contributing](#contributing)
- [License](#license)

## About

Quester is a desktop music player for your **local music library**. It indexes your music folders into a fast, SQLite-backed library database (metadata via TagLib), and presents it through a fluid, album-art-focused interface built with C++, Qt Quick (QML) and KDE Kirigami — complete with a real-time spectrum visualizer, queue management, playlists, listening statistics and scrobbling.

## Features

- **Local Music Library:** scans your music folders and builds a searchable database with TagLib metadata (title, artist, album, embedded artwork).
- **Three Library Views:** Tracks, Album Grid, and Artists (with drill-down into an artist's albums), plus a filter box that narrows the current view.
- **Album Details:** full track list with numbering and durations for the selected album.
- **Queue with Cover-Flow:** your play queue rendered as an album cover-flow floating over the live visualizer backdrop, with shuffle, repeat, save and clear.
- **Playlists:** create and manage playlists from the queue or the library.
- **Spectrum Visualizer:** real-time FFT bar visualizer (Gist) with user-definable color gradient presets and four audio tap sources: PipeWire, PulseAudio, FIFO, and CoreAudio (macOS).
- **Wrapped:** a year-in-review style recap of your listening habits.
- **Statistics Tracking:** weekly, monthly, yearly, and all-time most-played statistics, stored locally.
- **Scrobbling:** submit plays to ListenBrainz and Last.fm.
- **Automatic Artwork & Metadata:** embedded and local artwork, MusicBrainz lookups for missing data.
- **MPRIS Support (Linux):** control via system media keys, desktop widgets, and multimedia keyboards.
- **System Tray:** minimize to the system tray with playback controls.
- **Cross-Platform:** Linux and macOS, with CI-built binaries on every push.

## Gallery

**Album grid — browse your library by cover art**

![Album grid](img/screenshot-album-grid.png)

**Album details — the selected album's track list**

![Album details](img/screenshot-album-details.png)

**Artists**

![Artists](img/screenshot-artists.png)

**…and drill down into an artist's albums**

![Artist albums](img/screenshot-artist-albums.png)

**Queue — the play queue as a cover-flow floating over the live visualizer**

![Queue](img/screenshot-queue.png)

**Spectrum visualizer**

![Visualizer](img/screenshot-visualizer.png)

<p align="center">
  <img src="img/screenshot-visualizer-windowed.png" width="49%" alt="Visualizer in a window">
  <img src="img/screenshot-queue-windowed.png" width="49%" alt="Queue in a window">
</p>

## Prerequisites

To build Quester, you need the following dependencies installed on your system:

- **C++ Compiler** supporting C++23 (Clang or GCC)
- **CMake** (3.22 or higher) and Ninja (recommended)
- **Qt 6** (6.8 or higher) — including Multimedia, Qml, Quick, QuickControls2, Sql, Concurrent, Xml, DBus
- **KDE Frameworks 6** (6.8 or higher) — Kirigami, KIO, Config, CoreAddons, DBusAddons, I18n, Notifications, StatusNotifierItem, WidgetsAddons
- **Extra CMake Modules (ECM)** (6.8 or higher)
- **TagLib** (2.0 or higher)
- **PulseAudio** (libpulse) and **PipeWire** (libpipewire-0.3, libspa-0.2) — Linux
- **FFTW3** (optional — Kiss FFT is used as a fallback on Linux; macOS uses the Accelerate framework)
- **libunwind** (optional — used for crash backtraces when available)

### Ubuntu/Debian

The following package set is what the CI builds with:

```bash
sudo apt install build-essential cmake ninja-build pkg-config extra-cmake-modules \
    qt6-base-dev qt6-declarative-dev qt6-multimedia-dev qt6-tools-dev \
    libkirigami-dev libkf6config-dev libkf6configwidgets-dev \
    libkf6coreaddons-dev libkf6dbusaddons-dev libkf6i18n-dev \
    libkf6notifications-dev libkf6statusnotifieritem-dev \
    libkf6widgetsaddons-dev libkf6kio-dev \
    libtag-dev libfftw3-dev libpulse-dev \
    libpipewire-0.3-dev libspa-0.2-dev
```

### macOS

Qt 6 and the KDE Frameworks are easiest to obtain through [KDE Craft](https://community.kde.org/Craft); the Homebrew packages cover the rest:

```bash
brew install cmake ninja pkgconf taglib fftw libomp
```

The release workflow (`.github/workflows/release.yml`) contains a complete, proven macOS build recipe using Craft.

## Installation

1. Clone the repository and initialize submodules:

   ```bash
   git clone https://codeberg.org/anoraktrend/Quester.git
   cd Quester
   git submodule update --init --recursive
   ```

2. Configure with CMake:

   ```bash
   cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
   ```

3. Build:

   ```bash
   cmake --build build
   ```

4. (Optional) Install system-wide:

   ```bash
   sudo cmake --install build
   ```

## Prebuilt Binaries

Every push to `main` produces CI artifacts on GitHub Actions:

- **Linux** — glibc and musl builds as `.tar.gz` archives (x86_64)
- **macOS** — an ad-hoc signed `.app` bundle as a `.zip` (arm64)

Tagged releases (`v*`) additionally produce a GitHub release. See the [Actions page](https://github.com/anoraktrend/quester/actions) for the latest artifacts.

## Usage

On first launch, Quester starts scanning your XDG Music directory. To use different locations, set **Music folders** in the Settings window — the library scanner watches those directories and keeps the database up to date in the background.

Run the application from the build directory:

```bash
./build/bin/quester
```

### Command-Line Options

```
--visualizer, -v            Start directly in visualizer mode
--view <view>               Start in a specific view (library, visualizer, queue, playlists, wrapped)
--view-mode <mode>          Start with a specific library mode (tracks, grid, artists)
--minimized, -m             Start minimized to the system tray
--fullscreen, -f            Start in fullscreen mode
--preset-path <dir>         Load visualizer presets from a custom directory
--audio-source <source>     Visualizer audio source (pipewire, pulseaudio, fifo on Linux;
                            coreaudio, fifo on macOS)
--no-detach                 Run in the foreground (do not detach from the terminal)
```

## Visualizer

### Audio Sources

The spectrum analyzer does not analyze the player output directly — it taps the audio leaving your system, so it works with Quester's own playback and with anything else you play:

- **PipeWire** (default on Linux)
- **PulseAudio** (monitor capture)
- **FIFO** — a raw PCM pipe such as MPD's `fifo` output; the bundled `setup_mpd.py` script installs and configures MPD with a FIFO at `/tmp/mpd.fifo` for this purpose
- **CoreAudio** (macOS)

### Gradient Presets

Quester lets you customize the bar visualizer colors with preset files. Create a directory named `presets` inside your Quester config folder (e.g. `~/.config/Quester/presets/`) and add a `.json` file.

The JSON file contains a single root object where keys are preset names and values are color definitions.

*Simple color list (gradient):*

```json
{
  "Rainbow": ["#E50000", "#FF8D00", "#FFEE00", "#028121", "#004CFF", "#770088"]
}
```

*Weighted gradients:*

```json
{
   "Uneven": {
      "colors": ["#FF0000", "#00FF00", "#0000FF"],
      "weights": [1, 4, 1]
   }
}
```

## Statistics & Scrobbling

Quester includes built-in statistics tracking and supports scrobbling to multiple services.

### Statistics Tracking

Quester automatically tracks your listening habits and stores them locally in a SQLite database. View your statistics in the app:

- **Weekly:** most played artists, albums, and songs from the past 7 days
- **Monthly:** listening statistics for the current month
- **Yearly:** year-to-date statistics
- **All Time:** complete listening history since you started using Quester

### Wrapped Feature

Quester can generate a "Wrapped" summary — a visual recap of your listening habits including top artists, albums and songs, total listening time, activity graphs, and album art collages.

### ListenBrainz Integration

Quester can submit your plays to [ListenBrainz](https://listenbrainz.org/), a free and open-source music tracking service.

1. Go to Settings → Statistics
2. Enter your ListenBrainz token (get it from your ListenBrainz profile)
3. Enable automatic submissions

### Last.fm Integration

Quester supports scrobbling to Last.fm:

1. Go to Settings → Statistics
2. Click "Connect to Last.fm"
3. Authorize Quester to access your account
4. Your plays will be automatically submitted

## Contributing

Contributions are what make the open source community such an amazing place to learn, inspire, and create. Any contributions you make are **greatly appreciated**.

1. Fork the Project
2. Create your Feature Branch (`git checkout -b feature/AmazingFeature`)
3. Commit your Changes (`git commit -m 'Add some AmazingFeature'`)
4. Push to the Branch (`git push origin feature/AmazingFeature`)
5. Open a Pull Request

## License

Distributed under the MIT License. See `LICENSE` for more information.
