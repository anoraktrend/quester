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

        Visualizer visualizer = null;
        try {
            visualizer = new Visualizer(0);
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
                    // The API reports rate in milliHertz (44100000 for 44.1 kHz);
                    // the FFT-to-bars mapping works in Hz.
                    try {
                        nativeFft(fft, rate / 1000);
                    } catch (Throwable ignored) {
                        // Native registration may have failed; a probe must not
                        // crash the audio-effect thread.
                    }
                }
            }, Visualizer.getMaxCaptureRate(), false, true);
            if (visualizer.setEnabled(true) != Visualizer.SUCCESS) {
                visualizer.release();
                visualizer = null;
                Log.e(TAG, "setEnabled(true) failed");
                return false;
            }
            sVisualizer = visualizer;
            Log.i(TAG, "started captureSize=" + visualizer.getCaptureSize()
                    + " samplingRate=" + visualizer.getSamplingRate() / 1000 + " Hz");
            return true;
        } catch (Throwable t) {
            Log.e(TAG, "start failed", t);
            // setCaptureSize/setDataCaptureListener can throw before the effect
            // is reachable through sVisualizer; release it here or it leaks.
            if (visualizer != null && sVisualizer != visualizer) {
                try {
                    visualizer.release();
                } catch (Throwable ignored) {
                    // Best effort.
                }
            }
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
