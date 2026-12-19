package com.local.sonidex;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.Service;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.pm.ServiceInfo;
import android.graphics.Bitmap;
import android.media.AudioAttributes;
import android.media.AudioFocusRequest;
import android.media.AudioManager;
import android.media.MediaMetadata;
import android.media.session.MediaSession;
import android.media.session.PlaybackState;
import android.net.wifi.WifiManager;
import android.os.Build;
import android.os.Handler;
import android.os.IBinder;
import android.os.Looper;
import android.os.PowerManager;

/**
 * Foreground mediaPlayback service that keeps audio reception alive on
 * low-end devices just like a music player, even when the Activity is
 * backgrounded or evicted from memory.
 *
 * Also owns the MediaSession, MediaStyle notification, conditional
 * WakeLock/WifiLock (held only while audio is active), and optional
 * MediaBridge side-channel for artwork and remote playback controls.
 */
public class ReceiverService extends Service {
    static final String ACTION_START = "com.local.sonidex.START";
    static final String ACTION_STOP = "com.local.sonidex.STOP";
    static final String ACTION_PREV = "com.local.sonidex.PREV";
    static final String ACTION_PLAY_PAUSE = "com.local.sonidex.PLAY_PAUSE";
    static final String ACTION_NEXT = "com.local.sonidex.NEXT";
    static final String EXTRA_PORT = "port";

    static final String PREFS = "sonidex";
    static final String KEY_PORT = "port";
    static final String KEY_RUNNING = "running";

    private static final String CHANNEL_ID = "sonidex_playback";
    private static final int NOTIF_ID = 1;

    interface Listener {
        void onStateChanged(boolean running, String statusText);
        void onMediaChanged(String title, String artist, String album, boolean playing, Bitmap artwork);
    }

    private static volatile ReceiverService instance;
    private static volatile Listener listener;

    private final Handler mainHandler = new Handler(Looper.getMainLooper());
    private Receiver receiver;
    private MediaBridge bridge;
    private MediaSession mediaSession;
    private AudioManager audioManager;
    private AudioFocusRequest focusRequest;
    private PowerManager.WakeLock wakeLock;
    private WifiManager.WifiLock wifiLock;

    private volatile boolean running;
    private String statusText = "Ready";
    private String trackTitle = "";
    private String trackArtist = "";
    private String trackAlbum = "";
    private boolean trackPlaying;
    private Bitmap artwork;

    static boolean isRunning() {
        ReceiverService s = instance;
        return s != null && s.running;
    }

    static String currentStatus() {
        ReceiverService s = instance;
        return s != null ? s.statusText : "Ready";
    }

    static void setListener(Listener l) {
        listener = l;
        final ReceiverService s = instance;
        if (l != null && s != null) {
            l.onStateChanged(s.running, s.statusText);
            l.onMediaChanged(s.trackTitle, s.trackArtist, s.trackAlbum, s.trackPlaying, s.artwork);
        }
    }

    static void sendMediaCommand(byte cmd) {
        ReceiverService s = instance;
        if (s != null && s.bridge != null) {
            s.bridge.sendCommand(cmd);
        }
    }

    private final AudioManager.OnAudioFocusChangeListener focusListener =
            new AudioManager.OnAudioFocusChangeListener() {
                public void onAudioFocusChange(int focusChange) {
                    Receiver r = receiver;
                    if (r == null) {
                        return;
                    }
                    if (focusChange == AudioManager.AUDIOFOCUS_LOSS
                            || focusChange == AudioManager.AUDIOFOCUS_LOSS_TRANSIENT) {
                        r.setMutedByFocus(true);
                    } else if (focusChange == AudioManager.AUDIOFOCUS_GAIN) {
                        r.setMutedByFocus(false);
                    }
                }
            };

    @Override
    public void onCreate() {
        super.onCreate();
        instance = this;
        audioManager = (AudioManager) getSystemService(Context.AUDIO_SERVICE);
        createNotificationChannel();
        initMediaSession();
        initLocks();
    }

    @Override
    public int onStartCommand(Intent intent, int flags, int startId) {
        String action = intent != null ? intent.getAction() : ACTION_START;
        if (ACTION_STOP.equals(action)) {
            stopReceiving();
            stopSelf();
            return START_NOT_STICKY;
        }
        if (ACTION_PREV.equals(action)) {
            sendMediaCommand(MediaBridge.CMD_PREV);
            return START_STICKY;
        }
        if (ACTION_PLAY_PAUSE.equals(action)) {
            sendMediaCommand(MediaBridge.CMD_PLAY_PAUSE);
            return START_STICKY;
        }
        if (ACTION_NEXT.equals(action)) {
            sendMediaCommand(MediaBridge.CMD_NEXT);
            return START_STICKY;
        }

        SharedPreferences prefs = getSharedPreferences(PREFS, MODE_PRIVATE);
        int port;
        if (intent != null && intent.hasExtra(EXTRA_PORT)) {
            port = intent.getIntExtra(EXTRA_PORT, 8080);
            prefs.edit().putString(KEY_PORT, Integer.toString(port)).apply();
        } else {
            try {
                port = Integer.parseInt(prefs.getString(KEY_PORT, "8080"));
            } catch (NumberFormatException e) {
                port = 8080;
            }
        }
        if (port < 1 || port > 65535) {
            port = 8080;
        }

        startForegroundCompat(buildNotification());
        if (!running) {
            startReceiving(port);
        }
        return START_STICKY;
    }

    @Override
    public IBinder onBind(Intent intent) {
        return null;
    }

    @Override
    public void onDestroy() {
        stopReceiving();
        if (mediaSession != null) {
            mediaSession.setActive(false);
            mediaSession.release();
            mediaSession = null;
        }
        recycleArtwork();
        if (instance == this) {
            instance = null;
        }
        super.onDestroy();
    }

    private void startReceiving(int port) {
        running = true;
        getSharedPreferences(PREFS, MODE_PRIVATE).edit().putBoolean(KEY_RUNNING, true).apply();
        requestAudioFocus();
        updateStatus("Listening for audio...");

        final Receiver[] self = new Receiver[1];
        self[0] = new Receiver(port, new Receiver.Callback() {
            public void status(final String text) {
                mainHandler.post(new Runnable() {
                    public void run() {
                        if (self[0] == receiver) {
                            updateStatus(text);
                        }
                    }
                });
            }

            public void audioActive(final boolean active) {
                mainHandler.post(new Runnable() {
                    public void run() {
                        if (self[0] == receiver) {
                            setLocksHeld(active);
                        }
                    }
                });
            }

            public void failed() {
                mainHandler.post(new Runnable() {
                    public void run() {
                        if (self[0] == receiver) {
                            stopReceiving();
                            stopSelf();
                        }
                    }
                });
            }
        });
        receiver = self[0];
        receiver.start();

        // Optional side-channel for artwork & playback controls on port + 1.
        if (port < 65535) {
            bridge = new MediaBridge(port + 1, new MediaBridge.Callback() {
                public void onMetadata(final String title, final String artist,
                                       final String album, final boolean playing) {
                    mainHandler.post(new Runnable() {
                        public void run() {
                            trackTitle = title;
                            trackArtist = artist;
                            trackAlbum = album;
                            trackPlaying = playing;
                            updateMediaSession();
                            updateNotification();
                            notifyMedia();
                        }
                    });
                }

                public void onArtwork(final Bitmap bmp) {
                    mainHandler.post(new Runnable() {
                        public void run() {
                            Bitmap prev = artwork;
                            artwork = bmp;
                            updateMediaSession();
                            updateNotification();
                            notifyMedia();
                            if (prev != null && prev != bmp && !prev.isRecycled()) {
                                prev.recycle();
                            }
                        }
                    });
                }
            });
            bridge.start();
        }
        if (mediaSession != null) {
            mediaSession.setActive(true);
            updateMediaSession();
        }
    }

    private void stopReceiving() {
        running = false;
        getSharedPreferences(PREFS, MODE_PRIVATE).edit().putBoolean(KEY_RUNNING, false).apply();
        setLocksHeld(false);
        abandonAudioFocus();
        if (bridge != null) {
            bridge.stop();
            bridge = null;
        }
        if (receiver != null) {
            receiver.stop();
            receiver = null;
        }
        trackTitle = "";
        trackArtist = "";
        trackAlbum = "";
        trackPlaying = false;
        Bitmap prev = artwork;
        artwork = null;
        if (mediaSession != null) {
            mediaSession.setActive(false);
        }
        updateStatus("Receiver stopped.");
        notifyMedia();
        if (prev != null && !prev.isRecycled()) {
            prev.recycle();
        }
    }

    private void recycleArtwork() {
        if (artwork != null) {
            if (!artwork.isRecycled()) {
                artwork.recycle();
            }
            artwork = null;
        }
    }

    private void updateStatus(String text) {
        statusText = text;
        updateNotification();
        Listener l = listener;
        if (l != null) {
            l.onStateChanged(running, statusText);
        }
    }

    private void notifyMedia() {
        Listener l = listener;
        if (l != null) {
            l.onMediaChanged(trackTitle, trackArtist, trackAlbum, trackPlaying, artwork);
        }
    }

    // ---- MediaSession & Notification ----

    private void initMediaSession() {
        mediaSession = new MediaSession(this, "Sonidex");
        mediaSession.setCallback(new MediaSession.Callback() {
            @Override
            public void onPlay() {
                sendMediaCommand(MediaBridge.CMD_PLAY_PAUSE);
            }

            @Override
            public void onPause() {
                sendMediaCommand(MediaBridge.CMD_PLAY_PAUSE);
            }

            @Override
            public void onSkipToNext() {
                sendMediaCommand(MediaBridge.CMD_NEXT);
            }

            @Override
            public void onSkipToPrevious() {
                sendMediaCommand(MediaBridge.CMD_PREV);
            }
        });
    }

    private void updateMediaSession() {
        if (mediaSession == null) {
            return;
        }
        long actions = PlaybackState.ACTION_PLAY_PAUSE
                | PlaybackState.ACTION_PLAY
                | PlaybackState.ACTION_PAUSE
                | PlaybackState.ACTION_SKIP_TO_NEXT
                | PlaybackState.ACTION_SKIP_TO_PREVIOUS;
        int state = trackPlaying ? PlaybackState.STATE_PLAYING : PlaybackState.STATE_PAUSED;
        if (trackTitle.isEmpty() && running) {
            state = PlaybackState.STATE_PLAYING;
        }
        mediaSession.setPlaybackState(new PlaybackState.Builder()
                .setActions(actions)
                .setState(state, PlaybackState.PLAYBACK_POSITION_UNKNOWN, 1.0f)
                .build());

        MediaMetadata.Builder meta = new MediaMetadata.Builder()
                .putString(MediaMetadata.METADATA_KEY_TITLE,
                        trackTitle.isEmpty() ? "Sonidex Audio Stream" : trackTitle)
                .putString(MediaMetadata.METADATA_KEY_ARTIST,
                        trackArtist.isEmpty() ? statusText : trackArtist)
                .putString(MediaMetadata.METADATA_KEY_ALBUM, trackAlbum);
        if (artwork != null && !artwork.isRecycled()) {
            meta.putBitmap(MediaMetadata.METADATA_KEY_ALBUM_ART, artwork);
        }
        mediaSession.setMetadata(meta.build());
    }

    private void createNotificationChannel() {
        if (Build.VERSION.SDK_INT >= 26) {
            NotificationChannel ch = new NotificationChannel(
                    CHANNEL_ID, "Audio Receiver", NotificationManager.IMPORTANCE_LOW);
            ch.setDescription("Keeps PC audio streaming alive in the background");
            ch.setShowBadge(false);
            ch.setSound(null, null);
            NotificationManager nm = (NotificationManager) getSystemService(Context.NOTIFICATION_SERVICE);
            if (nm != null) {
                nm.createNotificationChannel(ch);
            }
        }
    }

    private PendingIntent serviceActionIntent(String action, int reqCode) {
        Intent i = new Intent(this, ReceiverService.class).setAction(action);
        int flags = PendingIntent.FLAG_UPDATE_CURRENT;
        if (Build.VERSION.SDK_INT >= 23) {
            flags |= PendingIntent.FLAG_IMMUTABLE;
        }
        return PendingIntent.getService(this, reqCode, i, flags);
    }

    private Notification buildNotification() {
        Intent open = new Intent(this, MainActivity.class);
        int piFlags = PendingIntent.FLAG_UPDATE_CURRENT;
        if (Build.VERSION.SDK_INT >= 23) {
            piFlags |= PendingIntent.FLAG_IMMUTABLE;
        }
        PendingIntent contentIntent = PendingIntent.getActivity(this, 0, open, piFlags);

        String title = trackTitle.isEmpty() ? "Sonidex Receiver" : trackTitle;
        String text = trackArtist.isEmpty() ? statusText : trackArtist;

        Notification.Builder b = Build.VERSION.SDK_INT >= 26
                ? new Notification.Builder(this, CHANNEL_ID)
                : new Notification.Builder(this);

        int iconRes = getApplicationInfo().icon;
        b.setSmallIcon(iconRes != 0 ? iconRes : android.R.drawable.ic_media_play)
                .setContentTitle(title)
                .setContentText(text)
                .setContentIntent(contentIntent)
                .setOngoing(true)
                .setOnlyAlertOnce(true)
                .setVisibility(Notification.VISIBILITY_PUBLIC)
                .addAction(android.R.drawable.ic_media_previous, "Previous",
                        serviceActionIntent(ACTION_PREV, 1))
                .addAction(trackPlaying ? android.R.drawable.ic_media_pause : android.R.drawable.ic_media_play,
                        trackPlaying ? "Pause" : "Play",
                        serviceActionIntent(ACTION_PLAY_PAUSE, 2))
                .addAction(android.R.drawable.ic_media_next, "Next",
                        serviceActionIntent(ACTION_NEXT, 3))
                .addAction(android.R.drawable.ic_menu_close_clear_cancel, "Stop",
                        serviceActionIntent(ACTION_STOP, 4));

        if (artwork != null && !artwork.isRecycled()) {
            b.setLargeIcon(artwork);
        }
        if (mediaSession != null) {
            b.setStyle(new Notification.MediaStyle()
                    .setMediaSession(mediaSession.getSessionToken())
                    .setShowActionsInCompactView(0, 1, 2));
        }
        return b.build();
    }

    private void startForegroundCompat(Notification n) {
        if (Build.VERSION.SDK_INT >= 29) {
            startForeground(NOTIF_ID, n, ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PLAYBACK);
        } else {
            startForeground(NOTIF_ID, n);
        }
    }

    private void updateNotification() {
        if (!running) {
            return;
        }
        NotificationManager nm = (NotificationManager) getSystemService(Context.NOTIFICATION_SERVICE);
        if (nm != null) {
            nm.notify(NOTIF_ID, buildNotification());
        }
    }

    // ---- AudioFocus ----

    @SuppressWarnings("deprecation")
    private void requestAudioFocus() {
        if (audioManager == null) {
            return;
        }
        if (Build.VERSION.SDK_INT >= 26) {
            focusRequest = new AudioFocusRequest.Builder(AudioManager.AUDIOFOCUS_GAIN)
                    .setAudioAttributes(new AudioAttributes.Builder()
                            .setUsage(AudioAttributes.USAGE_MEDIA)
                            .setContentType(AudioAttributes.CONTENT_TYPE_MUSIC)
                            .build())
                    .setAcceptsDelayedFocusGain(true)
                    .setOnAudioFocusChangeListener(focusListener)
                    .build();
            audioManager.requestAudioFocus(focusRequest);
        } else {
            audioManager.requestAudioFocus(focusListener,
                    AudioManager.STREAM_MUSIC, AudioManager.AUDIOFOCUS_GAIN);
        }
    }

    @SuppressWarnings("deprecation")
    private void abandonAudioFocus() {
        if (audioManager == null) {
            return;
        }
        if (Build.VERSION.SDK_INT >= 26 && focusRequest != null) {
            audioManager.abandonAudioFocusRequest(focusRequest);
            focusRequest = null;
        } else {
            audioManager.abandonAudioFocus(focusListener);
        }
    }

    // ---- WakeLock / WifiLock (held only while audio is actively playing) ----

    @SuppressWarnings("deprecation")
    private void initLocks() {
        PowerManager pm = (PowerManager) getSystemService(Context.POWER_SERVICE);
        if (pm != null) {
            wakeLock = pm.newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "sonidex:audio");
            wakeLock.setReferenceCounted(false);
        }
        WifiManager wm = (WifiManager) getApplicationContext().getSystemService(Context.WIFI_SERVICE);
        if (wm != null) {
            int mode = Build.VERSION.SDK_INT >= 29
                    ? WifiManager.WIFI_MODE_FULL_LOW_LATENCY
                    : WifiManager.WIFI_MODE_FULL_HIGH_PERF;
            wifiLock = wm.createWifiLock(mode, "sonidex:wifi");
            wifiLock.setReferenceCounted(false);
        }
    }

    private void setLocksHeld(boolean hold) {
        try {
            if (wakeLock != null) {
                if (hold && !wakeLock.isHeld()) {
                    wakeLock.acquire();
                } else if (!hold && wakeLock.isHeld()) {
                    wakeLock.release();
                }
            }
            if (wifiLock != null) {
                if (hold && !wifiLock.isHeld()) {
                    wifiLock.acquire();
                } else if (!hold && wifiLock.isHeld()) {
                    wifiLock.release();
                }
            }
        } catch (RuntimeException ignored) {
        }
    }
}
