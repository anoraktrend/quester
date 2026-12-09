# Android Settings Page (mobile-native) — Design

**Date:** 2026-12-08
**Status:** Proposed
**Scope:** Settings on Android, plus a mechanical desktop refactor to share the same sections

## Problem

Settings is a top-level `Window` (`qml/SettingsWindow.qml`). Android's Qt QPA
supports a single GL surface; showing a second top-level window aborts the
process:

```
F quester: FATAL: Failed to acquire deadlock protector for
           QAndroidPlatformOpenGLWindow::eglSurface().
```

Reproduced twice on the Samsung test device by tapping **Settings** in the
drawer. The app dies instantly, so Settings is unreachable on the only mobile
target we ship. This is not fixable in place: a second `QQuickWindow` must not
be shown on Android at all.

## Goal

- Settings reachable on Android as an in-app, scrollable, phone-native page.
- Every existing setting and action preserved (library, scrobbling, visualizer,
  shuffle, queue, Jellyfin).
- Desktop keeps today's floating settings window with tabs; behavior unchanged.
- One source of truth for the settings controls on both platforms.

## Non-goals

- Redesigning the desktop settings experience.
- Responsive layout of the main library UI (its desktop-width clipping is a
  separate issue; the settings page is built full-width from the start).
- Any Jellyfin behavior change.

## Decision

### Mobile page (Android)

New `qml/SettingsPage.qml`:

- Root: `Kirigami.ScrollablePage` titled **Settings**. The back arrow comes from
  the surrounding `pageStack`; no custom header.
- Content: a vertical `ColumnLayout` of `Kirigami.Card`s, spacing
  `Kirigami.Units.largeSpacing`, full-width cards.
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

`SettingsPage` takes `property var transitionSettings` for the visualizer debug
overrides.

### Sharing with desktop

Extract each section into a flat QML component under `qml/`:

- `SettingsLibrarySection.qml`
- `SettingsListenBrainzSection.qml`
- `SettingsLastfmSection.qml`
- `SettingsVisualizerSection.qml` (property `transitionSettings`)
- `SettingsShuffleSection.qml`
- `SettingsQueueSection.qml`
- `SettingsJellyfinSection.qml`

Each root is a `Kirigami.FormLayout`; the section heading is supplied by the
host (card heading on mobile, tab content on desktop). Scrobbling status
properties move into their components; `SettingsWindow`'s root properties
`lastfmAuthToken`, `lastfmAuthStatus`, `listenBrainzStatus`, and
`lastSyncError` are removed.

`SettingsWindow.qml` keeps its 4 tabs and `Cancel/Apply/OK` footer, but each tab
hosts the shared components inside a `ScrollView` (General joins the others in
being scrollable, fixing its existing clipping risk in the 500×500 window).
`storeInitialValues()` / `restoreInitialValues()` stay as-is; the Cancel
semantics are unchanged on desktop.

On mobile there is no Cancel/Apply/OK: every control already writes through
immediately, so a settings page without a footer is equivalent to pressing OK.
Leaving the page keeps the changes; there is nothing to restore.

### Host integration (`qml/main.qml`)

- Declare an inline component so `visualizerView.settings` is passed
  explicitly (the page must not rely on cross-file id scoping):

  ```qml
  Component {
      id: settingsPageComponent
      SettingsPage { transitionSettings: visualizerView.settings }
  }
  ```

- Drawer action:

  ```qml
  onTriggered: {
      if (Qt.platform.os === "android") {
          if (pageStack.depth === 1)
              pageStack.push(settingsPageComponent)
      } else {
          settingsWindow.show()
      }
  }
  ```

- Android back button: add to the `Kirigami.ApplicationWindow`:

  ```qml
  onClosing: function(close) {
      if (Qt.platform.os === "android" && pageStack.depth > 1) {
          close.accepted = false
          pageStack.pop()
      }
  }
  ```

  Desktop behavior is untouched. The `SettingsWindow` object stays declared but
  is never shown on Android; only `show()` creates the problematic surface.

### Build registration

All new QML files are added to the `QML_FILES` list of `qt_add_qml_module` in
`CMakeLists.txt`; they are flat filenames so no subdirectory type-resolution
questions arise.

## Risks / open points

- **Card + FormLayout sizing on narrow screens** — build full-width fields and
  verify on-device; fall back to heading+separator groups if a card misbehaves.
- **`pageStack` context** — pushing a component created in `main.qml` keeps the
  explicit `transitionSettings` binding; no reliance on implicit id lookup.
- **Double push** — guarded by `pageStack.depth === 1`.
- **Desktop regression** — sections are moved without changing bindings;
  verify each tab and Cancel restore on desktop before shipping.

## Verification

1. Desktop: build, open Settings, check all four tabs render and scroll;
   change a visualizer/shuffle value, Cancel restores it, OK keeps it.
2. Android: build/sign/install, open drawer → Settings; page opens with cards,
   no `FATAL` and no `eglSurface` deadlock message in logcat; scroll to the
   Jellyfin card; header back arrow returns to the library; Android system back
   pops the page instead of exiting.
3. Confirm no path on Android calls `settingsWindow.show()`.
