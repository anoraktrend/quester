package org.qtproject.example.quester;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.Service;
import android.content.Context;
import android.content.Intent;
import android.media.session.MediaSession;
import android.media.session.PlaybackState;
import android.os.Build;
import android.os.IBinder;

/**
 * Foreground media-playback service: keeps the process (and thus the
 * MediaPlayer) alive while the app is backgrounded or the screen is off,
 * and exposes lock-screen / notification transport controls through a
 * MediaSession. Started/stopped from C++ (MediaPlayerManager state changes)
 * via the static helpers below.
 */
public final class PlaybackService extends Service {
    private static final String CHANNEL_ID = "playback";
    private static final int NOTIFICATION_ID = 4242;

    private static final String ACTION_START = "org.qtproject.example.quester.action.START";
    private static final String ACTION_STOP = "org.qtproject.example.quester.action.STOP";
    private static final String ACTION_TOGGLE = "org.qtproject.example.quester.action.TOGGLE";
    private static final String ACTION_NEXT = "org.qtproject.example.quester.action.NEXT";
    private static final String ACTION_PREV = "org.qtproject.example.quester.action.PREV";
    private static final String ACTION_STOP_ALL = "org.qtproject.example.quester.action.STOP_ALL";

    private static final String EXTRA_TITLE = "title";
    private static final String EXTRA_ARTIST = "artist";
    private static final String EXTRA_PLAYING = "playing";

    private MediaSession mSession;
    private boolean mPlaying = false;
    private String mTitle = "Quester";
    private String mArtist = "";

    /** Start (or update) the foreground service with the current track. */
    public static void start(Context context, String title, String artist, boolean playing) {
        Intent i = new Intent(context, PlaybackService.class);
        i.setAction(ACTION_START);
        i.putExtra(EXTRA_TITLE, title);
        i.putExtra(EXTRA_ARTIST, artist);
        i.putExtra(EXTRA_PLAYING, playing);
        context.startService(i);
    }

    /** Stop the foreground service (playback fully stopped). */
    public static void stop(Context context) {
        Intent i = new Intent(context, PlaybackService.class);
        i.setAction(ACTION_STOP);
        context.startService(i);
    }

    @Override
    public void onCreate() {
        super.onCreate();
        NotificationManager nm = (NotificationManager) getSystemService(NOTIFICATION_SERVICE);
        if (Build.VERSION.SDK_INT >= 26 && nm.getNotificationChannel(CHANNEL_ID) == null) {
            NotificationChannel ch = new NotificationChannel(CHANNEL_ID, "Playback",
                    NotificationManager.IMPORTANCE_LOW);
            ch.setDescription("Media playback controls");
            nm.createNotificationChannel(ch);
        }
        mSession = new MediaSession(this, "Quester");
        mSession.setFlags(MediaSession.FLAG_HANDLES_MEDIA_BUTTONS
                | MediaSession.FLAG_HANDLES_TRANSPORT_CONTROLS);
        mSession.setCallback(new MediaSession.Callback() {
            @Override public void onPlay() { dispatch(NativeBridge.ACTION_TOGGLE); }
            @Override public void onPause() { dispatch(NativeBridge.ACTION_TOGGLE); }
            @Override public void onSkipToNext() { dispatch(NativeBridge.ACTION_NEXT); }
            @Override public void onSkipToPrevious() { dispatch(NativeBridge.ACTION_PREV); }
            @Override public void onStop() { dispatch(NativeBridge.ACTION_STOP); }
        });
        mSession.setActive(true);
    }

    @Override
    public int onStartCommand(Intent intent, int flags, int startId) {
        if (intent == null) return START_NOT_STICKY;
        String action = intent.getAction();
        if (ACTION_START.equals(action)) {
            mTitle = intent.getStringExtra(EXTRA_TITLE);
            mArtist = intent.getStringExtra(EXTRA_ARTIST);
            mPlaying = intent.getBooleanExtra(EXTRA_PLAYING, false);
            updatePlaybackState();
            startForeground(NOTIFICATION_ID, buildNotification());
        } else if (ACTION_STOP.equals(action)) {
            stopForeground(true);
            stopSelf();
        } else if (ACTION_TOGGLE.equals(action)) {
            dispatch(NativeBridge.ACTION_TOGGLE);
        } else if (ACTION_NEXT.equals(action)) {
            dispatch(NativeBridge.ACTION_NEXT);
        } else if (ACTION_PREV.equals(action)) {
            dispatch(NativeBridge.ACTION_PREV);
        } else if (ACTION_STOP_ALL.equals(action)) {
            dispatch(NativeBridge.ACTION_STOP);
            stopForeground(true);
            stopSelf();
        }
        return START_NOT_STICKY;
    }

    private void dispatch(int action) {
        try {
            NativeBridge.onMediaAction(action);
        } catch (UnsatisfiedLinkError e) {
            // native lib not loaded (shouldn't happen) — ignore
        }
    }

    private void updatePlaybackState() {
        if (mSession == null) return;
        int state = mPlaying ? PlaybackState.STATE_PLAYING : PlaybackState.STATE_PAUSED;
        long actions = PlaybackState.ACTION_PLAY | PlaybackState.ACTION_PAUSE
                | PlaybackState.ACTION_SKIP_TO_NEXT | PlaybackState.ACTION_SKIP_TO_PREVIOUS
                | PlaybackState.ACTION_STOP;
        mSession.setPlaybackState(new PlaybackState.Builder()
                .setActions(actions).setState(state, 0, 1.0f).build());
    }

    private Notification buildNotification() {
        Intent toggle = new Intent(this, PlaybackService.class).setAction(ACTION_TOGGLE);
        Intent next = new Intent(this, PlaybackService.class).setAction(ACTION_NEXT);
        Intent prev = new Intent(this, PlaybackService.class).setAction(ACTION_PREV);
        Intent stop = new Intent(this, PlaybackService.class).setAction(ACTION_STOP_ALL);
        int piFlags = PendingIntent.FLAG_UPDATE_CURRENT | PendingIntent.FLAG_IMMUTABLE;
        Notification.Builder b = new Notification.Builder(this, CHANNEL_ID)
                .setSmallIcon(android.R.drawable.ic_media_play)
                .setContentTitle(mTitle == null || mTitle.isEmpty() ? "Quester" : mTitle)
                .setContentText(mArtist)
                .setOngoing(mPlaying)
                .setVisibility(Notification.VISIBILITY_PUBLIC)
                .setOnlyAlertOnce(true);
        if (mSession != null) {
            b.setStyle(new Notification.MediaStyle()
                    .setMediaSession(mSession.getSessionToken())
                    .setShowActionsInCompactView(0, 1, 2));
        }
        b.addAction(new Notification.Action(android.R.drawable.ic_media_previous,
                "Previous", PendingIntent.getService(this, 1, prev, piFlags)));
        b.addAction(new Notification.Action(mPlaying ? android.R.drawable.ic_media_pause
                        : android.R.drawable.ic_media_play,
                mPlaying ? "Pause" : "Play", PendingIntent.getService(this, 2, toggle, piFlags)));
        b.addAction(new Notification.Action(android.R.drawable.ic_media_next,
                "Next", PendingIntent.getService(this, 3, next, piFlags)));
        b.addAction(new Notification.Action(android.R.drawable.ic_delete,
                "Stop", PendingIntent.getService(this, 4, stop, piFlags)));
        return b.build();
    }

    @Override
    public void onDestroy() {
        if (mSession != null) {
            mSession.setActive(false);
            mSession.release();
            mSession = null;
        }
        super.onDestroy();
    }

    @Override
    public IBinder onBind(Intent intent) {
        return null;
    }
}
