# Android Settings Page Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Make Settings reachable on Android as an in-app card page, without ever opening a second top-level window, and share the settings controls with the existing desktop window.

**Architecture:** Extract each settings tab's content into a flat `Settings*Section.qml` component. `SettingsWindow.qml` keeps its 4 tabs and Cancel/Apply/OK footer, hosting the shared sections. A new `SettingsPage.qml` hosts the same sections in `Kirigami.Card`s inside a `Kirigami.ScrollablePage`, pushed on `pageStack` from the drawer on Android.

**Tech Stack:** Qt 6 / QML / Kirigami 6, CMake, KDE Craft `android-clang-arm64` (Qt 6.11), Android 13 device `RFCR71H3Y4V`.

**Spec:** `docs/superpowers/specs/2026-12-08-android-settings-page-design.md`

**Testing note:** the repo has C++ tests only; there is no QML test harness. QML work is verified by (a) the CMake build, which runs `qmlcachegen` over every QML file, (b) a desktop **offscreen** smoke run that instantiates the main window and the full (hidden) `SettingsWindow` — every extracted section is created and its bindings evaluated, (c) on-device screenshots + logcat for the Android page itself.

## Global Constraints

- **Never show `SettingsWindow` on Android.** It is a top-level `Window`; showing it aborts the process with `Failed to acquire deadlock protector for QAndroidPlatformOpenGLWindow::eglSurface()`.
- Every new QML file must be added to the `QML_FILES` list of `qt_add_qml_module(quester ...)` in `CMakeLists.txt`, or it will not exist at runtime.
- Desktop behavior is unchanged: 4 tabs (General, Visualizer, Shuffle, Jellyfin), Cancel restores the values captured on open, Apply/OK store them.
- Android settings has no Cancel/Apply/OK footer; all controls apply immediately (they already do), so leaving the page keeps changes.
- Section components are flat files in `qml/`, root type `Kirigami.FormLayout`; hosts supply headings/cards.
- All user-visible strings use `qsTr()`.
- Android builds run inside the KDE Craft container; APKs are signed with `/home/lucy/craft-kde-android/tmp/key.keystore`, password `123456`.

## Review Focus

- **Android system back** while the settings page is open: must pop to the library, not exit the app.
- **Opening Settings twice** (drawer → Settings, back, drawer → Settings): one page each time, no duplicate push.
- **No secondary window on Android**: no code path calls `settingsWindow.show()` there.
- **Visualizer bindings**: the section must use the explicitly passed settings object, not the implicit `visualizerView` id.
- **Desktop Cancel** after extraction: visualizer/shuffle values still revert to their pre-open values.

---

### Task 1: General tab sections (Library, ListenBrainz, Last.fm)

**Files:**
- Create: `qml/SettingsLibrarySection.qml`
- Create: `qml/SettingsListenBrainzSection.qml`
- Create: `qml/SettingsLastfmSection.qml`
- Modify: `qml/SettingsWindow.qml:125-290` (General tab) and `:13-18` (root properties)
- Modify: `CMakeLists.txt` (`QML_FILES` list, around line 290)

**Interfaces:**
- Consumes: context properties `libraryScanner`, `defaultMusicDir`; module singleton `StatisticsManager`; `Settings` (QtCore).
- Produces: QML types `SettingsLibrarySection`, `SettingsListenBrainzSection`, `SettingsLastfmSection`. Each root is a `Kirigami.FormLayout` with no heading. ListenBrainz exposes `property string status`; Last.fm exposes `property string authToken` and `property string status`. No other public API.

- [ ] **Step 1: Create `SettingsLibrarySection.qml`**

```qml
import QtCore
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

Kirigami.FormLayout {
    id: root

    Settings { id: settings }

    // QSettings may return a single string when only one directory is stored
    property var watchDirs: {
        var d = settings.value("library/watchDirectories")
        if (!d)
            d = []
        else if (!Array.isArray(d))
            d = [d]
        if (d.length === 0)
            d = [defaultMusicDir]
        return d
    }

    Label {
        Kirigami.FormData.label: qsTr("Music folders:")
        text: root.watchDirs.join("; ")
        wrapMode: Text.Wrap
        Layout.fillWidth: true
    }

    Button {
        Kirigami.FormData.label: " "
        text: qsTr("Rescan Library")
        onClicked: libraryScanner.rescanAll()
    }
}
```

- [ ] **Step 2: Create `SettingsListenBrainzSection.qml`**

Root `Kirigami.FormLayout { id: root; property string status: "" }`. Move the ListenBrainz controls verbatim from `SettingsWindow.qml` (status label, external-settings button, `listenbrainzTokenField`, connect/disconnect buttons, status label, `Connections`). Imports: `QtQuick`, `QtQuick.Controls`, `QtQuick.Layouts`, `net.helltop.quester 1.0`, `org.kde.kirigami as Kirigami`. Replace both `settingsWindow.listenBrainzStatus` assignments inside the `Connections` block with `root.status`. Keep the `Button` visibility logic (`StatisticsManager.credentialsValid`) unchanged.

- [ ] **Step 3: Create `SettingsLastfmSection.qml`**

Root `Kirigami.FormLayout { id: root; property string authToken: ""; property string status: "" }`. Move the Last.fm controls verbatim from `SettingsWindow.qml` (authenticate/complete button, status label, deauthenticate button, `Connections`). Imports as in Step 2. Replace `settingsWindow.lastfmAuthToken` with `root.authToken` and `settingsWindow.lastfmAuthStatus` with `root.status` everywhere in the moved block.

- [ ] **Step 4: Refactor the General tab in `SettingsWindow.qml`**

Replace the General tab's `Kirigami.FormLayout` (currently lines 126–290) with:

```qml
ScrollView {
    Layout.fillWidth: true
    Layout.fillHeight: true
    clip: true

    ColumnLayout {
        width: parent.width

        Kirigami.Heading {
            level: 4
            text: qsTr("Library Settings")
        }
        SettingsLibrarySection { Layout.fillWidth: true }

        Kirigami.Separator { Layout.fillWidth: true }

        Kirigami.Heading {
            level: 4
            text: qsTr("ListenBrainz Settings")
        }
        SettingsListenBrainzSection { Layout.fillWidth: true }

        Kirigami.Separator { Layout.fillWidth: true }

        Kirigami.Heading {
            level: 4
            text: qsTr("Last.fm Authentication")
        }
        SettingsLastfmSection { Layout.fillWidth: true }
    }
}
```

Remove `property string lastfmAuthToken`, `property string lastfmAuthStatus`, and `property string listenBrainzStatus` from the `SettingsWindow` root (they now live in the sections). Leave `lastSyncError` in place until Task 4.

- [ ] **Step 5: Register the three files in CMake**

Add to the `QML_FILES` list of `qt_add_qml_module(quester ...)`:

```cmake
        qml/SettingsLibrarySection.qml
        qml/SettingsListenBrainzSection.qml
        qml/SettingsLastfmSection.qml
```

- [ ] **Step 6: Build the desktop app**

Run: `cmake --build build -j$(nproc)`
Expected: exit 0. A QML syntax error fails `qmlcachegen` here.

- [ ] **Step 7: Desktop offscreen smoke test**

```bash
QUESTER_INSTANCE_SUFFIX=smoke QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software \
  timeout 8 ./build/bin/quester --no-detach > /tmp/opencode/settings-smoke.log 2>&1
echo "exit=$?"
```

Expected: `exit=124` (still running when timeout fired). Then:

```bash
grep -aE "is not a type|Cannot assign|ReferenceError|TypeError|FATAL" /tmp/opencode/settings-smoke.log
grep -a "Library database initialized" /tmp/opencode/settings-smoke.log
```

Expected: first grep prints nothing; second prints the initialization line.

- [ ] **Step 8: Commit**

```bash
git add qml/SettingsLibrarySection.qml qml/SettingsListenBrainzSection.qml qml/SettingsLastfmSection.qml qml/SettingsWindow.qml CMakeLists.txt
git commit -m "refactor(settings): extract General tab sections"
```

---

### Task 2: Visualizer section

**Files:**
- Create: `qml/SettingsVisualizerSection.qml`
- Modify: `qml/SettingsWindow.qml` (Visualizer tab, root property `transitionSettings`, `storeInitialValues`/`restoreInitialValues`)
- Modify: `qml/main.qml:357-360` (`SettingsWindow` instantiation property)
- Modify: `CMakeLists.txt` (`QML_FILES`)

**Interfaces:**
- Consumes: context property `AudioVisualizer`, `debugBuild`; the passed settings object.
- Produces: QML type `SettingsVisualizerSection` with `property var visualizerSettings: null`, covering mode, style, bar size, bar gap, bar opacity, color preset selection, and the debug animation overrides.

- [ ] **Step 1: Create `SettingsVisualizerSection.qml`**

Root `Kirigami.FormLayout { id: root; property var visualizerSettings: null }`. Move the Visualizer tab contents from `SettingsWindow.qml` (preset `ComboBox` using `AudioVisualizer`, appearance/style combos, bar size/gap spin boxes, opacity slider, debug overrides). Replace every `visualizerView.settings.` access with `root.visualizerSettings.`. Keep `debugBuild` visibility logic and the preset bindings (`AudioVisualizer.presetNames`, `AudioVisualizer.currentPreset`) unchanged. Imports: `QtQuick`, `QtQuick.Controls`, `QtQuick.Layouts`, `org.kde.kirigami as Kirigami`. Do **not** import or reference `visualizerView`.

- [ ] **Step 2: Rename the host property and update its users**

In `SettingsWindow.qml`: rename `property var transitionSettings: null` to `property var visualizerSettings: null`; replace `transitionSettings` with `visualizerSettings` in `storeInitialValues()` and `restoreInitialValues()`.

In `main.qml`, the `SettingsWindow` instance becomes:

```qml
    SettingsWindow {
        id: settingsWindow
        visualizerSettings: visualizerView.settings
    }
```

- [ ] **Step 3: Replace the Visualizer tab**

Replace the tab's `ScrollView`/`FormLayout` with:

```qml
ScrollView {
    Layout.fillWidth: true
    Layout.fillHeight: true
    clip: true

    SettingsVisualizerSection {
        width: parent.width
        visualizerSettings: settingsWindow.visualizerSettings
    }
}
```

- [ ] **Step 4: Register in CMake**

Add `qml/SettingsVisualizerSection.qml` to `QML_FILES`.

- [ ] **Step 5: Build + smoke**

Repeat Task 1 Steps 6–7.
Expected: build exit 0; smoke exit 124; no QML error lines. Note the hidden `SettingsWindow` instantiates this section at startup, so a null/missing settings object or a stray `visualizerView` reference surfaces here.

- [ ] **Step 6: Commit**

```bash
git add qml/SettingsVisualizerSection.qml qml/SettingsWindow.qml qml/main.qml CMakeLists.txt
git commit -m "refactor(settings): extract Visualizer tab section"
```

---

### Task 3: Shuffle and Queue sections

**Files:**
- Create: `qml/SettingsShuffleSection.qml`
- Create: `qml/SettingsQueueSection.qml`
- Modify: `qml/SettingsWindow.qml` (Shuffle tab)
- Modify: `CMakeLists.txt` (`QML_FILES`)

**Interfaces:**
- Consumes: module singleton `QueueManager`.
- Produces: QML types `SettingsShuffleSection` and `SettingsQueueSection`, both root `Kirigami.FormLayout` with no public properties.

- [ ] **Step 1: Create `SettingsShuffleSection.qml`**

Move the "Musical Shuffle" content from `SettingsWindow.qml`: algorithm `ComboBox` (`QueueManager.shuffleAlgorithm`, `setShuffleAlgorithm`), description label, album-run-limit `SpinBox` + explanatory label (both visible only for algorithm 2), GIST scan button/progress/description. Imports: `QtQuick`, `QtQuick.Controls`, `QtQuick.Layouts`, `net.helltop.quester 1.0`, `org.kde.kirigami as Kirigami`. Do not include the Queue heading or Clear Queue controls.

- [ ] **Step 2: Create `SettingsQueueSection.qml`**

Move the "Queue" content: Clear Queue button (`QueueManager.clearQueue()`, enabled when `QueueManager.count > 0`) and its explanatory label. Same imports minus Kirigami if not needed.

- [ ] **Step 3: Replace the Shuffle tab**

```qml
ScrollView {
    Layout.fillWidth: true
    Layout.fillHeight: true
    clip: true

    ColumnLayout {
        width: parent.width

        SettingsShuffleSection { Layout.fillWidth: true }

        Kirigami.Separator { Layout.fillWidth: true }

        Kirigami.Heading {
            level: 4
            text: qsTr("Queue")
        }
        SettingsQueueSection { Layout.fillWidth: true }
    }
}
```

- [ ] **Step 4: Register in CMake**

Add both files to `QML_FILES`.

- [ ] **Step 5: Build + smoke**

Repeat Task 1 Steps 6–7; expect the same results.

- [ ] **Step 6: Commit**

```bash
git add qml/SettingsShuffleSection.qml qml/SettingsQueueSection.qml qml/SettingsWindow.qml CMakeLists.txt
git commit -m "refactor(settings): extract Shuffle and Queue tab sections"
```

---

### Task 4: Jellyfin section

**Files:**
- Create: `qml/SettingsJellyfinSection.qml`
- Modify: `qml/SettingsWindow.qml` (Jellyfin tab, `lastSyncError` root property)
- Modify: `CMakeLists.txt` (`QML_FILES`)

**Interfaces:**
- Consumes: module singleton `JellyfinClient`.
- Produces: QML type `SettingsJellyfinSection` with `property string lastSyncError: ""`, owning the sync-error `Connections`.

- [ ] **Step 1: Create `SettingsJellyfinSection.qml`**

Root `Kirigami.FormLayout { id: root; property string lastSyncError: "" }`. Move the Jellyfin tab content verbatim: connection status label, server/username/password fields, Connect/Disconnect + Sync Now row, syncing label, `Connections` on `JellyfinClient.onSyncFinished`, error label, separator and disconnect explanation. Replace `settingsWindow.lastSyncError` with `root.lastSyncError`. Imports: `QtQuick`, `QtQuick.Controls`, `QtQuick.Layouts`, `net.helltop.quester 1.0`, `org.kde.kirigami as Kirigami`.

- [ ] **Step 2: Replace the Jellyfin tab and drop the root property**

```qml
ScrollView {
    Layout.fillWidth: true
    Layout.fillHeight: true
    clip: true

    SettingsJellyfinSection { width: parent.width }
}
```

Remove `property string lastSyncError: ""` from the `SettingsWindow` root.

- [ ] **Step 3: Register in CMake**

Add `qml/SettingsJellyfinSection.qml` to `QML_FILES`.

- [ ] **Step 4: Build + smoke**

Repeat Task 1 Steps 6–7; expect the same results.

- [ ] **Step 5: Commit**

```bash
git add qml/SettingsJellyfinSection.qml qml/SettingsWindow.qml CMakeLists.txt
git commit -m "refactor(settings): extract Jellyfin tab section"
```

---

### Task 5: Settings as a coverFlow state (revised design)

> Supersedes the pageStack Tasks 5–6. The user rejected the pushed page: it
> renders outside the app's view model (second column on desktop, invisible on
> Android). Settings now follows the `albumDetailView` pattern.

**Files:**
- Create: `qml/SettingsView.qml`
- Modify: `qml/main.qml` (coverFlow overlay + `settingsView` state, drawer action, `onClosing`, `startView` mapping)
- Modify: `CMakeLists.txt` (`QML_FILES`)
- Delete: `qml/SettingsWindow.qml`, `qml/SettingsPage.qml`
- Modify: `src/main.cpp` (`--view` documented values)

**Interfaces:**
- Consumes: all `Settings*Section` types, `visualizerView.settings`.
- Produces: `SettingsView` (root `Item`, `property var visualizerSettings`, signal `closed()`); `coverFlow.state === "settingsView"`; `--view settings`.

- [x] **Step 1: Create `SettingsView.qml`** — header (Back + "Settings" heading), ScrollView with the seven cards, `closed()` on Back.
- [x] **Step 2: Wire the state machine** — overlay `SettingsView { id: settingsView; anchors.fill: parent; z: 2; visible: false; visualizerSettings: visualizerView.settings; onClosed: coverFlow.state = "libraryView" }`; add `settingsView` state hiding all other overlays; drawer action sets the state; `startView === "settings"` mapping.
- [x] **Step 3: Android back** — `onClosing`: if `Qt.platform.os === "android" && coverFlow.state === "settingsView"` then `close.accepted = false; coverFlow.state = "libraryView"`.
- [x] **Step 4: Delete the window/page** — remove `SettingsWindow.qml`, `SettingsPage.qml`, `openSettings()`, `settingsPageComponent`, and the `SettingsWindow` instance; update `QML_FILES`.
- [x] **Step 5: Build + offscreen smoke** — `cmake --build build -j$(nproc)`; run the binary copy with `--view settings` offscreen; expect exit 124, no QML errors, DB init line present. (A copy is needed when a desktop instance is running: `cp build/bin/quester /tmp/opencode/quester-smoke`.)
- [x] **Step 6: Commit** — `refactor(settings): make Settings a coverFlow state`.

---

### Task 6: Android build and on-device verification

**Files:** none expected; fix and commit any issues found.

- [ ] **Step 1: Build the APK in the Craft container**

```bash
docker run --rm \
  -v /home/lucy/craft-kde-android:/home/user/CraftRoot \
  -v /home/lucy/Projects/git/quester:/home/user/quester \
  invent-registry.kde.org/sysadmin/ci-images/android-qt611 bash -c '
    source ~/CraftRoot/craft/craftenv.sh
    cd ~/CraftRoot/build/kde/applications/quester/work/build
    ninja && ninja install || exit 10
  '
```

- [ ] **Step 2: Sign and install**

```bash
cd ~/craft-kde-android/tmp
/opt/android-sdk/build-tools/36.0.0/zipalign -p -f 4 \
  /home/lucy/craft-kde-android/build/kde/applications/quester/work/build/android-build/build/outputs/apk/release/android-build-release-unsigned.apk \
  quester-v1.0.0-android-arm64.apk
/opt/android-sdk/build-tools/36.0.0/apksigner sign --ks key.keystore --ks-pass pass:123456 quester-v1.0.0-android-arm64.apk
/opt/android-sdk/platform-tools/adb install -r quester-v1.0.0-android-arm64.apk
```

- [ ] **Step 3: Launch and open Settings from the drawer**

```bash
ADB=/opt/android-sdk/platform-tools/adb
$ADB shell am force-stop org.qtproject.example.quester
$ADB logcat -c
$ADB shell am start -n org.qtproject.example.quester/org.qtproject.qt.android.bindings.QtActivity
sleep 10
$ADB shell input tap 24 120     # hamburger
sleep 1
$ADB shell input tap 105 614    # Settings row
sleep 3
$ADB exec-out screencap -p > /tmp/opencode/android-settings-view.png
$ADB shell pidof org.qtproject.example.quester
```

Expected: process alive; screenshot shows the **Settings** heading with cards
over the window; no library column beside it.

- [ ] **Step 4: Check logcat for the old failure**

```bash
$ADB logcat -d -s quester:V | grep -aE "FATAL|eglSurface|main\(\) returned"
```

Expected: no matches.

- [ ] **Step 5: Back navigation**

```bash
$ADB shell input keyevent 4
sleep 2
$ADB shell pidof org.qtproject.example.quester
```

Expected: library visible, app alive. Reopen Settings and repeat.

- [ ] **Step 6: Scroll to Jellyfin**

```bash
$ADB shell input swipe 360 1200 360 400 300
sleep 1
$ADB exec-out screencap -p > /tmp/opencode/android-settings-jellyfin.png
```

- [ ] **Step 7: Desktop manual check (user-assisted)** — open Settings from the
  drawer; confirm cards render, scroll, and controls take effect.

- [ ] **Step 8: Commit any fixes.**

---

## Self-Review (revised)

- Spec coverage: state-machine integration (Task 5), section sharing (Tasks 1–4), device proof (Task 6).
- Review focus: Android back (Task 5 Step 3, Task 6 Step 5), no second window on Android, visualizer object (passed explicitly), desktop mouse use (Task 6 Step 7).
