# Quester on PureDarwin

PureDarwin is a Darwin kernel and Apple userland without Apple's frameworks,
drivers or WindowServer. The desktop (Argon: `neuswc` + Dock + pddecor +
Finder) is a Wayland session started by the launchd job
`org.puredarwin.argon` through `/usr/libexec/argon-session`, which re-execs
itself via `/usr/libexec/gui-session` so the session runs in a launchd domain.

A program started from that desktop therefore inherits `HOME`, `USER`, `PATH`,
`WAYLAND_DISPLAY` (`/var/run/user/0/wayland-0`, the compositor owner is root)
and `XDG_RUNTIME_DIR`, and nothing else. That is enough for a Wayland client in
general, and not enough for a bundled Qt on PureDarwin:

| Variable | Why PureDarwin needs it | Symptom without it |
| --- | --- | --- |
| `QT_QPA_PLATFORM=wayland` | there is no Cocoa platform plugin in the bundle | falls back to another QPA plugin |
| `QT_QUICK_BACKEND=software` | only when the bundled Qt has no Vulkan; the app picks this itself | window paints nothing |
| `QSG_RHI_BACKEND=vulkan` | PD's Vulkan loader drives the host GPU through virtio-gpu (`venus`), which is what makes `MultiEffect` — the visualizer's blurred artwork — render at all | effects are skipped, and on older builds the window can fail to initialise |
| `XKB_CONFIG_ROOT=/usr/share/X11/xkb` | PD's `libxkbcommon` was packaged with a dead `/nix/store` keymap root | no keyboard |
| `QT_MEDIA_BACKEND=ffmpeg` | no AVFoundation, and the ffmpeg plugin is the only one shipped | **silence** |
| `QT_QUICK_CONTROLS_STYLE=Material` | `org.kde.desktop` (qqc2-desktop-style) is not in the bundle | `QQmlApplicationEngine failed to load component`, no window |
| `QUESTER_NO_PLATFORM_THEME=1`, `QT_QUICK_CONTROLS_MATERIAL_*` | no platform theme, so no system palette to inherit | palette comes from style defaults |

## Two ways to get them

**The app asks for them itself** (preferred). `src/main.cpp` detects
PureDarwin through `ProductName` in
`/System/Library/CoreServices/SystemVersion.plist` — Apple's builds never report
it, while `kern.osproductversion` says `26.5` and is no help — and applies the
same defaults as the wrapper, only where the variable is still empty. A
double-click on the Dock tile needs no setup.

**launchd gives them to the job.** `install-launch-agent.sh` renders
`net.helltop.quester.plist.in` for the current account and loads it, so the
process comes up with the environment from the plist rather than from a shell:

```sh
./install-launch-agent.sh --print     # render only, write nothing
./install-launch-agent.sh             # install + load
./install-launch-agent.sh --start     # ... and start now
./install-launch-agent.sh --remove    # unload + delete
launchctl start net.helltop.quester   # later, from the shell or a Dock tile
```

The `DMG` also carries `run-quester.sh`, which exports the same variables and
execs the bundle; it wins over the app's own defaults because both only fill in
what is unset.

## The visualizer view

Two things that work on Linux or macOS have no answer here, so the view needed a
source and the artwork needed a renderer.

**Samples.** `CoreAudioInput` taps the *input* bus of the default input device
(`setupAudioTap`), and PureDarwin has no capture device at all: the tap call
fails, the analyser sees silence, and the bars sit flat. There is no PulseAudio
sink monitor or PipeWire to record from either. What the platform does have is
the stream the player is already decoding, so `FfmpegTapInput` opens that same
URL with libav, resamples to the analyser's s16/stereo/44100, and paces itself
against `QMediaPlayer::position()` — a frame or two ahead, re-seeking when the
player jumps. The CoreAudio path stays first; the tap only takes over when it
reports that no tap came up, so real macOS keeps recording system audio. Building
without libav (`libavutil >= 57`, i.e. FFmpeg 7 or later) leaves the tap out and
keeps every other source. The tap opens only while audio is actually playing: a
paused or stopped player gives it no position to pace against, and decoding a
track nobody can hear only costs a second stream, so the bars stay flat until
playback starts and re-seek on every jump.

**Artwork.** The backdrop is two `MultiEffect` passes, and a shader effect paints
nothing on the software scene graph — the view was bars over an empty page. The
bundle's Qt is now configured with `FEATURE_vulkan=ON`, which reaches the host
GPU through PD's Vulkan loader and virtio-gpu (`venus`), so the effects render;
`main.cpp` only asks for the RHI it can get, because Qt exits fatally on an
unavailable `QSG_RHI_BACKEND`. `VisualizerView.qml` still keeps a fallback for a
Qt without Vulkan: it scales up the artwork's own thumbnail instead of blurring
it, and that path is what the offscreen tests exercise.

## What was verified on PD 2026.12 (`launchd` as shipped)

- `EnvironmentVariables` and `UserName` in a plist are honoured: a job declared
  `UserName=user` ran as uid 501 with the listed Qt variables, and it played
  audio, while the same bundle binary launched from the desktop with no Qt
  variables was silent and, before the style guard, failed to load `main.qml`.
- `/Library/LaunchAgents` does not exist in the image; create it. launchd
  refuses a plist that is not root-owned (`Dubious ownership on file
  (skipping)`), so chown root:wheel and chmod 644 before loading.
- `launchctl bootstrap gui/501` fails (`Bootstrap failed: 5: Input/output
  error`) and `launchctl setenv` from an ssh session fails (`Socket is not
  connected`): there is no reachable per-user GUI domain. Load with
  `launchctl load -F` in the system domain and drop privileges through
  `UserName`. Domain `setenv` does reach jobs loaded afterwards, but not the
  running session, and it sets no `HOME`, so prefer the job's own
  `EnvironmentVariables`.
- A launchd job gets no `HOME`; PD's accounts are in directoryservice, so
  `/etc/passwd` does not list them. The installer reads the home directory from
  `/var/db/dslocal/nodes/Default/users.passwd` (world-readable, passwd format).
- `plutil`, `iconutil`, `timeout`, `setsid`, GNU `sort -h` and BSD
  `grep \|`-alternation are absent or different; the scripts here avoid them.
- Quester daemonizes by default. A launchd job must run it with `--no-detach`
  or launchd sees the job die the moment it starts.

## Driving it from ssh

`QUESTER_VIZ_PROBE=1` prints the analyser's bar count, non-zero bars, peak, player
state, position and the tap's URL every 700 ms; `QUESTER_SHOTS_DIR=/dir` adds window
grabs, including `shot_visualizer.png`.

- PureDarwin runs no D-Bus daemon, so MPRIS never registers: there is nothing to
  press play from outside. `QUESTER_TEST_PLAY=1` does it in-process with the restored
  session, which is what the play button would do.
- `HOME` does not isolate the library. `QSettings` reaches the real user's preferences
  through CFPreferences whatever `HOME` says, so a probe run indexes the real library
  and its play counts move. Accept that, or do not run it.
- Window grabs are the only screenshot: QMP `screendump` answers `no surface` because
  the compositor renders offscreen.
- Sources synced with `tar` keep their host mtimes, and the host clock is behind the
  guest's, so `ninja` sees them older than its own objects and skips the recompile in
  silence. `touch` every synced file before building, and confirm the new code with
  `strings` on the built binary rather than trusting the build's exit status.
