# Android visualizer — design

Date: 2026-12-11
Status: approved

## Intent

Make the existing Quester visualizer react to the audio Quester is playing on
Android. The bar / wave-circle views, color presets, appearance settings and
the queue-over-visualizer layout stay exactly as they are. Desktop and macOS
must behave unchanged.

Today the Android port reuses `VisualizerView` and the whole playback UI, but
every desktop audio tap (PulseAudio, PipeWire, FIFO, CoreAudio) is compiled
out on Android. `AudioVisualizer::start()` therefore creates no input, the
magnitudes stay empty, and the visualizer is a static blurred album cover.

## Approaches considered

1. **Android `Visualizer` effect on the output mix (session 0).** The OS
   delivers an 8-bit FFT around 20 times per second; a small Java listener
   feeds JNI and the existing bar pipeline. No second decode, works for local
   files and Jellyfin. Chosen.
2. **Decode the track a second time with `QAudioDecoder` and sync the FFT to
   playback position.** Immune to Samsung tunneling and needs no capture
   permission, but doubles decode CPU/battery, needs buffering and seek-sync
   code, and Android's decoder only opens local files, so Jellyfin streams
   would have no visualizer. Rejected.
3. **Rebuild Qt Multimedia for Android with the FFmpeg backend** so
   `QAudioBufferOutput` becomes available. Rejected: large build change and it
   switches the whole playback backend, with audio-focus/tunneling behaviour
   differences. `QAudioBufferOutput` is documented as FFmpeg-only, and this
   Qt build has `native_android_backend=1` with no FFmpeg plugin.

## Constraints and known risks

- The newest Android available for testing is 13 (API 33, Samsung A32); the
  latest platform release is 17. The implementation uses only public APIs and
  degrades to empty bars if a newer release changes output-mix capture.
  The app targets SDK 36.
- `RECORD_AUDIO` and `MODIFY_AUDIO_SETTINGS` are already declared in
  `android/AndroidManifest.xml`. `RECORD_AUDIO` is currently granted on the
  test device; a fresh install will get the standard system permission dialog
  the first time the visualizer opens.
- Session 0 captures the **output mix**, not just Quester: while the visualizer
  is visible it will also react to other apps' audio. This is the documented
  behaviour of the API and is accepted.
- Samsung devices have historically used a tunneled MediaPlayer path for some
  formats (MP3/AAC) that bypasses audio capture, producing a flat line. The
  probe below is the go/no-go for this approach.
- No `RECORD_AUDIO` means no visualizer; the UI keeps working with empty bars
  instead of crashing.

## Design

### 1. Capability probe first

Build the Java effect + JNI bridge first, with the C++ side logging, per FFT
frame, the peak signed-byte magnitude and frame count (`QuesterViz` tag).
Play a track on the A32 and check logcat:

- Non-zero peaks: continue with the analysis below.
- All-zero frames for more than ~2 s while audio is playing: stop and re-plan
  (the decoder approach from option 2), do not build the UI path.

### 2. Java effect

New `android/src/org/qtproject/example/quester/QuesterVisualizer.java`:

- `start(Activity)`:
  - if `RECORD_AUDIO` is not granted, call `activity.requestPermissions(...)`
    with request code `4101` and return `false`;
  - create `Visualizer(0)`, set capture size to the maximum from
    `getCaptureSizeRange()` (1024 on this platform), install an
    `OnDataCaptureListener` requesting FFT only at `getMaxCaptureRate()`,
    `setEnabled(true)`;
  - catch `Throwable`, log with the `QuesterViz` tag, return `false`.
- `stop()`: release the effect and null it.
- `onPermissionResult(int requestCode, int[] grantResults)`: retry `start`
  when the request code matches and permission was granted.
- `private static native void nativeFft(byte[] fft, int samplingRate)`.
- `QuesterActivity.onRequestPermissionsResult` forwards to
  `QuesterVisualizer.onPermissionResult`.

### 3. C++ bridge

New Android-only translation unit `src/audiovisualizer_android.cpp` (added in
CMake next to `systemtheme_android.cpp`), with an
`AndroidVisualizerInput : AudioInput` declared in `audiovisualizer.h` only
under `Q_OS_ANDROID`.

- `start()`: register `nativeFft` with `RegisterNatives` (same pattern as
  `src/player/mediaservice_android.cpp`), call `QuesterVisualizer.start` with
  the current activity, keep a `QPointer` to the input for callbacks.
- The JNI callback runs on an audio-effect thread: copy the `byte[]`, hop to
  the object's thread with `QMetaObject::invokeMethod(..., Qt::QueuedConnection)`,
  and emit a new `AudioInput::fftReady(const QByteArray &fft, int sampleRate)`.
- `stop()`: call `QuesterVisualizer.stop()`, clear the callback pointer.
- Permission-pending is not an error: no data arrives until the prompt is
  accepted, then the Java side starts the effect and frames begin flowing.
- `AudioVisualizer::start()` selects `AndroidVisualizerInput` on Android
  before the desktop branches; `AudioVisualizer` connects `fftReady` to a new
  `onFftReady` slot.

### 4. FFT → bars

The Visualizer FFT layout is: index 0 = real part of DC, index 1 = real part
of Nyquist, then `(real, imag)` pairs for bins 1..n/2-1, all signed bytes.

`AudioVisualizer::onFftReady`:

- compute `magnitude = hypot(real, imag)` for each bin (special-case DC and
  Nyquist), normalise the 8-bit values to roughly 0..1;
- map log-spaced frequency ranges (≈40 Hz to 12 kHz, capped at
  `sampleRate / 2`) onto the current `m_numBars`, with the bass end mirrored
  in the centre like the desktop bars;
- pass the raw per-bar values through the existing AGC, height scaling,
  monstercat filter and attack/decay smoothing.

Refactor only the tail of `processFrame` (AGC → height → monstercat →
smoothing → emit) into a shared helper so `processFrame` and `onFftReady`
use identical bar shaping. The desktop Gist path and its output stay
byte-identical.

### 5. Lifecycle and theme

- The visualizer already starts/stops from `VisualizerView.visible`. Add an
  Android-only hook in `main.qml` that stops it when the application leaves
  the foreground and restarts it when the visualizer view is visible again,
  so the capture effect does not run in the background. Desktop keeps its
  current lifecycle.
- The "System" color preset currently asks `Kirigami.Theme`. When
  `SystemTheme.available` (Android), `VisualizerView` sends
  `SystemTheme.highlightColor` / `SystemTheme.textColor` to
  `AudioVisualizer.updateSystemColors`, and refreshes on
  `SystemTheme.paletteChanged`, so the bars follow wallpaper Material You
  colours in light and dark. Desktop keeps `Kirigami.Theme`.

### 6. No layout changes

`VisualizerView` layout, `SettingsVisualizerSection`, presets, bar size/gap,
and the queue/album overlays are untouched.

## Verification

- Probe: `adb logcat` shows non-zero FFT peaks while a track plays.
- Phone: bars move in the visualizer and behind the queue/album views; wave
  circle style moves; System preset follows the wallpaper in both modes.
- Permission: fresh install prompts once; denying leaves the UI usable.
- Desktop: `cmake --build build`, `ctest` 6/6, offscreen screenshot unchanged,
  Linux PulseAudio visualizer still reacts.
- Logcat: no JNI exceptions, no ANR, visualizer stops when backgrounded.

## Left to the builder

- Exact 8-bit magnitude normalisation / log-frequency endpoints; tune from
  the probe output.
- Whether to request `RECORD_AUDIO` on first visualizer view or lazily; the
  design uses the first `start()` call.
- Whether the effect should also run while the screen is off; design says no.
