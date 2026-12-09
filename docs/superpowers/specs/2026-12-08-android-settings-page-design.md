# Settings as a View State — Design

**Date:** 2026-12-08 (revised 2026-12-08, superseding the page/window variants)
**Status:** Approved
**Scope:** Settings on Android and desktop, shared sections

## Problem

Settings was a top-level `Window` (`qml/SettingsWindow.qml`). Android's Qt QPA
supports a single GL surface; showing a second top-level window aborts the
process:

```
F quester: FATAL: Failed to acquire deadlock protector for
           QAndroidPlatformOpenGLWindow::eglSurface().
```

Reproduced twice on the Samsung test device by tapping **Settings** in the
drawer. A second `QQuickWindow` must not be shown on Android at all. A pushed
`pageStack` page was tried next and rejected in review: it renders outside the
app's view model (on desktop it appears as a second column beside the library).

## Goal

- Settings is a first-class view in the app's existing `coverFlow` state
  machine, on both platforms, exactly like `albumDetailView`.
- Every existing setting and action preserved (library, scrobbling, visualizer,
  shuffle, queue, Jellyfin).
- One source of truth for the settings controls and one presentation on both
  platforms.

## Non-goals

- Keeping desktop's tabbed floating window or `Cancel/Apply/OK`. All settings
  already apply immediately; there is nothing to defer or restore.
- Responsive layout of the main library UI (separate issue).
- Any Jellyfin behavior change.

## Decision

### `SettingsView` (in-window overlay)

New `qml/SettingsView.qml`, modelled on `albumDetailView`:

- Root `Item`; host anchors it to fill `coverFlow` with `z: 2`.
- Header row: **Back** button (`go-previous`) and a level-2 heading
  **Settings**; Back emits `closed()`, host returns to `libraryView`.
- `ScrollView` containing a centered `ColumnLayout` (max width 700 px) of one
  `Kirigami.Card` per section, spacing `Kirigami.Units.largeSpacing`.
- One card per section, each with a `Kirigami.Heading` (level 3) and the shared
  section component:

  1. **Library** — music folders, Rescan Library.
  2. **ListenBrainz** — connection status, token field, Connect/Disconnect,
     Open ListenBrainz settings.
  3. **Last.fm** — Authenticate / Complete authentication, Deauthenticate,
     status line.
  4. **Visualizer** — color preset, appearance, style, bar size, bar gap, bar
     opacity; debug animation overrides only when `debugBuild`.
  5. **Shuffle** — shuffle algorithm, explanation, album run limit
     (conditionally visible), GIST scan + progress.
  6. **Queue** — Clear Queue.
  7. **Jellyfin** — connection status, server/username/password, Connect /
     Disconnect, Sync Now, syncing/error lines, disconnect explanation.

`Kirigami.Card` (already used by `WrappedView.qml`) provides the card look;
`FormCard` from kirigami-addons is not deployed and is not added.
`SettingsView` exposes `property var visualizerSettings` for the visualizer
debug overrides.

### Shared sections

Each section is a flat QML component under `qml/`, root `Kirigami.FormLayout`,
no heading; the host supplies headings:

- `SettingsLibrarySection.qml`
- `SettingsListenBrainzSection.qml`
- `SettingsLastfmSection.qml`
- `SettingsVisualizerSection.qml` (property `visualizerSettings`)
- `SettingsShuffleSection.qml`
- `SettingsQueueSection.qml`
- `SettingsJellyfinSection.qml`

Status properties (`lastfmAuthToken`, `lastfmAuthStatus`, `listenBrainzStatus`,
`lastSyncError`) live in their components.

### Host integration (`qml/main.qml`)

- Overlay inside `coverFlow`, next to the other state views:

  ```qml
  SettingsView {
      id: settingsView
      anchors.fill: parent
      z: 2
      visible: false
      visualizerSettings: visualizerView.settings
      onClosed: coverFlow.state = "libraryView"
  }
  ```

- New state (all other overlays hidden):

  ```qml
  State {
      name: "settingsView"
      // visualizerView, wrappedView, queueListView, playlistListView,
      // albumDetailView -> hidden
      PropertyChanges { target: settingsView; opacity: 1; visible: true }
  }
  ```

- Drawer action: `onTriggered: coverFlow.state = "settingsView"`.
- `--view settings` maps to the state (same mechanism as the other views).
- Android system back:

  ```qml
  onClosing: function(close) {
      if (Qt.platform.os === "android" && coverFlow.state === "settingsView") {
          close.accepted = false
          coverFlow.state = "libraryView"
      }
  }
  ```

`SettingsWindow.qml` and the intermediate `SettingsPage.qml` are removed.

### Build registration

All QML files are added to the `QML_FILES` list of `qt_add_qml_module` in
`CMakeLists.txt`; flat filenames avoid subdirectory type-resolution questions.

## Risks / open points

- **Card + FormLayout sizing on narrow screens** — build full-width fields and
  verify on-device; fall back to heading+separator groups if a card misbehaves.
- **Cover flow interactions** — the overlay covers the library (`z: 2`) but the
  footer transport controls stay visible below it; confirm nothing behind the
  cards receives input on device.
- **Visualizer object** — passed explicitly; the section never looks up
  `visualizerView` by id.
- **Desktop regression** — the tabbed window is gone; confirm the card view is
  comfortable with a mouse and that every control still writes through.

## Verification

1. Desktop: build; open Settings from the drawer; cards render and scroll.
   Change a visualizer/shuffle value and confirm it takes effect (no Cancel).
   `--view settings` opens the state directly.
2. Android: build/sign/install, open drawer → Settings; the view covers the
   window with cards, no `FATAL` and no `eglSurface` deadlock message in
   logcat; scroll to the Jellyfin card; Back header and system back return to
   the library without exiting.
3. Confirm no code path creates a second top-level window on Android.
