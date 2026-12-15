# Unified player footer

Date: 2026-12-15
Scope: small change (QML only)

## Intent and why

`footer: Item { id: bottomControls }` (qml/main.qml 973–1438, 466 lines) holds two
mutually exclusive footers:

- `standardControls` (979–1207) — shown for `wrappedView`, `albumDetailView`, `settingsView`
- `visualizerControls` (1210–1437) — shown for `libraryView`, `queueView`, `playlistsView`, `visualizerView`

They duplicate the seek `Slider` (same background, handle, progress fill and `Binding`; only
the id and margins differ), both `AndroidSeekToggle` shuffle/repeat pairs (identical except
which bar they anchor to), and all five transport buttons. They have already drifted: shuffle
is a text `Button` with `icon.name`/`highlighted` in one and a flat `MIcon` button in the
other, transport icons are 22/24/20 vs 32/48/26 × `controlScale`, one shows `artist — album`
and the other `artist`.

Standardize on `visualizerControls` so there is one footer.

## Goals

- One footer implementation — `visualizerControls`'s layout and behaviour — in all seven states.
- Byte-identical rendering in the four states that already use it.
- `standardControls` deleted outright (~229 lines), including its dead `footerAlbumArt`.
- The footer's Back button becomes the only Back affordance, and it returns to the **view the
  user came from**, held in a transient in-memory slot — not to a hardcoded `libraryView`.

## Navigation: a transient previous view

`coverFlow` already has this idea in one place: `openPlaylists()` sets
`playlistReturnView = state` before switching (main.qml 1455–1458), and two Back affordances
read it (774 on Android, 967 on desktop). Generalize that into the single mechanism:

```qml
property string previousView: ""                     // in-memory only, never persisted
function goView(name) {
    if (name === state) return
    previousView = name === "libraryView" ? "" : state
    state = name
}
function goBack() {
    var target = previousView || "libraryView"
    previousView = ""
    state = target
    if (state !== "albumDetailView") albumDetailView.selectedAlbum = null
}
```

Rules:

- **Drill-ins record.** `openTrackView`, `openPlaylists`, `animateAlbumArtIntoFlow`, the drawer
  entries (Library / Wrapped / Settings) and SettingsView all go through `goView`.
- **The queue ↔ visualizer toggle does not record** (`toggleQueueVisualizer`, 191–193). Those two
  are siblings reached by tapping the now-playing block, not a level down; Back must still mean
  "leave the now-playing chrome", as it does today.
- **Going to `libraryView` clears the slot** — library is the root, so Back is never aimed at a
  place you can then back out of again.
- **Back consumes the slot** (one step deep, then the `libraryView` fallback), matching how
  `playlistReturnView` behaves today.
- Once `previousView` covers it, **`playlistReturnView` and the two playlists-only Back buttons
  are deleted**: the footer Back reads the same slot, so they are the same control twice.
- Back stays `visible: coverFlow.state !== "libraryView"`, and its tooltip and `ToolTip.text`
  name the actual target instead of always saying "Return to library".

## Non-goals

- Not extracting a `PlayerFooter.qml` component (option B below). That wants the theme colors
  as a `pragma Singleton` first; deferred.
- Not fixing icon contrast in the window toolbar, the macOS drawer (`isMenu` menu mode), or
  album detail's `ActionToolBar`. This change removes two of those paths as a side effect,
  the rest is separate work.
- No change to playback, queue, library or visualizer behaviour. Back's *target* does change —
  that is the navigation section above, not a side effect.

## Anti-goals (a failure even if it builds)

- Any new `visible: coverFlow.state === …` branch inside the footer — the two-footer divergence
  is what this removes.
- Losing `animateAlbumArtIntoFlow` (tap the footer art) or `toggleQueueVisualizer` (tap
  now-playing).
- Any pixel change in library / queue / playlists / visualizer.
- `previousView` surviving a restart, or being written to QSettings / the queue file. It is
  navigation history for one session, nothing more.

## Constraints

- QML only. The uncommitted `QUESTER_SHOTS_DIR` addition in src/main.cpp (album-detail and
  drawer captures) is test scaffolding kept for verification, not part of this change.
- Must keep working on Android (Material Symbols glyphs through `MIcon`), desktop (Breeze) and
  PureDarwin, where `noPlatformTheme` is true and `Kirigami.Theme` gives no usable palette.
- Footer height stays 84 (Android) / 100 (desktop); `visualizerControls` already fits its
  larger icons in that height.
- No id inside either footer is referenced from outside it (verified), so the merge is local.

## Approaches

**A. Merge in place** — delete `standardControls`, drop the state gate on `visualizerControls`.
Chosen. Smallest diff, verifiable by pixel comparison, leaves the unified footer
self-contained so extraction stays a clean later step.

**B. Merge and extract to `qml/PlayerFooter.qml`** — rejected for now. The footer reads
`themeTextColor`, `themeHighlightColor`, `themeHighlightedTextColor`, `themeBackgroundColor`,
`themeViewBackgroundColor`, `fontScale`, `controlScale`, `nowPlayingTitle`, `nowPlayingArtist`
and `coverFlow.state` from the window, so the component needs ~10 properties threaded in unless
the theme colors first become a singleton.

**C. Keep both footers, factor shared pieces (`SeekSlider`, `TransportRow`) into components** —
rejected. It preserves the two implementations that are allowed to drift, which is the problem.

## Decided by the user

Standardize on `visualizerControls`, merged in place (A).

## Calls I made — correct any of these

1. **One Back button.** Delete `albumDetailView`'s `Kirigami.ActionToolBar` (main.qml
   2574–2586), SettingsView's Back button (SettingsView.qml 66–71), and the two playlists-only
   Back affordances (main.qml 768–777 and 963–968). The footer Back calls `coverFlow.goBack()`,
   which returns to `previousView` and falls back to `libraryView` when the slot is empty;
   leaving album detail clears `albumDetailView.selectedAlbum`. `wrappedView` currently has no
   Back at all and gains one.
2. **`SettingsView.closed()` becomes dead** once its Back button goes (it is the only emitter,
   main.qml:2553 the only listener). Delete the signal and the handler; SettingsView is opened
   and left through `coverFlow.goView` / `goBack` like every other view.
3. **Back button uses `MIcon`** (`glyph: "arrow_back"`, `breezeName: "go-previous"`,
   `color: themeTextColor`) like every other footer icon, so Android gets the Material glyph.
   This is consistency, not a bug fix: `QQuickIcon::color` is a real property in Qt 6.12.1, so
   the current `icon.color` binding does work.
4. **Now-playing text**: right-aligned, 16/12, artist only. The `artist — album` line that
   `standardControls` showed goes away in the three views that move over.
5. **Transport sizes**: `visualizerControls`'s everywhere — 32/48/26 × `controlScale` icons,
   60×60 play disc on desktop (was 48×48).
6. **Shuffle**: the flat `MIcon` button everywhere; the text `Button` with `icon.name`,
   `icon.color` and `highlighted` goes.
7. **Tap on now-playing** (`toggleQueueVisualizer`) enabled in every state except
   `settingsView`, where jumping to the visualizer makes no sense.
8. **Album art stays library-only** (`libraryAlbumArt`, TapHandler → `animateAlbumArtIntoFlow`).
   `footerAlbumArt` is deleted: it is `visible: state === "libraryView"` inside a footer that
   only shows when state ≠ `libraryView`, so it has never rendered.
9. **Album-detail header re-flow**: removing the `ActionToolBar` takes a 120 px
   `Layout.preferredWidth` out of that `RowLayout`, shifting the cover art to the left edge.
   Leave the remaining margins as they are unless the result looks unbalanced.

## Verification

- `QUESTER_SHOTS_DIR` run before and after, across all seven states. Library, queue, playlists
  and visualizer shots must be byte-identical; wrapped, album-detail and settings shots show the
  new footer with a visible Back button.
- Host regression suite (34 tests) plus manual seek / pause / resume.

## Left to the builder

The exact diff: line ranges above, the nine calls, and the verification run.
