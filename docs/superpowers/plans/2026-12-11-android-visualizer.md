# Android Audio Visualizer Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Make the existing Quester visualizer react to the audio Quester plays on Android, using Android's `Visualizer` effect on the output mix (session 0), without changing desktop behavior.

**Architecture:** A small Java effect (`QuesterVisualizer`) requests `RECORD_AUDIO`, captures the system 8-bit FFT at ~20 Hz, and calls a JNI native method. An Android-only `AudioInput` copies each FFT frame onto the Qt thread and emits `fftReady`. `AudioVisualizer` maps the FFT's log-spaced bins to its existing bar values (bass in the centre, highs at the edges), then feeds them through the *same* AGC → height → monstercat → smoothing tail that the desktop PCM path uses. QML stops capture when the app backgrounds and makes the System preset follow `SystemTheme` wallpaper colors.

**Tech Stack:** Qt 6.11 / QML / C++17, Android SDK 36 (minSdk from Qt), Java, JNI (`QJniObject` / `QJniEnvironment`), KDE Craft `android-clang-arm64`, Samsung A32 `RFCR71H3Y4V` running Android 13 (SDK 33).

**Spec:** `docs/superpowers/specs/2026-12-11-android-visualizer-design.md`

**Testing note:** There is no QML test harness and no Android unit-test runner in this repo. The FFT decode/mapping is pure C++ and gets a normal QtTest suite. The JNI bridge is verified on the device with logcat and the visible bars. QML is verified by the build (`qmlcachegen`) plus a desktop offscreen run.

## Global Constraints

- **Desktop and macOS behavior must not change.** Android-only code is guarded by `Q_OS_ANDROID`; the shared bar-shaping refactor must preserve the desktop output exactly.
- `RECORD_AUDIO` and `MODIFY_AUDIO_SETTINGS` are already declared in `android/AndroidManifest.xml`. Do not add permissions.
- The `Visualizer` effect must be released in `stop()`; capture must not run while the visualizer is hidden or the app is backgrounded.
- Never log captured audio, only peak magnitudes and frame counts.
- The latest Android release is 17, but **13 is the newest version available for testing here**. Keep to public APIs and degrade to empty bars if capture fails.
- Android builds run in the KDE Craft container from `/home/lucy/craft-kde-android`; the APK is signed with `/home/lucy/craft-kde-android/tmp/key.keystore` (password `123456`).
- Every new QML file must be added to `QML_FILES` in `CMakeLists.txt`. (This plan adds no new QML files.)
- All user-visible strings in QML use `qsTr()`.

## Review Focus

- **Probe gate:** if session 0 returns only zeros on the A32, stop after Task 1 and re-plan with the decoder approach. Do not build Task 2+ on a dead capture path.
- **Centering:** low frequencies must land in the middle and highs at both edges, matching the desktop bar layout.
- **Lifecycle:** backgrounding the app, the permission dialog, and screen-off must all stop capture; returning to a visible visualizer must restart it once (no duplicate effects, no leaks).
- **Desktop:** the shared shaping refactor changes no numbers; `ctest` stays green and the desktop visualizer still moves.
- **JNI safety:** every Java call is exception-checked; no `FindClass`/`RegisterNatives` failure may crash the app.

---

### Task 0: Record the design and plan

**Files:**
- Already created: `docs/superpowers/specs/2026-12-11-android-visualizer-design.md`
- Create: `docs/superpowers/plans/2026-12-11-android-visualizer.md`

- [ ] **Step 1: Commit the documents**

```bash
cd /home/lucy/Projects/git/quester
git add docs/superpowers/specs/2026-12-11-android-visualizer-design.md \
        docs/superpowers/plans/2026-12-11-android-visualizer.md
git commit -m "docs: design the Android audio visualizer"
```

---

### Task 1: Probe the output-mix FFT (go/no-go)

**Files:**
- Create: `android/src/org/qtproject/example/quester/QuesterVisualizer.java`
- Modify: `android/src/org/qtproject/example/quester/QuesterActivity.java`
- Create: `src/audiovisualizer_android.cpp`
- Modify: `src/audiovisualizer.h`
- Modify: `src/audiovisualizer.cpp`
- Modify: `CMakeLists.txt`

**Interfaces:**
- Java `QuesterVisualizer.start(Activity): boolean`, `stop(): void`, `onPermissionResult(int, int[]): void`, `private static native void nativeFft(byte[], int)`.
- C++ `AndroidVisualizerInput : AudioInput` with `start()` / `stop()`.
- `AudioInput` gains `void fftReady(const QByteArray &fft, int sampleRate)`.
- `AudioVisualizer` gains `void onFftReady(const QByteArray &fft, int sampleRate)` (probe logging only in this task).

- [ ] **Step 1: Create the Java effect**

Create `android/src/org/qtproject/example/quester/QuesterVisualizer.java`:

```java
package org.qtproject.example.quester;

import android.Manifest;
import android.app.Activity;
import android.content.pm.PackageManager;
import android.media.audiofx.Visualizer;
import android.util.Log;

import java.lang.ref.WeakReference;

/**
 * Output-mix FFT capture for the Quester visualizer.
 *
 * Session 0 is Android's output mix, so this follows whatever Quester is
 * playing (local files and Jellyfin alike). The effect is a legacy but public
 * API; it requires RECORD_AUDIO, and session 0 additionally requires
 * MODIFY_AUDIO_SETTINGS. Both are declared in the manifest.
 *
 * The listener runs on an audio-effect thread and calls the native method;
 * the C++ side copies the frame and hops to the Qt thread. Everything is
 * wrapped so an OEM or a future Android release cannot crash the app: on
 * failure the visualizer simply stays empty.
 */
public final class QuesterVisualizer {
    private static final String TAG = "QuesterViz";
    private static final int PERMISSION_REQUEST = 4101;

    private static Visualizer sVisualizer;
    private static WeakReference<Activity> sActivity = new WeakReference<>(null);
    // True while the Qt side wants capture. Cleared by stop() so a pending
    // permission result cannot start an effect nobody is listening to.
    private static boolean sRequested;

    private QuesterVisualizer() {}

    public static boolean start(Activity activity) {
        sActivity = new WeakReference<>(activity);
        sRequested = true;

        if (activity.checkSelfPermission(Manifest.permission.RECORD_AUDIO)
                != PackageManager.PERMISSION_GRANTED) {
            activity.requestPermissions(
                    new String[] { Manifest.permission.RECORD_AUDIO }, PERMISSION_REQUEST);
            Log.i(TAG, "waiting for RECORD_AUDIO");
            return false;
        }
        if (sVisualizer != null)
            return true;

        try {
            final Visualizer visualizer = new Visualizer(0);
            final int[] range = Visualizer.getCaptureSizeRange();
            int size = Math.min(range[1], 1024);
            if (size < range[0])
                size = range[0];
            visualizer.setCaptureSize(size);
            visualizer.setDataCaptureListener(new Visualizer.OnDataCaptureListener() {
                @Override
                public void onWaveFormDataCapture(Visualizer vis, byte[] waveform, int rate) {
                    // FFT only.
                }

                @Override
                public void onFftDataCapture(Visualizer vis, byte[] fft, int rate) {
                    nativeFft(fft, rate);
                }
            }, Visualizer.getMaxCaptureRate(), false, true);
            if (visualizer.setEnabled(true) != Visualizer.SUCCESS) {
                visualizer.release();
                Log.e(TAG, "setEnabled(true) failed");
                return false;
            }
            sVisualizer = visualizer;
            Log.i(TAG, "started captureSize=" + visualizer.getCaptureSize()
                    + " samplingRate=" + visualizer.getSamplingRate());
            return true;
        } catch (Throwable t) {
            Log.e(TAG, "start failed", t);
            return false;
        }
    }

    public static void stop() {
        sRequested = false;
        final Visualizer visualizer = sVisualizer;
        sVisualizer = null;
        if (visualizer == null)
            return;
        try {
            visualizer.setEnabled(false);
        } catch (Throwable t) {
            Log.w(TAG, "setEnabled(false) failed", t);
        }
        try {
            visualizer.release();
        } catch (Throwable t) {
            Log.w(TAG, "release failed", t);
        }
        Log.i(TAG, "stopped");
    }

    public static void onPermissionResult(int requestCode, int[] grantResults) {
        if (requestCode != PERMISSION_REQUEST || !sRequested)
            return;
        if (grantResults.length == 0
                || grantResults[0] != PackageManager.PERMISSION_GRANTED)
            return;
        final Activity activity = sActivity.get();
        if (activity != null)
            start(activity);
    }

    private static native void nativeFft(byte[] fft, int samplingRate);
}
```

- [ ] **Step 2: Forward the permission result from the activity**

Add to `android/src/org/qtproject/example/quester/QuesterActivity.java`, after the static initializer and before the closing brace:

```java
    @Override
    public void onRequestPermissionsResult(int requestCode, String[] permissions,
                                           int[] grantResults) {
        super.onRequestPermissionsResult(requestCode, permissions, grantResults);
        QuesterVisualizer.onPermissionResult(requestCode, grantResults);
    }
```

- [ ] **Step 3: Declare the signal and the Android input**

In `src/audiovisualizer.h`:

1. Add to `AudioInput`'s `signals:` block:

```cpp
    // Android output-mix FFT frame: capture-size bytes, and the sampling
    // rate reported by android.media.audiofx.Visualizer.
    void fftReady(const QByteArray &fft, int sampleRate);
```

2. Add after the `FifoInput` class and before `#ifdef __APPLE__`:

```cpp
#ifdef Q_OS_ANDROID
class AndroidVisualizerInput : public AudioInput
{
    Q_OBJECT
public:
    explicit AndroidVisualizerInput(QObject *parent = nullptr);
    ~AndroidVisualizerInput() override;
    AndroidVisualizerInput(const AndroidVisualizerInput &) = delete;
    auto operator=(const AndroidVisualizerInput &) -> AndroidVisualizerInput & = delete;
    AndroidVisualizerInput(AndroidVisualizerInput &&) = delete;
    auto operator=(AndroidVisualizerInput &&) -> AndroidVisualizerInput & = delete;
    void start() override;
    void stop() override;
};
#endif
```

3. Add to `AudioVisualizer`'s `private slots:`:

```cpp
    void onFftReady(const QByteArray &fft, int sampleRate);
```

- [ ] **Step 4: Create the JNI bridge**

Create `src/audiovisualizer_android.cpp` (Android-only translation unit; CMake adds it when `ANDROID` is set):

```cpp
// Android-only translation unit: JNI bridge between QuesterVisualizer.java
// (output-mix FFT) and AudioVisualizer. Every Java call is exception-checked.

#include "audiovisualizer.h"

#include <QDebug>
#include <QJniEnvironment>
#include <QJniObject>
#include <QMetaObject>
#include <QPointer>

namespace {

QPointer<AndroidVisualizerInput> g_input;

QJniObject androidActivity()
{
    return QJniObject::callStaticObjectMethod("org/qtproject/qt/android/QtNative",
                                              "activity", "()Landroid/app/Activity;");
}

void clearException(const char *what)
{
    QJniEnvironment env;
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
        qWarning("quester: JNI exception while doing %s — ignored", what);
    }
}

// Called on the audio-effect thread. Copy the frame, then hand it to the Qt
// thread through the input object's context (Qt drops the functor if the
// input has already been destroyed).
void onFftNative(JNIEnv *env, jclass, jbyteArray fft, jint sampleRate)
{
    AndroidVisualizerInput *input = g_input;
    if (!input || !fft)
        return;
    const jsize length = env->GetArrayLength(fft);
    if (length <= 0)
        return;
    QByteArray data(static_cast<int>(length), Qt::Uninitialized);
    env->GetByteArrayRegion(fft, 0, length, reinterpret_cast<jbyte *>(data.data()));
    QMetaObject::invokeMethod(
        input,
        [input, data = std::move(data), sampleRate]() {
            Q_EMIT input->fftReady(data, static_cast<int>(sampleRate));
        },
        Qt::QueuedConnection);
}

void registerNatives()
{
    static bool done = false;
    if (done)
        return;
    done = true;
    QJniEnvironment env;
    jclass cls = env->FindClass("org/qtproject/example/quester/QuesterVisualizer");
    if (!cls) {
        clearException("FindClass QuesterVisualizer");
        return;
    }
    static const JNINativeMethod methods[] = {
        {"nativeFft", "([BI)V", reinterpret_cast<void *>(&onFftNative)},
    };
    if (env->RegisterNatives(cls, methods, 1) != JNI_OK)
        clearException("RegisterNatives QuesterVisualizer");
    env->DeleteLocalRef(cls);
}

} // namespace

AndroidVisualizerInput::AndroidVisualizerInput(QObject *parent)
    : AudioInput(parent)
{
}

AndroidVisualizerInput::~AndroidVisualizerInput()
{
    stop();
}

void AndroidVisualizerInput::start()
{
    registerNatives();
    g_input = this;
    const QJniObject activity = androidActivity();
    if (!activity.isValid()) {
        clearException("activity");
        Q_EMIT error(QStringLiteral("No Android activity"));
        return;
    }
    QJniObject::callStaticMethod<jboolean>(
        "org/qtproject/example/quester/QuesterVisualizer", "start",
        "(Landroid/app/Activity;)Z", activity.object<jobject>());
    clearException("QuesterVisualizer.start");
}

void AndroidVisualizerInput::stop()
{
    if (g_input == this)
        g_input = nullptr;
    QJniObject::callStaticMethod<void>(
        "org/qtproject/example/quester/QuesterVisualizer", "stop", "()V");
    clearException("QuesterVisualizer.stop");
}
```

- [ ] **Step 5: Select the Android input and connect the FFT signal**

In `src/audiovisualizer.cpp`, in `AudioVisualizer::start()`, replace the whole input-selection block (from `QSettings settings(...)` down to the closing brace of the `else`) with:

```cpp
#ifdef Q_OS_ANDROID
    m_input = new AndroidVisualizerInput(this);
#else
    QSettings settings(QStringLiteral("Quester"), QStringLiteral("Quester"));

    // Prioritize raw FIFO input if the user configured one
    QString fifoPath = settings.value("fifoPath", QStringLiteral("/tmp/quester.fifo")).toString();
    if (QFile::exists(fifoPath)) {
        m_input = new FifoInput(fifoPath, this);
    } else if (m_audioSource == QStringLiteral("pipewire")) {
#if !defined(__APPLE__)
        m_input = new PipeWireInput(this);
#endif
    } else if (m_audioSource == QStringLiteral("fifo")) {
        m_input = new FifoInput(fifoPath, this);
    } else if (m_audioSource == QStringLiteral("coreaudio")) {
#ifdef __APPLE__
        m_input = new CoreAudioInput(this);
#endif
    } else {
#if !defined(__APPLE__)
        m_input = new PulseAudioInput(this);
#endif
    }
#endif
```

Then, after the existing `dataReady` connection, add:

```cpp
    connect(m_input, &AudioInput::fftReady, this, &AudioVisualizer::onFftReady,
            Qt::QueuedConnection);
```

- [ ] **Step 6: Add the probe slot**

Add to `src/audiovisualizer.cpp` (next to `onDataReady`):

```cpp
void AudioVisualizer::onFftReady(const QByteArray &fft, int sampleRate)
{
#ifdef Q_OS_ANDROID
    static int frames = 0;
    int peak = 0;
    for (const char c : fft) {
        peak = std::max(peak, std::abs(static_cast<int>(static_cast<signed char>(c))));
    }
    ++frames;
    // ~20 frames/s: one line per second, enough to judge the probe without
    // flooding logcat.
    if (frames % 20 == 0) {
        qInfo("QuesterViz: frames=%d size=%d rate=%d peak=%d",
              frames, static_cast<int>(fft.size()), sampleRate, peak);
    }
#else
    Q_UNUSED(fft);
    Q_UNUSED(sampleRate);
#endif
}
```

- [ ] **Step 7: Add the source to CMake**

In `CMakeLists.txt`, extend the existing Android block:

```cmake
if(ANDROID)
    target_sources(quester PRIVATE
        src/theming/systemtheme_android.cpp
        src/audiovisualizer_android.cpp)
```

- [ ] **Step 8: Build the Android APK**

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

Expected: exit 0. If the Java file is not picked up (no `QuesterVisualizer.class` in the APK), remove the generated `.../android-build` directory and rerun so `androiddeployqt` copies the package source again.

- [ ] **Step 9: Sign and install**

```bash
cd /home/lucy/craft-kde-android/tmp
/opt/android-sdk/build-tools/36.0.0/zipalign -p -f 4 \
  /home/lucy/craft-kde-android/build/kde/applications/quester/work/build/android-build/build/outputs/apk/release/android-build-release-unsigned.apk \
  quester-viz-probe.apk
/opt/android-sdk/build-tools/36.0.0/apksigner sign --ks key.keystore --ks-pass pass:123456 quester-viz-probe.apk
/opt/android-sdk/platform-tools/adb install -r quester-viz-probe.apk
```

- [ ] **Step 10: Run the probe on the phone**

```bash
ADB=/opt/android-sdk/platform-tools/adb
$ADB logcat -c
$ADB shell am force-stop org.qtproject.example.quester
$ADB shell am start -n org.qtproject.example.quester/.QuesterActivity
sleep 8
```

On the phone, open the visualizer (tap the now-playing thumbnail/title) and play a track for at least 10 seconds. Then:

```bash
$ADB logcat -d | grep -a QuesterViz | tail -40
```

Expected: `started captureSize=1024 samplingRate=...`, followed by lines with `frames=20, 40, ...` and **`peak` above zero while audio plays** (typically tens, not 0).

**GO/NO-GO GATE:**

- **GO:** at least one frame with `peak > 0` while audio is audible. Continue to Task 2.
- **NO-GO:** no `started` line, or every logged frame has `peak=0` for more than 2 seconds of audible playback. Stop here; report the log and re-plan with the `QAudioDecoder` approach. Do **not** implement Task 2+ against a silent capture path.

- [ ] **Step 11: Commit**

```bash
git add android/src/org/qtproject/example/quester/QuesterVisualizer.java \
        android/src/org/qtproject/example/quester/QuesterActivity.java \
        src/audiovisualizer.h src/audiovisualizer.cpp \
        src/audiovisualizer_android.cpp CMakeLists.txt
git commit -m "feat(android): probe the output-mix FFT for the visualizer"
```

---

### Task 2: Decode and map Android FFT frames (pure C++ + tests)

**Files:**
- Create: `src/audiovisualizer_fft.h`
- Create: `src/audiovisualizer_fft.cpp`
- Create: `tests/test_visualizerfft.cpp`
- Modify: `tests/CMakeLists.txt`
- Modify: `CMakeLists.txt` (add the source to the app)

**Interfaces:**
- `QuesterViz::magnitudesFromAndroidFft(const QByteArray &) -> QVector<double>`
- `QuesterViz::logBarRanges(int numBars, int fftSize, int sampleRate, double minHz = 40.0, double maxHz = 12000.0) -> QVector<QuesterViz::BarRange>`
- `QuesterViz::barValuesFromFft(const QByteArray &, int sampleRate, int numBars, double minHz = 40.0, double maxHz = 12000.0) -> QVector<double>`

- [ ] **Step 1: Write the failing test first**

Create `tests/test_visualizerfft.cpp`:

```cpp
#include <QtTest>

#include "audiovisualizer_fft.h"

class TestVisualizerFft : public QObject
{
    Q_OBJECT

private slots:
    void decodesAndroidFftLayout();
    void mapsLogRangesWithinBins();
    void centersBass();
};

void TestVisualizerFft::decodesAndroidFftLayout()
{
    QByteArray fft(8, '\0');
    const signed char values[] = {10, -20, 3, 4, -6, 8, 0, 0};
    for (int i = 0; i < 8; ++i)
        fft[i] = static_cast<char>(values[i]);

    const QVector<double> mags = QuesterViz::magnitudesFromAndroidFft(fft);
    QCOMPARE(mags.size(), 5);
    QCOMPARE(mags[0], 10.0); // DC
    QCOMPARE(mags[4], 20.0); // Nyquist
    QCOMPARE(mags[1], 5.0);  // (3, 4)
    QCOMPARE(mags[2], 10.0); // (-6, 8)
    QCOMPARE(mags[3], 0.0);
}

void TestVisualizerFft::mapsLogRangesWithinBins()
{
    const auto ranges = QuesterViz::logBarRanges(32, 1024, 44100);
    QCOMPARE(ranges.size(), 32);
    for (int i = 0; i < ranges.size(); ++i) {
        QVERIFY(ranges[i].start >= 1);       // never DC
        QVERIFY(ranges[i].end <= 513);       // captureSize/2 + 1 bins
        QVERIFY(ranges[i].start < ranges[i].end);
        if (i > 0)
            QVERIFY(ranges[i].start >= ranges[i - 1].start);
    }
    // 12 kHz at 1024 samples / 44.1 kHz is around bin 279.
    QVERIFY(ranges.last().end > 200);
}

void TestVisualizerFft::centersBass()
{
    QByteArray fft(1024, '\0');
    // Bin 100 (~4.3 kHz at 44.1 kHz) lands in the highest range with 4 bars.
    fft[200] = 100;

    const QVector<double> bars = QuesterViz::barValuesFromFft(fft, 44100, 4);
    QCOMPARE(bars.size(), 4);
    QCOMPARE(bars[0], 100.0);
    QCOMPARE(bars[1], 0.0);
    QCOMPARE(bars[2], 0.0);
    QCOMPARE(bars[3], 100.0);
}

QTEST_MAIN(TestVisualizerFft)
#include "test_visualizerfft.moc"
```

- [ ] **Step 2: Add the test target and confirm it fails**

Append to `tests/CMakeLists.txt`:

```cmake
# Android Visualizer FFT decode / bar mapping — pure C++, testable on desktop.
add_executable(test_visualizerfft test_visualizerfft.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../src/audiovisualizer_fft.cpp)
target_link_libraries(test_visualizerfft PRIVATE Qt6::Test)
target_include_directories(test_visualizerfft PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../src)
add_test(NAME test_visualizerfft COMMAND test_visualizerfft)
```

Run:

```bash
cmake -S . -B build
cmake --build build --target test_visualizerfft -j$(nproc)
```

Expected: fails because `audiovisualizer_fft.h` does not exist. This is the red state.

- [ ] **Step 3: Implement the helper**

Create `src/audiovisualizer_fft.h`:

```cpp
#pragma once

#include <QByteArray>
#include <QVector>

// Pure decode/mapping for android.media.audiofx.Visualizer FFT frames.
// Kept free of Qt Multimedia and JNI so it can be unit-tested on desktop.
namespace QuesterViz {

struct BarRange
{
    int start; // inclusive bin index
    int end;   // exclusive bin index
};

// Android Visualizer FFT layout (capture size n):
//   [0]      real part of DC
//   [1]      real part of Nyquist
//   [2k]     real part of bin k, k = 1 .. n/2 - 1
//   [2k + 1] imaginary part of bin k
// Values are signed 8-bit. Returns n/2 + 1 linear magnitudes.
QVector<double> magnitudesFromAndroidFft(const QByteArray &fft);

// Logarithmically spaced bin ranges over [minHz, maxHz].
// maxHz is capped at sampleRate / 2; ranges never include DC and are clamped
// to the available bins, so every range has at least one bin.
QVector<BarRange> logBarRanges(int numBars, int fftSize, int sampleRate,
                               double minHz = 40.0, double maxHz = 12000.0);

// Maps one FFT frame to numBars values with low frequencies at the centre and
// high frequencies at both edges, matching the desktop bar layout.
QVector<double> barValuesFromFft(const QByteArray &fft, int sampleRate, int numBars,
                                 double minHz = 40.0, double maxHz = 12000.0);

} // namespace QuesterViz
```

Create `src/audiovisualizer_fft.cpp`:

```cpp
#include "audiovisualizer_fft.h"

#include <algorithm>
#include <cmath>

namespace QuesterViz {

QVector<double> magnitudesFromAndroidFft(const QByteArray &fft)
{
    const int n = fft.size();
    if (n < 4)
        return {};

    const auto *raw = reinterpret_cast<const signed char *>(fft.constData());
    const int half = n / 2;
    QVector<double> magnitudes(half + 1);
    magnitudes[0] = std::abs(static_cast<double>(raw[0]));
    magnitudes[half] = std::abs(static_cast<double>(raw[1]));
    for (int k = 1; k < half; ++k) {
        const double re = raw[2 * k];
        const double im = raw[2 * k + 1];
        magnitudes[k] = std::hypot(re, im);
    }
    return magnitudes;
}

QVector<BarRange> logBarRanges(int numBars, int fftSize, int sampleRate,
                               double minHz, double maxHz)
{
    QVector<BarRange> ranges;
    if (numBars <= 0 || fftSize < 4 || sampleRate <= 0)
        return ranges;

    const int numBins = fftSize / 2 + 1;
    const int firstBin = 1;      // skip DC
    const int lastBin = numBins - 1;
    maxHz = std::min(maxHz, sampleRate / 2.0);
    if (maxHz <= 0.0)
        return ranges;
    minHz = std::clamp(minHz, 1.0, maxHz / 2.0);

    const double binsPerHz = static_cast<double>(fftSize) / sampleRate;
    ranges.reserve(numBars);
    for (int i = 0; i < numBars; ++i) {
        const double startHz = minHz * std::pow(maxHz / minHz, double(i) / numBars);
        const double endHz = minHz * std::pow(maxHz / minHz, double(i + 1) / numBars);
        int start = static_cast<int>(std::floor(startHz * binsPerHz));
        int end = static_cast<int>(std::ceil(endHz * binsPerHz));
        start = std::clamp(start, firstBin, lastBin);
        end = std::clamp(end, firstBin, lastBin + 1);
        if (end <= start)
            end = std::min(start + 1, lastBin + 1);
        ranges.push_back({start, end});
    }
    return ranges;
}

QVector<double> barValuesFromFft(const QByteArray &fft, int sampleRate, int numBars,
                                 double minHz, double maxHz)
{
    QVector<double> bars(std::max(0, numBars), 0.0);
    const QVector<double> magnitudes = magnitudesFromAndroidFft(fft);
    if (magnitudes.isEmpty() || numBars <= 0)
        return bars;

    const int leftBars = numBars / 2;
    const int rightBars = numBars - leftBars;

    const auto fill = [&](int barCount, int offset, bool reverse) {
        const QVector<BarRange> ranges =
            logBarRanges(barCount, fft.size(), sampleRate, minHz, maxHz);
        for (int i = 0; i < ranges.size(); ++i) {
            double maxMagnitude = 0.0;
            for (int bin = ranges[i].start;
                 bin < ranges[i].end && bin < magnitudes.size(); ++bin) {
                maxMagnitude = std::max(maxMagnitude, magnitudes[bin]);
            }
            const int target = reverse ? offset + barCount - 1 - i : offset + i;
            bars[target] = maxMagnitude;
        }
    };

    fill(leftBars, 0, true);
    fill(rightBars, leftBars, false);
    return bars;
}

} // namespace QuesterViz
```

- [ ] **Step 4: Run the tests**

```bash
cmake --build build --target test_visualizerfft -j$(nproc)
ctest --test-dir build -R test_visualizerfft --output-on-failure
```

Expected: `1/1 Test #... test_visualizerfft .... Passed`.

- [ ] **Step 5: Add the helper to the app**

In the main `qt_add_executable(quester ...)` source list in `CMakeLists.txt`, after `src/audiovisualizer.cpp`:

```cmake
    src/audiovisualizer_fft.cpp
    src/audiovisualizer_fft.h
```

- [ ] **Step 6: Commit**

```bash
git add src/audiovisualizer_fft.h src/audiovisualizer_fft.cpp \
        tests/test_visualizerfft.cpp tests/CMakeLists.txt CMakeLists.txt
git commit -m "feat(visualizer): decode Android FFT frames into bar values"
```

---

### Task 3: Feed Android FFT frames through the existing bar pipeline

**Files:**
- Modify: `src/audiovisualizer.h`
- Modify: `src/audiovisualizer.cpp`

**Interfaces:**
- `AudioVisualizer::shapeBars()` (private): AGC → height → monstercat → smoothing → `magnitudesChanged`, identical to the old `processFrame` tail.
- `AudioVisualizer::onFftReady(...)` (private slot): maps the FFT, applies the Android gain, calls `shapeBars()`.

- [ ] **Step 1: Extract the shared shaping tail**

In `src/audiovisualizer.cpp`, add `void shapeBars();` to the private methods in `src/audiovisualizer.h`.

Move the tail of `AudioVisualizer::processFrame` — everything from the `// Dynamic scaling (AGC)` comment through `m_decayTimer->start(DECAY_TIMER_MS);` — into:

```cpp
void AudioVisualizer::shapeBars()
{
    double currentFrameMax = 0.0;
    for (const double value : m_bars)
        currentFrameMax = std::max(currentFrameMax, value);

    // Dynamic scaling (AGC)
    m_maxPeak *= PEAK_DECAY_RATE; // Slow decay
    if (m_maxPeak < NOISE_FLOOR) m_maxPeak = NOISE_FLOOR; // Noise floor
    if (currentFrameMax > m_maxPeak) m_maxPeak = currentFrameMax;

    // Normalize
    for (int i = 0; i < m_numBars; i++) {
        m_bars[i] /= m_maxPeak;
    }

    auto h = (double)m_height;
    if (h < 1.0) h = 1.0;

    for (int i = 0; i < m_numBars; i++) {
        m_bars[i] *= h;
    }

    monstercat_filter(m_bars, {.waves=0, .monstercat=MONSTERCAT_FACTOR, .height=(int)h});

    for (int i = 0; i < m_numBars; i++) {
        m_bars[i] /= h;
    }

    m_magnitudes.clear();
    if (m_smoothBuffer.size() != m_numBars) {
        m_smoothBuffer.assign(m_numBars, 0.0);
    }

    for (int i = 0; i < m_numBars; i++) {
        double val = m_bars[i];
        double &smoothVal = m_smoothBuffer[i];

        // Apply smoothing: Fast attack (0.4), Slow decay (0.85)
        double factor = (val > smoothVal) ? SMOOTHING_ATTACK : SMOOTHING_DECAY;
        smoothVal = smoothVal * factor + val * (1.0 - factor);

        val = std::min(1.0, std::max(0.0, smoothVal));
        m_magnitudes.push_back(val);
    }

    Q_EMIT magnitudesChanged();
    static qint64 lastEmit = 0;
    qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (now - lastEmit > 30) {
        Q_EMIT magnitudesChanged();
        lastEmit = now;
    }
    m_decayTimer->start(DECAY_TIMER_MS);
}
```

Then `processFrame` ends after the bar-filling loops with:

```cpp
    shapeBars();
```

Remove the now-unused `double currentFrameMax = 0.0;` and both `currentFrameMax` updates from the fill loops. `shapeBars()` recomputes the same maximum from `m_bars`; all bars are assigned on every frame.

- [ ] **Step 2: Replace the probe body with the real mapping**

Add near the other constants in `src/audiovisualizer.cpp`:

```cpp
// Android's Visualizer reports 8-bit FFT magnitudes. Scale them into roughly
// the same range as the desktop Gist magnitudes so the shared AGC behaves.
// Tune only this value if the probe shows bars that are far too small/large.
constexpr double ANDROID_FFT_GAIN = 4.0;
```

Replace `AudioVisualizer::onFftReady` with:

```cpp
void AudioVisualizer::onFftReady(const QByteArray &fft, int sampleRate)
{
    if (!m_active || fft.size() < 8 || sampleRate <= 0 || m_numBars <= 0)
        return;

    const QVector<double> values =
        QuesterViz::barValuesFromFft(fft, sampleRate, m_numBars);
    if (values.size() != m_numBars)
        return;

    m_bars.assign(values.begin(), values.end());
    for (double &value : m_bars)
        value *= ANDROID_FFT_GAIN;

#ifdef Q_OS_ANDROID
    static int frames = 0;
    if (++frames % 20 == 0) {
        int peak = 0;
        for (const char c : fft) {
            peak = std::max(peak, std::abs(static_cast<int>(static_cast<signed char>(c))));
        }
        const double barMax = *std::max_element(m_bars.begin(), m_bars.end());
        qDebug("QuesterViz: frames=%d rate=%d peak=%d barMax=%.2f",
               frames, sampleRate, peak, barMax);
    }
#endif

    shapeBars();
}
```

Add `#include "audiovisualizer_fft.h"` to `src/audiovisualizer.cpp`.

- [ ] **Step 3: Build and run the desktop unit tests**

```bash
cmake --build build -j$(nproc)
ctest --test-dir build --output-on-failure
```

Expected: all tests pass, including `test_visualizerfft`. This also proves the shared helper and the refactored `shapeBars` compile on desktop.

- [ ] **Step 4: Rebuild, install, and verify the bars on the phone**

Repeat Task 1, Steps 8–9 (build, sign, install). Then open the visualizer and play a track:

```bash
ADB=/opt/android-sdk/platform-tools/adb
$ADB logcat -c
$ADB shell am force-stop org.qtproject.example.quester
$ADB shell am start -n org.qtproject.example.quester/.QuesterActivity
sleep 8
# open the visualizer and play a track, then:
$ADB logcat -d | grep -a QuesterViz | tail -30
```

Expected: `started captureSize=1024 ...`, then `peak` above zero and `barMax` above zero. On screen, the bars/wave circle move with the music. If bars barely move, adjust only `ANDROID_FFT_GAIN` (try 8.0, 2.0) and repeat.

- [ ] **Step 5: Commit**

```bash
git add src/audiovisualizer.h src/audiovisualizer.cpp
git commit -m "feat(visualizer): drive Android bars from the system FFT"
```

---

### Task 4: Follow the system theme and suspend capture in the background

**Files:**
- Modify: `qml/VisualizerView.qml`

**Interfaces:**
- `root._updateThemeColors()` prefers `SystemTheme` colors on Android, `Kirigami.Theme` elsewhere.
- A `Connections` on `SystemTheme.paletteChanged` refreshes the System preset.
- A `Connections` on `Qt.application.stateChanged` (Android only) stops capture when inactive and restarts it when the visualizer is visible again.

- [ ] **Step 1: Add the theme helper and replace the initial color update**

In `qml/VisualizerView.qml`, add before `Component.onCompleted`:

```qml
    function _updateThemeColors() {
        if (SystemTheme.available) {
            AudioVisualizer.updateSystemColors(SystemTheme.highlightColor,
                                               SystemTheme.textColor)
        } else {
            AudioVisualizer.updateSystemColors(Kirigami.Theme.highlightColor,
                                               Kirigami.Theme.textColor)
        }
    }
```

In `Component.onCompleted`, replace:

```qml
        AudioVisualizer.updateSystemColors(Kirigami.Theme.highlightColor, Kirigami.Theme.textColor);
```

with:

```qml
        root._updateThemeColors();
```

- [ ] **Step 2: Add the theme and application-state connections**

After `onVisibleChanged`, add:

```qml
    Connections {
        target: SystemTheme
        enabled: SystemTheme.available
        function onPaletteChanged() {
            root._updateThemeColors()
        }
    }

    Connections {
        target: Qt.application
        enabled: Qt.platform.os === "android"
        function onStateChanged() {
            if (Qt.application.state === Qt.ApplicationActive) {
                if (root.visible)
                    AudioVisualizer.start()
            } else if (root.visible) {
                AudioVisualizer.stop()
            }
        }
    }
```

Why this is safe for the permission dialog: the dialog makes the app inactive, which stops capture and clears Java's `sRequested`. After the user answers, the app becomes active again, `root.visible` is still true, and `AudioVisualizer.start()` runs with the permission already granted.

- [ ] **Step 3: Build and run the offscreen smoke test**

```bash
cmake --build build -j$(nproc)
cp build/bin/quester /tmp/opencode/quester-viz-smoke
QUESTER_INSTANCE_SUFFIX=vizsmoke QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software \
  timeout 8 /tmp/opencode/quester-viz-smoke --view visualizer \
  > /tmp/opencode/viz-smoke.log 2>&1
echo "exit=$?"
grep -aE "is not a type|Cannot assign|ReferenceError|TypeError|FATAL|Error:" /tmp/opencode/viz-smoke.log
```

Expected: `exit=124` (the app stayed up until the timeout) and the grep prints nothing. The Android-only connections are disabled on desktop.

- [ ] **Step 4: Commit**

```bash
git add qml/VisualizerView.qml
git commit -m "feat(qml): follow the system theme and suspend Android capture"
```

---

### Task 5: Verify lifecycle, permission, and theme on the phone

**Files:** none (verification only; tune `ANDROID_FFT_GAIN` in `src/audiovisualizer.cpp` only if needed).

- [ ] **Step 1: Build, sign, and install the final APK**

Repeat Task 1, Steps 8–9. Then:

```bash
ADB=/opt/android-sdk/platform-tools/adb
$ADB logcat -c
$ADB shell am force-stop org.qtproject.example.quester
$ADB shell am start -n org.qtproject.example.quester/.QuesterActivity
sleep 8
```

- [ ] **Step 2: Verify the visualizer reacts**

Open the visualizer, play a track, and confirm:

- bars style moves;
- wave-circle style moves;
- the visualizer behind the queue/album view moves;
- changing volume changes the response (session 0 follows the output mix).

Logcat must show `QuesterViz` frames with non-zero `peak` and `barMax`.

- [ ] **Step 3: Verify background stop/resume**

```bash
$ADB shell input keyevent KEYCODE_HOME
sleep 3
$ADB logcat -d | grep -a QuesterViz | tail -10
```

Expected: `stopped` after going home, no frame lines while backgrounded. Re-open Quester from recents:

```bash
$ADB logcat -d | grep -a QuesterViz | tail -10
```

Expected: a new `started captureSize=...` and frames resume. No duplicate `started` lines per resume.

- [ ] **Step 4: Verify the first-run permission flow (manual)**

```bash
$ADB shell pm revoke org.qtproject.example.quester android.permission.RECORD_AUDIO
$ADB shell am force-stop org.qtproject.example.quester
$ADB logcat -c
$ADB shell am start -n org.qtproject.example.quester/.QuesterActivity
sleep 8
```

Open the visualizer. Expected: the system `RECORD_AUDIO` dialog appears; logcat shows `waiting for RECORD_AUDIO`. Tap Allow. Expected: `started captureSize=...` and bars move. Then deny the permission on a second run (revoke and repeat): expected no crash, empty bars, the rest of the app usable.

- [ ] **Step 5: Verify the System preset follows Material You**

The preset must already be `System` (or select it in Settings → Visualizer). Change the wallpaper (or toggle dark mode), background the app, and return. Expected: `SystemTheme` logs a new `applied seed=...` line and the bars use the new wallpaper highlight/text colors. Repeat in light and dark mode.

- [ ] **Step 6: Check for regressions**

```bash
$ADB logcat -d | grep -aE "QuesterViz|ANR in org.qtproject.example.quester|FATAL EXCEPTION"
```

Expected: only the QuesterViz info lines; no JNI exceptions, no ANR, no crash.

- [ ] **Step 7: Commit any gain tuning**

If `ANDROID_FFT_GAIN` was changed:

```bash
git add src/audiovisualizer.cpp
git commit -m "fix(visualizer): tune the Android FFT gain"
```

---

### Task 6: Confirm desktop is unchanged and finish

**Files:** none unless a regression is found.

- [ ] **Step 1: Run the full desktop test suite**

```bash
cmake --build build -j$(nproc)
ctest --test-dir build --output-on-failure
```

Expected: all 6 tests pass (librarydatabase, jellyfinclient, queuemanager, models, materialpalette, visualizerfft).

- [ ] **Step 2: Smoke-test the desktop visualizer**

Run the desktop build with audio playing and open the visualizer (`--view visualizer`). Confirm the bars still react to desktop audio and the System preset still uses `Kirigami.Theme` (the `SystemTheme` connections are disabled because `SystemTheme.available` is false).

- [ ] **Step 3: Confirm the working tree contains only intended changes**

```bash
git status --short
git log --oneline -6
```

Expected: clean tree; commits for the probe, FFT decoding, pipeline wiring, QML lifecycle/theme, and any gain tune.

---

## Self-Review Checklist

- [ ] The probe gate is explicit and blocks Task 2+ on silence.
- [ ] The Java effect requests `RECORD_AUDIO`, handles denial, and releases the effect on every stop path.
- [ ] The JNI callback copies data off the Java array before returning and only queues a Qt-thread emission.
- [ ] The shared shaping tail is numerically identical to the old `processFrame` tail.
- [ ] Low frequencies land in the centre; desktop uses the same orientation.
- [ ] `onFftReady` rejects frames while inactive and with invalid sizes/rates.
- [ ] Android backgrounding stops capture; resuming restarts only when the visualizer is visible.
- [ ] System preset updates on `SystemTheme.paletteChanged`; desktop keeps `Kirigami.Theme`.
- [ ] No new Android permissions; no audio data in logs.
- [ ] Desktop build and tests pass; no QML errors in the offscreen smoke run.
