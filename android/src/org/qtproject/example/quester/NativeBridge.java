package org.qtproject.example.quester;

/**
 * Native callbacks registered from libquester (JNI RegisterNatives, see
 * src/player/mediaservice_android.cpp). Lets the playback service's media
 * session (notification buttons, lock screen, headset) drive the player.
 */
public final class NativeBridge {
    public static final int ACTION_TOGGLE = 0;
    public static final int ACTION_NEXT = 1;
    public static final int ACTION_PREV = 2;
    public static final int ACTION_STOP = 3;

    private NativeBridge() {}

    // Registered natively; called from the service's MediaSession callback.
    public static native void onMediaAction(int action);
}
