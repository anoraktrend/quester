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

### Task 5: `SettingsPage` (mobile card layout)

**Files:**
- Create: `qml/SettingsPage.qml`
- Modify: `CMakeLists.txt` (`QML_FILES`)

**Interfaces:**
- Consumes: all `Settings*Section` types from Tasks 1–4; `Kirigami.Units`, `Kirigami.Card`.
- Produces: QML type `SettingsPage` (root `Kirigami.ScrollablePage`) with `property var visualizerSettings: null`.

- [ ] **Step 1: Create `SettingsPage.qml`**

```qml
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

Kirigami.ScrollablePage {
    id: root

    title: qsTr("Settings")
    property var visualizerSettings: null

    Item {
        width: parent.width
        height: content.implicitHeight + 2 * Kirigami.Units.largeSpacing

        ColumnLayout {
            id: content
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: Kirigami.Units.largeSpacing
            spacing: Kirigami.Units.largeSpacing
        }
    }
}
```

Add one `Kirigami.Card` per section inside `content`, in this order, each `Layout.fillWidth: true` with `contentItem: ColumnLayout` containing a `Kirigami.Heading { level: 3 }` and the section:

| Card title | Section |
|---|---|
| Library | `SettingsLibrarySection` |
| ListenBrainz | `SettingsListenBrainzSection` |
| Last.fm | `SettingsLastfmSection` |
| Visualizer | `SettingsVisualizerSection { visualizerSettings: root.visualizerSettings }` |
| Shuffle | `SettingsShuffleSection` |
| Queue | `SettingsQueueSection` |
| Jellyfin | `SettingsJellyfinSection` |

Each section gets `Layout.fillWidth: true`. Follow the `Kirigami.Card` usage already proven in `qml/WrappedView.qml` (plain `contentItem`, no header API).

- [ ] **Step 2: Register in CMake**

Add `qml/SettingsPage.qml` to `QML_FILES`.

- [ ] **Step 3: Build + smoke**

Repeat Task 1 Steps 6–7. `main.qml` does not reference `SettingsPage` yet, so this only proves the file compiles and the module registers it.

- [ ] **Step 4: Commit**

```bash
git add qml/SettingsPage.qml CMakeLists.txt
git commit -m "feat(settings): add mobile card-based settings page"
```

---

### Task 6: Android entry point and back handling

**Files:**
- Modify: `qml/main.qml` (drawer action around line 573, window root, `SettingsWindow` instance)

**Interfaces:**
- Consumes: `SettingsPage` from Task 5; existing `settingsWindow`, `pageStack`, `visualizerView.settings`.
- Produces: `window.openSettings()`, `settingsPageComponent`, and Android back-pop behavior.

- [ ] **Step 1: Add the shared open function, component, and back handler**

At the root of the `Kirigami.ApplicationWindow` in `main.qml`:

```qml
    function openSettings() {
        if (Qt.platform.os === "android") {
            if (pageStack.depth === 1)
                pageStack.push(settingsPageComponent)
        } else {
            settingsWindow.show()
        }
    }

    Component {
        id: settingsPageComponent
        SettingsPage { visualizerSettings: visualizerView.settings }
    }

    onClosing: function(close) {
        if (Qt.platform.os === "android" && pageStack.depth > 1) {
            close.accepted = false
            pageStack.pop()
        }
    }
```

- [ ] **Step 2: Route the drawer action through it**

Change the Settings drawer action to:

```qml
            Kirigami.Action { icon.name: "configure"; text: qsTr("Settings"); onTriggered: window.openSettings() }
```

- [ ] **Step 3: Verify no Android path shows the window**

Run: `grep -n "settingsWindow.show" qml/main.qml`
Expected: exactly one occurrence, inside the `else` branch of `openSettings()`.

- [ ] **Step 4: Build + smoke**

Repeat Task 1 Steps 6–7. The hidden `SettingsWindow` still instantiates (`visualizerSettings` binding), so the desktop path stays covered; the `Component` holding `SettingsPage` must also resolve its type.

- [ ] **Step 5: Commit**

```bash
git add qml/main.qml
git commit -m "feat(android): open Settings as an in-app page"
```

---

### Task 7: Android build and on-device verification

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

Expected: exit 0, APK regenerated at `.../android-build/build/outputs/apk/release/android-build-release-unsigned.apk`.

- [ ] **Step 2: Sign and install**

```bash
cd ~/craft-kde-android/tmp
/opt/android-sdk/build-tools/36.0.0/zipalign -p -f 4 \
  /home/lucy/craft-kde-android/build/kde/applications/quester/work/build/android-build/build/outputs/apk/release/android-build-release-unsigned.apk \
  quester-v1.0.0-android-arm64.apk
/opt/android-sdk/build-tools/36.0.0/apksigner sign --ks key.keystore --ks-pass pass:123456 quester-v1.0.0-android-arm64.apk
/opt/android-sdk/platform-tools/adb install -r quester-v1.0.0-android-arm64.apk
```

- [ ] **Step 3: Launch and open Settings**

```bash
ADB=/opt/android-sdk/platform-tools/adb
$ADB logcat -c
$ADB shell am start -n org.qtproject.example.quester/org.qtproject.qt.android.bindings.QtActivity
sleep 10
$ADB shell input tap 40 115      # open drawer
sleep 1
$ADB shell input tap 150 660     # tap Settings
sleep 3
$ADB exec-out screencap -p > /tmp/opencode/android-settings-page.png
$ADB shell pidof org.qtproject.example.quester
```

Expected: process still alive; screenshot shows a **Settings** header with card sections (Library, ListenBrainz, …).

- [ ] **Step 4: Check logcat for the old failure**

```bash
$ADB logcat -d -s quester:V | grep -aE "FATAL|eglSurface|main\(\) returned"
```

Expected: no matches.

- [ ] **Step 5: Verify back navigation and repeat-open**

```bash
$ADB shell input keyevent 4     # system back
sleep 2
$ADB exec-out screencap -p > /tmp/opencode/android-back-to-library.png
$ADB shell pidof org.qtproject.example.quester
```

Expected: library view visible, app alive. Then open the drawer and Settings again; one page opens, no crash, and back returns again.

- [ ] **Step 6: Scroll and inspect the Jellyfin card**

```bash
$ADB shell input swipe 360 1200 360 400 300
sleep 1
$ADB exec-out screencap -p > /tmp/opencode/android-settings-jellyfin.png
```

Expected: card list scrolled; Jellyfin fields/buttons visible and tappable.

- [ ] **Step 7: Desktop manual check (user-assisted)**

Run `./build/bin/quester` (the user's already-running instance can be used for this) and open Settings from the drawer. Confirm all four tabs render, scroll, and Cancel restores a changed Visualizer preset and shuffle algorithm. This validates the desktop refactor; record any regression and fix it before closing the task.

- [ ] **Step 8: Commit any fixes**

If Steps 3–7 required changes:

```bash
git add -A
git commit -m "fix(android): <what the on-device run exposed>"
```

---

## Self-Review

- Spec coverage: crash-safe page (Tasks 5–6), seven cards (Task 5), shared sections (Tasks 1–4), desktop unchanged behavior (Tasks 1–4), back handling (Task 6), device proof (Task 7).
- Review Focus tests: back (Task 6 Step 1, Task 7 Step 5), double-open (Task 6 depth guard, Task 7 Step 5), no Android window (Task 6 Step 3, Task 7 Step 4), visualizer object (Task 2 Step 1 + startup smoke), desktop Cancel (Task 2 Step 2, Task 7 Step 7).
- Types/names consistent: `Settings*Section`, `visualizerSettings`, `lastSyncError`, `openSettings`, `settingsPageComponent`.
