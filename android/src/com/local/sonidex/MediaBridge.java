package com.local.sonidex;

import android.graphics.Bitmap;
import android.graphics.BitmapFactory;

import org.json.JSONException;
import org.json.JSONObject;

import java.io.Closeable;
import java.io.DataInputStream;
import java.io.EOFException;
import java.io.IOException;
import java.io.OutputStream;
import java.net.InetSocketAddress;
import java.net.ServerSocket;
import java.net.Socket;

/**
 * Lightweight side-channel TCP server (audio port + 1) for media metadata,
 * album artwork, and remote playback control commands (Prev / Play-Pause / Next).
 *
 * Frame format (desktop -> phone):
 *   byte type
 *   int32 big-endian payload length (0 for type 0x03)
 *   byte[length] payload
 *     0x01: UTF-8 JSON {title, artist, album, playing}
 *     0x02: JPEG/PNG artwork bytes (decoded capped to 256x256 RGB_565)
 *     0x03: clear artwork
 *
 * Commands (phone -> desktop): single byte
 *   0x10: Play/Pause
 *   0x11: Next
 *   0x12: Previous
 */
final class MediaBridge {
    static final byte CMD_PLAY_PAUSE = 0x10;
    static final byte CMD_NEXT = 0x11;
    static final byte CMD_PREV = 0x12;

    private static final byte TYPE_META = 0x01;
    private static final byte TYPE_ART = 0x02;
    private static final byte TYPE_CLEAR_ART = 0x03;

    private static final int MAX_META_BYTES = 16 * 1024;
    private static final int MAX_ART_BYTES = 512 * 1024;
    private static final int MAX_ART_DIM = 256;

    interface Callback {
        void onMetadata(String title, String artist, String album, boolean playing);
        void onArtwork(Bitmap bitmap); // null means clear
    }

    private final int port;
    private final Callback callback;
    private volatile boolean stopped;

    private ServerSocket server;
    private Socket activeConn;
    private OutputStream activeOut;
    private final Object sendLock = new Object();

    MediaBridge(int port, Callback callback) {
        this.port = port;
        this.callback = callback;
    }

    void start() {
        new Thread(new Runnable() {
            public void run() {
                serve();
            }
        }, "sonidex-ctrl").start();
    }

    void stop() {
        stopped = true;
        synchronized (this) {
            closeQuietly(server);
            closeQuietly(activeConn);
            activeConn = null;
            activeOut = null;
        }
    }

    void sendCommand(final byte cmd) {
        final OutputStream out;
        synchronized (this) {
            out = activeOut;
        }
        if (out == null) {
            return;
        }
        new Thread(new Runnable() {
            public void run() {
                synchronized (sendLock) {
                    try {
                        out.write(cmd);
                        out.flush();
                    } catch (IOException ignored) {
                    }
                }
            }
        }, "sonidex-cmd").start();
    }

    private void serve() {
        ServerSocket ss = null;
        try {
            ss = new ServerSocket();
            ss.setReuseAddress(true);
            ss.bind(new InetSocketAddress(port));
            synchronized (this) {
                if (stopped) {
                    closeQuietly(ss);
                    return;
                }
                server = ss;
            }
            while (!stopped) {
                Socket s;
                try {
                    s = ss.accept();
                } catch (IOException e) {
                    if (stopped) {
                        return;
                    }
                    break;
                }
                handleClient(s);
            }
        } catch (IOException ignored) {
            // Side-channel is optional; audio playback continues uninterrupted.
        } finally {
            closeQuietly(ss);
        }
    }

    private void handleClient(Socket s) {
        synchronized (this) {
            closeQuietly(activeConn);
            if (stopped) {
                closeQuietly(s);
                return;
            }
            activeConn = s;
        }
        try {
            s.setTcpNoDelay(true);
            OutputStream out = s.getOutputStream();
            synchronized (this) {
                activeOut = out;
            }
            DataInputStream in = new DataInputStream(s.getInputStream());
            while (!stopped) {
                int type = in.read();
                if (type < 0) {
                    break;
                }
                int len = in.readInt();
                if (len < 0) {
                    break;
                }
                if (type == TYPE_META) {
                    if (len > MAX_META_BYTES) {
                        break;
                    }
                    byte[] data = new byte[len];
                    in.readFully(data);
                    parseMeta(data);
                } else if (type == TYPE_ART) {
                    if (len > MAX_ART_BYTES) {
                        // Drain oversized payload safely instead of allocating.
                        long skipped = 0;
                        while (skipped < len) {
                            long n = in.skip(len - skipped);
                            if (n <= 0) {
                                if (in.read() < 0) {
                                    return;
                                }
                                n = 1;
                            }
                            skipped += n;
                        }
                        continue;
                    }
                    byte[] data = new byte[len];
                    in.readFully(data);
                    Bitmap bmp = decodeCapped(data);
                    if (bmp != null) {
                        callback.onArtwork(bmp);
                    }
                } else if (type == TYPE_CLEAR_ART) {
                    if (len > 0) {
                        in.skipBytes(len);
                    }
                    callback.onArtwork(null);
                } else {
                    break;
                }
            }
        } catch (EOFException ignored) {
        } catch (IOException ignored) {
        } finally {
            synchronized (this) {
                if (activeConn == s) {
                    activeConn = null;
                    activeOut = null;
                }
            }
            closeQuietly(s);
        }
    }

    private void parseMeta(byte[] data) {
        try {
            JSONObject obj = new JSONObject(new String(data, "UTF-8"));
            String title = obj.optString("title", "");
            String artist = obj.optString("artist", "");
            String album = obj.optString("album", "");
            boolean playing = obj.optBoolean("playing", true);
            callback.onMetadata(title, artist, album, playing);
        } catch (JSONException | java.io.UnsupportedEncodingException ignored) {
        }
    }

    private static Bitmap decodeCapped(byte[] data) {
        BitmapFactory.Options opts = new BitmapFactory.Options();
        opts.inJustDecodeBounds = true;
        BitmapFactory.decodeByteArray(data, 0, data.length, opts);
        if (opts.outWidth <= 0 || opts.outHeight <= 0) {
            return null;
        }
        int sample = 1;
        while ((opts.outWidth / sample) > MAX_ART_DIM * 2 || (opts.outHeight / sample) > MAX_ART_DIM * 2) {
            sample *= 2;
        }
        opts.inJustDecodeBounds = false;
        opts.inSampleSize = sample;
        opts.inPreferredConfig = Bitmap.Config.RGB_565; // Half the RAM of ARGB_8888
        Bitmap raw = BitmapFactory.decodeByteArray(data, 0, data.length, opts);
        if (raw == null) {
            return null;
        }
        if (raw.getWidth() > MAX_ART_DIM || raw.getHeight() > MAX_ART_DIM) {
            float scale = Math.min((float) MAX_ART_DIM / raw.getWidth(), (float) MAX_ART_DIM / raw.getHeight());
            int w = Math.max(1, Math.round(raw.getWidth() * scale));
            int h = Math.max(1, Math.round(raw.getHeight() * scale));
            Bitmap scaled = Bitmap.createScaledBitmap(raw, w, h, true);
            if (scaled != raw) {
                raw.recycle();
            }
            return scaled;
        }
        return raw;
    }

    private static void closeQuietly(Closeable c) {
        if (c != null) {
            try {
                c.close();
            } catch (IOException ignored) {
            }
        }
    }
}
