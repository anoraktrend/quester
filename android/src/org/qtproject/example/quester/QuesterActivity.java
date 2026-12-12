package org.qtproject.example.quester;

import org.qtproject.qt.android.bindings.QtActivity;

/**
 * QtActivity that turns off Qt's Android accessibility bridge.
 *
 * On this phone Android reports accessibility as enabled whenever any
 * accessibility service is active (Bitwarden and KDE Connect here), and Qt
 * then mirrors its whole Qt Quick scene into Android's accessibility tree.
 * Every album cover in the (potentially thousands of items) grid becomes a
 * virtual view; hide/show events are resolved through blocking JNI calls into
 * the Qt GUI thread. With the library grid on screen the UI thread spends
 * seconds inside QtnativeAccessibility.parentId() and Android shows
 * "Quester isn't responding" even though the app keeps drawing.
 *
 * QT_ANDROID_DISABLE_ACCESSIBILITY is Qt's supported switch for exactly this
 * situation. It is read once when the accessibility delegate is constructed,
 * i.e. from QtActivityBase's constructor, which runs before onCreate(). A
 * static initializer is the only app-code point that runs early enough; the
 * environment is process-wide, so the native side sees it too.
 *
 * Remove this class (and point the manifest back at QtActivity) to restore
 * TalkBack once Qt's Android accessibility bridge stops blocking on large
 * scenes.
 */
public class QuesterActivity extends QtActivity {
    static {
        try {
            android.system.Os.setenv("QT_ANDROID_DISABLE_ACCESSIBILITY", "1", true);
        } catch (Exception ignored) {
            // Older/newer platforms: best effort, the app still starts.
        }
        android.util.Log.i("Quester",
                "QT_ANDROID_DISABLE_ACCESSIBILITY="
                        + android.system.Os.getenv("QT_ANDROID_DISABLE_ACCESSIBILITY"));
    }

    @Override
    public void onRequestPermissionsResult(int requestCode, String[] permissions,
                                           int[] grantResults) {
        super.onRequestPermissionsResult(requestCode, permissions, grantResults);
        QuesterVisualizer.onPermissionResult(requestCode, grantResults);
    }
}
