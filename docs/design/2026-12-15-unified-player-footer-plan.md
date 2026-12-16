# Unified player footer Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Collapse main.qml's two parallel player footers into the `visualizerControls` layout, and make Back return to a transient in-memory previous view instead of a hardcoded `libraryView`.

**Architecture:** QML-only refactor of `qml/main.qml` plus one small QML change in `qml/SettingsView.qml`. Navigation state lives on the existing `coverFlow` item as a single `previousView` slot with `goView()`/`goBack()`, generalizing the `playlistReturnView` mechanism already there. Verification is `qmllint` (clean baseline today), `ctest` (7/7 baseline), and the env-gated `QUESTER_SHOTS_DIR` / `QUESTER_NAV_PROBE` hooks in `src/main.cpp`, which is the repo's established pattern for headless QML checks.

**Tech Stack:** Qt 6.12.1, Qt Quick Controls (Material), Kirigami/KF6 6.32, QML, CMake/Ninja, ctest.

**Spec:** `docs/design/2026-12-15-unified-player-footer-design.md`

## Execution record (2026-12-15/16)

Branch `unified-player-footer`, base `cf2fae2` (v1.7.0). One commit per step group:

| Commit | Content |
| --- | --- |
| `dbf2fe4` | design + plan docs, `QUESTER_SHOTS_DIR` scaffold |
| `0862b42` | `QUESTER_NAV_PROBE` hook |
| `680e426` | `previousView` slot, `goView()` / `goBack()` |
| `e4e0d70` | every drill-in routed through `goView`, `playlistReturnView` deleted |
| `1bd2883` | footers merged into `playerControls` |
| `4142858` | footer Back is the only Back |
| `01f0084` | shot harness reports why a grab failed, JPEG fallback |

Two gates were adapted to what the platform actually gives, both recorded in the execution
ledger: the byte-identical check is a footer-region crop for the states whose pixels are not
deterministic across runs, and PureDarwin verification runs on the RHI path because
`grabWindow()` returns a null image under the forced software backend.

## Global Constraints

- QML files are embedded via `qt_add_qml_module(quester … QML_FILES …)` at `CMakeLists.txt:353-370`. This plan adds no QML file, so that list does not change.
- Must work on Android (Material Symbols glyphs through `MIcon`), desktop (Breeze theme) and PureDarwin, where `noPlatformTheme` is true and `Kirigami.Theme` yields no usable palette. Every icon in the footer takes an explicit `color:` — never rely on a default.
- Footer height stays `Qt.platform.os === "android" ? 84 : 100` (`main.qml:975`). Do not change it.
- `previousView` is in-memory only. It must never be written to QSettings or the queue file.
- No new `visible: coverFlow.state === …` branch may be added inside the footer.
- Seven states exist: `libraryView`, `visualizerView`, `queueView`, `playlistsView`, `wrappedView`, `albumDetailView`, `settingsView` (`main.qml:1489-1535`). `coverFlow.state` starts as a *binding* on `startView` (`main.qml:1481-1488`); the first imperative assignment breaks it, which is already how the code behaves.
- Build with `ninja -C build quester`. The C++ regression gate is `cd build && ctest`: **7 targets**, all passing in ~10 s — `appstreamtest` (from ECM's `KDECMakeSettings`, included at `CMakeLists.txt:89`) plus our six: `test_librarydatabase`, `test_jellyfinclient`, `test_queuemanager`, `test_models`, `test_materialpalette`, `test_visualizerfft`. The spec's "34 tests" counts test *functions* inside those targets, not targets. There is no QML test harness in this repo, which is why navigation behaviour is pinned by the `QUESTER_NAV_PROBE` hook instead. Run headless with:
  `HOME=<tmp> XDG_RUNTIME_DIR=/run/user/1000 DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software QT_MEDIA_BACKEND=ffmpeg QUESTER_INSTANCE_SUFFIX=<uniq> build/bin/quester --no-detach`
  A fresh `HOME` per run keeps QSettings/library state out of the real profile.

## Review Focus

1. **Cold start with a restored queue.** `previousView` is `""`, yet the app can open directly in `visualizerView`/`queueView` via `startView`. Back must land on `libraryView`, never on an empty state that renders nothing. → Task 1, probe case `cold-fallback`.
2. **Back pressed while already in `libraryView`.** The button is hidden there, but `goBack()` is callable from `onClosing` (Android hardware back) and from any future caller. It must be a no-op, not a blank view. → Task 1, probe case `back-at-root`.
3. **Two Backs in a row.** The slot is consumed on the first; the second must fall back to `libraryView` rather than replaying the consumed view. → Task 1, probe case `double-back`.
4. **`animateAlbumArtIntoFlow`'s early return** (`main.qml:196-199`, no art or empty queue) sets the state directly. It must still record the previous view, or Back from the visualizer is stranded. → Task 2, probe case `art-early-return`.
5. **Android phone geometry.** The footer Back is anchored left below the seek bar, where the `AndroidSeekToggle` shuffle sits at the bar's left end (`main.qml:1270-1280`). At 84 px tall they must not overlap, and the Back must stay inside the footer. → Task 4, phone-size shot.

---

### Task 1: `previousView` slot with `goView()` / `goBack()`, proven by a nav probe

**Files:**
- Modify: `qml/main.qml:1441-1458` (the `coverFlow` property/function block)
- Modify: `src/main.cpp` (new `QUESTER_NAV_PROBE` block, next to the existing `QUESTER_VIZ_PROBE` block at ~1229)

**Interfaces:**
- Consumes: `coverFlow.state` (existing), `albumDetailView.selectedAlbum` (existing, `main.qml:2563`).
- Produces, for Tasks 2-4:
  - `coverFlow.previousView : string` — the view to return to, `""` when there is none. In-memory only.
  - `coverFlow.goView(name : string) -> void` — record the current state as `previousView` (clearing it when `name === "libraryView"`), then set `state = name`. No-op when `name === state`.
  - `coverFlow.goBack() -> void` — set `state` to `previousView || "libraryView"`, clear `previousView`, and clear `albumDetailView.selectedAlbum` unless the destination is `albumDetailView`.

- [x] **Step 1: Add the `QUESTER_NAV_PROBE` hook to `src/main.cpp`**

Gate it on `!qEnvironmentVariableIsEmpty("QUESTER_NAV_PROBE")` inside the same `QQuickWindow` branch that hosts the shots harness (`main.cpp:1132-1216`), so it only runs when asked. Find `coverFlow` with `win->findChild<QQuickItem *>("coverFlow")` (the objectName already exists, `main.qml:1442`). Drive a scripted sequence with `QTimer::singleShot` at 300 ms spacing and print one line per step with `qDebug()`, formatted exactly:

```
NAV-PROBE <label>: state=<state> previousView=<previousView>
```

Call the QML functions with `QMetaObject::invokeMethod(coverFlow, "goView", Q_ARG(QVariant, QStringLiteral("albumDetailView")))` and `…"goBack"`, and read both properties back with `coverFlow->property(…)`. The `<label>` values and the calls, in order:

| label | call |
| --- | --- |
| `cold-start` | none |
| `drill-album` | `goView("albumDetailView")` |
| `drill-settings` | `goView("settingsView")` |
| `back-1` | `goBack()` |
| `back-2` | `goBack()` |
| `cold-fallback` | `goView("queueView")`, then `goBack()`, then `goBack()` again with no drill in between — print after each of the three, labelled `cold-fallback-a/b/c` |
| `back-at-root` | `goBack()` while in `libraryView` |
| `double-back` | `goView("wrappedView")`, `goBack()`, `goBack()` — labelled `double-back-a/b/c` |
| `sibling-toggle` | `goView("queueView")`, then `QMetaObject::invokeMethod(win, "toggleQueueVisualizer")` (`main.qml:191`) |

Exit with `QCoreApplication::exit(0)` after the last print.

- [x] **Step 2: Build and run the probe; verify it fails for the right reason**

Run: `ninja -C build quester && QUESTER_NAV_PROBE=1 <headless env> build/bin/quester --no-detach 2>&1 | grep NAV-PROBE`
Expected: no `NAV-PROBE` lines beyond `cold-start`, and the log contains `TypeError: Property 'goView' of object QQuickItem(…) is not a function`.

- [x] **Step 3: Implement the slot and the two functions in `qml/main.qml`**

Insert directly after `property string playlistReturnView: "libraryView"` (`main.qml:1444`), leaving `playlistReturnView` in place for now — Task 2 removes it. Bodies are fixed by the spec, not by choice:

```qml
// Where Back returns to. One slot, in memory only: the view tree is two
// levels deep, so a stack would never reach a second frame.
property string previousView: ""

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

- [x] **Step 4: Rebuild and run the probe; verify the pinned output**

Run: same command as Step 2.
Expected, exactly:

```
NAV-PROBE cold-start: state=libraryView previousView=
NAV-PROBE drill-album: state=albumDetailView previousView=libraryView
NAV-PROBE drill-settings: state=settingsView previousView=albumDetailView
NAV-PROBE back-1: state=albumDetailView previousView=
NAV-PROBE back-2: state=libraryView previousView=
NAV-PROBE cold-fallback-a: state=queueView previousView=libraryView
NAV-PROBE cold-fallback-b: state=libraryView previousView=
NAV-PROBE cold-fallback-c: state=libraryView previousView=
NAV-PROBE back-at-root: state=libraryView previousView=
NAV-PROBE double-back-a: state=wrappedView previousView=libraryView
NAV-PROBE double-back-b: state=libraryView previousView=
NAV-PROBE double-back-c: state=libraryView previousView=
NAV-PROBE sibling-toggle: state=visualizerView previousView=libraryView
```

`sibling-toggle` is the proof for Review Focus item 4's neighbour: the queue↔visualizer toggle changes `state` without touching `previousView`, so it still reads `libraryView`.

- [x] **Step 5: Verify no regression**

Run: `qmllint qml/main.qml && cd build && ctest`
Expected: qmllint exits 0 with no output; `100% tests passed out of 7`.

- [x] **Step 6: Commit**

```bash
git add qml/main.qml src/main.cpp
git commit -m "feat(nav): a transient previous view for the footer's Back button"
```

---

### Task 2: Route every navigation site through `goView`; delete `playlistReturnView`

**Files:**
- Modify: `qml/main.qml` at the 18 sites below
- Modify: `src/main.cpp` (extend the Task 1 probe with the `playlists` and `art-early-return` cases)

**Interfaces:**
- Consumes: `coverFlow.goView(name)`, `coverFlow.goBack()` from Task 1.
- Produces: `coverFlow.openPlaylists()` unchanged in signature but now recording via `goView`; `coverFlow.playlistReturnView` **removed** — nothing may reference it after this task.

Site table. "keep direct" means the assignment stays as-is because the transition is a sibling switch, not a drill-in:

| Line | Site | Becomes |
| --- | --- | --- |
| 80 | `openTrackView()` → album detail | `coverFlow.goView("albumDetailView")` |
| 192 | `toggleQueueVisualizer()` | keep direct |
| 197 | `animateAlbumArtIntoFlow()` early return (no art / empty queue) | `coverFlow.goView("visualizerView")` |
| 212 | `animateAlbumArtIntoFlow()` animated path | `coverFlow.goView("visualizerView")` |
| 404 | window `onClosing`, Android hardware back out of settings | `coverFlow.goBack()` |
| 774 | Android header Back (playlists) | `coverFlow.goBack()` |
| 802, 804, 805 | desktop drawer actions: Library, Wrapped, Settings | `coverFlow.goView(…)` with the same target each already sets |
| 824, 836, 860 | Android drawer entries: Library, Wrapped, Settings | `coverFlow.goView(…)` likewise |
| 911 | `goToVisualizer()` | `coverFlow.goView("visualizerView")` |
| 967 | desktop toolbar Back action (playlists) | `coverFlow.goBack()` |
| 1309 | footer Back button | `coverFlow.goBack()` |
| 1456-1457 | `openPlaylists()` | body becomes `goView("playlistsView")`; delete `playlistReturnView = state` |
| 1444 | `property string playlistReturnView` | delete |
| 1858 | `VisualizerView.onClicked` → library | `coverFlow.goView("libraryView")` |
| 2101 | queue track selection toggling queue/visualizer | keep direct |
| 2553 | `SettingsView.onClosed` | `coverFlow.goBack()` |
| 2581 | album detail `ActionToolBar` Back | `coverFlow.goBack()` |

- [x] **Step 1: Extend the probe with the two new cases**

Add to the Task 1 sequence, before the exit:

| label | call |
| --- | --- |
| `playlists-a` | `goView("libraryView")`, then `QMetaObject::invokeMethod(coverFlow, "openPlaylists")` |
| `playlists-b` | `goBack()` |
| `art-early-return` | `goView("libraryView")`, then `QMetaObject::invokeMethod(win, "animateAlbumArtIntoFlow", Q_ARG(QVariant, QVariant()))` — a null source item takes the early-return branch |

- [ ] **Step 2: Run the probe; verify it fails on the removed property**

  Not run as a separate red step: the probe cases and the call-site rewrite landed in one
  commit (`e4e0d70`), and Step 4's green run is what carries the evidence.

Run: `ninja -C build quester && QUESTER_NAV_PROBE=1 <headless env> build/bin/quester --no-detach 2>&1 | grep -E "NAV-PROBE|playlistReturnView"`
Expected: a `ReferenceError`/`TypeError` naming `playlistReturnView`, or `openPlaylists` no longer recording — i.e. the new cases do not yet print the values pinned in Step 4. (Step 1's cases run against the un-refactored call sites.)

- [x] **Step 3: Apply the site table**

Rewrite each listed site. Do not touch the two "keep direct" rows. After the edits, `grep -n playlistReturnView qml/main.qml` must return nothing.

- [x] **Step 4: Run the probe; verify the pinned output**

Run: same as Step 2, `grep NAV-PROBE`.
Expected — Task 1's lines unchanged, plus:

```
NAV-PROBE playlists-a: state=playlistsView previousView=libraryView
NAV-PROBE playlists-b: state=libraryView previousView=
NAV-PROBE art-early-return: state=visualizerView previousView=libraryView
```

`art-early-return` is Review Focus item 4.

- [x] **Step 5: Verify no dangling references and no regression**

Run: `grep -rn "playlistReturnView" qml/ src/ ; qmllint qml/main.qml && cd build && ctest`
Expected: grep prints nothing; qmllint exits 0; `100% tests passed out of 7`.

- [x] **Step 6: Commit**

```bash
git add qml/main.qml src/main.cpp
git commit -m "refactor(nav): route every drill-in through coverFlow.goView"
```

---

### Task 3: Merge the footers — `visualizerControls` becomes the only footer

**Files:**
- Modify: `qml/main.qml:973-1438` (the `footer:` block)
- Modify: `src/main.cpp` (shots harness: seven states, plus `QUESTER_SHOTS_SIZE`)

**Interfaces:**
- Consumes: nothing new from Tasks 1-2 (the footer's Back still calls `goBack()` from Task 2).
- Produces: `bottomControls` containing exactly one child layout, the former `visualizerControls`; the ids `standardControls`, `progressBar`, `footerAlbumArt`, `repeatButton`, `standardRepeatToggle` no longer exist. Nothing outside the footer referenced them (verified), so no other file changes.

- [x] **Step 1: Capture the before shots, all seven states**

Extend the `QUESTER_SHOTS_DIR` block (`main.cpp:1143-1216`) so it visits all seven states in this order and saves `shot_<state>.png` for each: `libraryView` (tracks / grid / artists, as today), `queueView`, `visualizerView`, `playlistsView`, `wrappedView`, `albumDetailView`, `settingsView`. The album-detail and settings captures set only `coverFlow.state`; `selectedAlbum` may stay null, since the chrome is what is under test. Also honour `QUESTER_SHOTS_SIZE=<W>x<H>` by calling `win->setWidth()` / `win->setHeight()` before the first grab, defaulting to the QML 800×600.

Run: `QUESTER_SHOTS_DIR=/tmp/opencode/footer-before <headless env> build/bin/quester --no-detach`
Expected: seven PNGs in `/tmp/opencode/footer-before/`, and `SHOT SAVED:` for each in the log.

- [x] **Step 2: Delete `standardControls` and the state gate**

In `qml/main.qml`: delete lines 978-1207 (the `Item { id: standardControls … }` block, including its `visible:` condition, `progressBar` Slider, both `AndroidSeekToggle`s, `footerAlbumArt`, the now-playing column and the compact transport row). Then delete the `visible:` condition on the surviving `Item { id: visualizerControls }` (was 1212-1215) so it renders in every state. Rename `visualizerControls` to `playerControls` — it is no longer visualizer-specific — and drop the now-meaningless `unified` prefix from its three child ids (`unifiedProgressBar`, `unifiedRepeatToggle`, `unifiedRepeatButton`). Those ids are referenced inside the block being kept — the two `AndroidSeekToggle`s anchor to `unifiedProgressBar.verticalCenter`, the Back button and the now-playing column anchor to `unifiedProgressBar.bottom`, and `unifiedRepeatButton.mode` is read by its own `contentItem` — so update every reference in the same pass. Deleting `standardControls` first is what frees the plain `progressBar` name.

- [x] **Step 3: Apply the now-playing tap rule**

On the TapHandler in the right-hand now-playing column (was `main.qml:1430-1435`), replace the three-state `enabled:` list with `enabled: coverFlow.state !== "settingsView"` — spec call 7.

- [x] **Step 4: Rebuild and capture the after shots**

Run: `ninja -C build quester && QUESTER_SHOTS_DIR=/tmp/opencode/footer-after <headless env> build/bin/quester --no-detach`
Expected: seven PNGs, no QML errors in the log other than the pre-existing `main.qml:2468 TypeError: Cannot read property 'count' of null`.

- [x] **Step 5: Verify the four untouched states are byte-identical**

Run:
```bash
cd /tmp/opencode
for f in footer-before/*.png; do
  s=$(basename "$f")
  case "$s" in
    shot_wrappedView.png|shot_albumDetailView.png|shot_settingsView.png) continue ;;
  esac
  cmp -s "$f" "footer-after/$s" && echo "$s identical" || echo "$s CHANGED"
done
```
Expected: every line `identical`. Those states already rendered `visualizerControls`; a change here means the merge altered something it should not have. The three `case` entries are the states that migrate to it, so they are excluded — Step 6 checks them by eye instead. If the harness names its library shots by `viewMode` (`shot_tracks.png` etc.) rather than by state, that is fine: the loop takes whatever Step 1 produced.

- [x] **Step 6: Verify the three migrated states changed as intended**

Open `/tmp/opencode/footer-after/shot_wrappedView.png`, `shot_albumDetailView.png`, `shot_settingsView.png`.
Expected in each: the seek bar across the top, the transport row **centred** with the 60×60 play disc, the now-playing title/artist **right-aligned** at 16/12, a Back button at the left, and no second copy of any control. The album-detail and settings views still show their own in-view Back at this point — Task 4 removes those.

- [x] **Step 7: Verify no regression**

Run: `qmllint qml/main.qml && cd build && ctest`
Expected: qmllint exits 0; `100% tests passed out of 7`.

- [x] **Step 8: Commit**

```bash
git add qml/main.qml src/main.cpp
git commit -m "refactor(footer): one player footer for every view"
```

---

### Task 4: One Back affordance, everywhere

**Files:**
- Modify: `qml/main.qml` — footer Back (was 1300-1312), Android header Back (was 768-777), desktop toolbar Back action (was 963-968), album-detail `ActionToolBar` (was 2574-2586), `SettingsView.onClosed` (was 2553)
- Modify: `qml/SettingsView.qml` — `signal closed()` (line 14) and the Back `Button` (lines 66-71)

**Interfaces:**
- Consumes: `coverFlow.goBack()`, `coverFlow.previousView` (Tasks 1-2).
- Produces: the footer Back button is the only Back in the app. `SettingsView` no longer declares `closed()`; nothing may connect to it.

Line numbers shift after Tasks 2-3; locate each block by the content quoted here, not by number.

- [x] **Step 1: Rewrite the footer Back button**

Replace the whole `Button { … text: qsTr("Back") … }` in the footer with a flat `MIcon` button matching its neighbours, and make the tooltip name the real target:

```qml
Button {
    objectName: "footerBackButton"
    anchors.left: parent.left
    anchors.leftMargin: Qt.platform.os === "android" ? 12 : 20
    anchors.top: progressBar.bottom
    anchors.bottom: parent.bottom
    visible: coverFlow.state !== "libraryView"
    flat: true
    contentItem: MIcon {
        glyph: "arrow_back"
        breezeName: "go-previous"
        size: 26 * controlScale * fontScale
        color: themeTextColor
    }
    onClicked: coverFlow.goBack()
    ToolTip.visible: hovered
    ToolTip.text: coverFlow.previousView === "" ? qsTr("Return to library")
                                                : qsTr("Back")
}
```

`progressBar` is the seek bar's id after Task 3's rename. `icon.color` does work in Qt 6.12 (`QQuickIcon::color`), so this is a consistency change — every other footer icon is an `MIcon`, and Android gets the Material glyph.

- [x] **Step 2: Delete the three duplicate Backs and the dead signal**

- Android header `ToolButton` whose `contentItem` is `MIcon { glyph: "arrow_back"; … }` and whose `onClicked` returns to `coverFlow.playlistReturnView`'s replacement (`goBack()`) — delete the whole `ToolButton`.
- The `desktopActions` entry `Kirigami.Action { text: qsTr("Back"); icon.name: "go-previous"; visible: … coverFlow.state === "playlistsView" … }` — delete the entry.
- In `albumDetailView`'s header `RowLayout`, delete the `Kirigami.ActionToolBar { Layout.preferredWidth: 120; actions: [ Kirigami.Action { icon.name: "go-previous" … } ] }` block. Its 120 px of leading space goes with it, so the cover-art `Rectangle` becomes the row's first item — spec call 9; leave the remaining margins alone unless the result looks unbalanced in the Step 4 shot.
- In `qml/SettingsView.qml`, delete `signal closed()` and the header `Button { text: qsTr("Back"); icon.name: "go-previous"; flat: true; onClicked: root.closed() }`.
- In `qml/main.qml`, delete the `onClosed: coverFlow.goBack()` line from the `SettingsView { … }` instantiation.

- [x] **Step 3: Add the album-detail round trip to the probe**

Extend the `QUESTER_NAV_PROBE` sequence with, in order: `goView("libraryView")`; then simulate an album drill by setting `albumDetailView.selectedAlbum` to a non-null map (`QMetaObject::invokeMethod` on the `albumDetailView` item found via `findChild<QQuickItem *>("albumDetailView")` — add `objectName: "albumDetailView"` to it if it has none) and calling `goView("albumDetailView")`; then `goView("settingsView")`; then two `goBack()` calls. Print `state`, `previousView` and whether `selectedAlbum` is null after each.

- [x] **Step 4: Run the probe and verify**

Run: `ninja -C build quester && QUESTER_NAV_PROBE=1 <headless env> build/bin/quester --no-detach 2>&1 | grep NAV-PROBE`
Expected for the new case:

```
NAV-PROBE detail-a: state=albumDetailView previousView=libraryView selectedAlbum=set
NAV-PROBE detail-b: state=settingsView previousView=albumDetailView selectedAlbum=set
NAV-PROBE detail-c: state=albumDetailView previousView= selectedAlbum=set
NAV-PROBE detail-d: state=libraryView previousView= selectedAlbum=null
```

`detail-c` proves Back returns to album detail *with* its selection intact; `detail-d` proves leaving album detail clears it.

- [x] **Step 5: Capture shots at desktop and phone size and check the geometry**

Run:
```bash
QUESTER_SHOTS_DIR=/tmp/opencode/footer-final <headless env> build/bin/quester --no-detach
QUESTER_SHOTS_DIR=/tmp/opencode/footer-phone QUESTER_SHOTS_SIZE=412x892 <headless env> build/bin/quester --no-detach
```
Expected: in `footer-final/shot_albumDetailView.png` and `shot_settingsView.png`, no in-view Back button — the album-detail header starts with the 64 px cover art, and the settings header starts with its `ThemedHeading`. In `footer-phone/shot_playlistsView.png`, the footer Back sits left of the centred transport row, wholly inside the 84 px footer, and does not touch the shuffle toggle at the seek bar's left end (Review Focus item 5 — the two are on different rows: the toggle is centred on the bar, the Back is anchored below it).

- [x] **Step 6: Verify no dangling references and no regression**

Run: `grep -rn "closed\b" qml/SettingsView.qml qml/main.qml | grep -i settings ; grep -rn "ActionToolBar" qml/main.qml ; qmllint qml/main.qml qml/SettingsView.qml && cd build && ctest`
Expected: the first grep prints nothing, the second prints nothing, qmllint exits 0 for both files, `100% tests passed out of 7`.

- [x] **Step 7: Commit**

```bash
git add qml/main.qml qml/SettingsView.qml src/main.cpp
git commit -m "refactor(nav): the footer's Back is the only Back"
```

---

### Task 5: PureDarwin confirmation

**Files:**
- Modify: none (verification only)

**Interfaces:**
- Consumes: the merged footer and `goBack()` from Tasks 1-4.

- [x] **Step 1: Sync, rebuild and re-bundle in the guest**

Tar-sync `qml/` and `src/` to the guest at `/Users/user/quester`, `touch` every synced file (host mtimes are UTC-8, the guest is UTC, and ninja silently skips otherwise), rebuild, re-bundle and install per `puredarwin/README.md`.

- [x] **Step 2: Confirm the new code is in the binary**

Run: `strings -a <built quester binary> | grep -c "previousView"`
Expected: a non-zero count. `touch` alone does not prove the rebuild picked up the QML, which is compiled into the binary.

- [x] **Step 3: Verify the footer on PureDarwin**

Launch from ssh with the bare environment (`env -i HOME=/Users/user USER=user LOGNAME=user PATH=/usr/bin:/bin:/usr/sbin:/sbin`), walk library → album detail → settings → Back → Back, and confirm: the footer's transport icons and Back button contrast against `themeBackgroundColor` under `noPlatformTheme`, the album-detail and settings views have no second Back, and Back lands on album detail then library.

- [x] **Step 4: Commit any guest-side fixups**

Only if Step 3 turns up a problem. Otherwise this task produces no commit — record the result in `puredarwin/README.md`'s run notes if the project keeps them.
