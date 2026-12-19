package com.local.sonidex;

import android.Manifest;
import android.app.Activity;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.graphics.Bitmap;
import android.graphics.Typeface;
import android.os.Build;
import android.os.Bundle;
import android.provider.Settings;
import android.text.InputFilter;
import android.text.InputType;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.View;
import android.widget.Button;
import android.widget.EditText;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

/**
 * Ultra-lightweight UI built purely with stock android.widget views (no
 * AppCompat, Kotlin, visualizer, or layout inflation). Audio reception lives
 * inside ReceiverService so closing this Activity never stops playback.
 */
public class MainActivity extends Activity implements ReceiverService.Listener {
    private static final int REQ_NOTIF = 1001;

    private EditText portEdit;
    private TextView status;
    private Button toggleBtn;

    private LinearLayout mediaCard;
    private ImageView artView;
    private TextView trackTitleView;
    private TextView trackArtistView;
    private Button playPauseBtn;

    private int dp(int v) {
        return Math.round(TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_DIP, v,
                getResources().getDisplayMetrics()));
    }

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        setTitle("Sonidex Receiver");

        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setPadding(dp(24), dp(24), dp(24), dp(24));

        TextView title = new TextView(this);
        title.setText("Sonidex Receiver");
        title.setTextSize(TypedValue.COMPLEX_UNIT_SP, 22);
        title.setTypeface(Typeface.DEFAULT_BOLD);
        title.setGravity(Gravity.CENTER_HORIZONTAL);
        root.addView(title, new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT));

        TextView portLabel = new TextView(this);
        portLabel.setText("Port (control channel uses port + 1):");
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT);
        lp.topMargin = dp(20);
        root.addView(portLabel, lp);

        portEdit = new EditText(this);
        portEdit.setInputType(InputType.TYPE_CLASS_NUMBER);
        portEdit.setSingleLine(true);
        portEdit.setFilters(new InputFilter[]{new InputFilter.LengthFilter(5)});
        portEdit.setText(getSharedPreferences(ReceiverService.PREFS, MODE_PRIVATE)
                .getString(ReceiverService.KEY_PORT, "8080"));
        root.addView(portEdit, new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT));

        status = new TextView(this);
        status.setText("Ready");
        lp = new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT);
        lp.topMargin = dp(12);
        root.addView(status, lp);

        toggleBtn = new Button(this);
        toggleBtn.setText("Start Receiving");
        toggleBtn.setOnClickListener(new View.OnClickListener() {
            public void onClick(View v) {
                toggle();
            }
        });
        lp = new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT);
        lp.topMargin = dp(8);
        root.addView(toggleBtn, lp);

        // Now Playing artwork + media controls (hidden until metadata arrives)
        mediaCard = new LinearLayout(this);
        mediaCard.setOrientation(LinearLayout.VERTICAL);
        mediaCard.setGravity(Gravity.CENTER_HORIZONTAL);
        mediaCard.setVisibility(View.GONE);
        lp = new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT);
        lp.topMargin = dp(24);
        root.addView(mediaCard, lp);

        artView = new ImageView(this);
        artView.setScaleType(ImageView.ScaleType.CENTER_CROP);
        artView.setVisibility(View.GONE);
        LinearLayout.LayoutParams artLp = new LinearLayout.LayoutParams(dp(180), dp(180));
        artLp.gravity = Gravity.CENTER_HORIZONTAL;
        mediaCard.addView(artView, artLp);

        trackTitleView = new TextView(this);
        trackTitleView.setTextSize(TypedValue.COMPLEX_UNIT_SP, 17);
        trackTitleView.setTypeface(Typeface.DEFAULT_BOLD);
        trackTitleView.setGravity(Gravity.CENTER_HORIZONTAL);
        lp = new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT);
        lp.topMargin = dp(12);
        mediaCard.addView(trackTitleView, lp);

        trackArtistView = new TextView(this);
        trackArtistView.setTextSize(TypedValue.COMPLEX_UNIT_SP, 14);
        trackArtistView.setGravity(Gravity.CENTER_HORIZONTAL);
        lp = new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT);
        lp.topMargin = dp(4);
        mediaCard.addView(trackArtistView, lp);

        LinearLayout btnRow = new LinearLayout(this);
        btnRow.setOrientation(LinearLayout.HORIZONTAL);
        btnRow.setGravity(Gravity.CENTER);
        lp = new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT);
        lp.topMargin = dp(12);
        mediaCard.addView(btnRow, lp);

        Button prevBtn = new Button(this);
        prevBtn.setText("Prev");
        prevBtn.setOnClickListener(new View.OnClickListener() {
            public void onClick(View v) {
                ReceiverService.sendMediaCommand(MediaBridge.CMD_PREV);
            }
        });
        btnRow.addView(prevBtn, new LinearLayout.LayoutParams(
                0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f));

        playPauseBtn = new Button(this);
        playPauseBtn.setText("Play / Pause");
        playPauseBtn.setOnClickListener(new View.OnClickListener() {
            public void onClick(View v) {
                ReceiverService.sendMediaCommand(MediaBridge.CMD_PLAY_PAUSE);
            }
        });
        btnRow.addView(playPauseBtn, new LinearLayout.LayoutParams(
                0, LinearLayout.LayoutParams.WRAP_CONTENT, 1.4f));

        Button nextBtn = new Button(this);
        nextBtn.setText("Next");
        nextBtn.setOnClickListener(new View.OnClickListener() {
            public void onClick(View v) {
                ReceiverService.sendMediaCommand(MediaBridge.CMD_NEXT);
            }
        });
        btnRow.addView(nextBtn, new LinearLayout.LayoutParams(
                0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f));

        Button batteryBtn = new Button(this);
        batteryBtn.setText("Battery Settings (Prevent Kill)");
        batteryBtn.setOnClickListener(new View.OnClickListener() {
            public void onClick(View v) {
                try {
                    startActivity(new Intent(Settings.ACTION_IGNORE_BATTERY_OPTIMIZATION_SETTINGS));
                } catch (RuntimeException ignored) {
                }
            }
        });
        lp = new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT);
        lp.topMargin = dp(24);
        root.addView(batteryBtn, lp);

        ScrollView scroll = new ScrollView(this);
        scroll.setFillViewport(true);
        scroll.addView(root);
        setContentView(scroll);
    }

    @Override
    protected void onStart() {
        super.onStart();
        ReceiverService.setListener(this);
    }

    @Override
    protected void onStop() {
        ReceiverService.setListener(null);
        // Drop reference so recycled bitmaps never stay pinned by an inactive ImageView.
        artView.setImageDrawable(null);
        super.onStop();
    }

    private void toggle() {
        if (ReceiverService.isRunning()) {
            Intent stop = new Intent(this, ReceiverService.class)
                    .setAction(ReceiverService.ACTION_STOP);
            startService(stop);
            return;
        }
        int port;
        try {
            port = Integer.parseInt(portEdit.getText().toString().trim());
        } catch (NumberFormatException e) {
            port = 8080;
        }
        if (port < 1 || port > 65535) {
            status.setText("Port must be 1-65535.");
            return;
        }
        getSharedPreferences(ReceiverService.PREFS, MODE_PRIVATE)
                .edit().putString(ReceiverService.KEY_PORT, Integer.toString(port)).apply();

        if (Build.VERSION.SDK_INT >= 33
                && checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS)
                != PackageManager.PERMISSION_GRANTED) {
            requestPermissions(new String[]{Manifest.permission.POST_NOTIFICATIONS}, REQ_NOTIF);
        }

        Intent start = new Intent(this, ReceiverService.class)
                .setAction(ReceiverService.ACTION_START)
                .putExtra(ReceiverService.EXTRA_PORT, port);
        if (Build.VERSION.SDK_INT >= 26) {
            startForegroundService(start);
        } else {
            startService(start);
        }
    }

    public void onStateChanged(boolean running, String statusText) {
        status.setText(statusText);
        toggleBtn.setText(running ? "Stop Receiving" : "Start Receiving");
    }

    public void onMediaChanged(String title, String artist, String album,
                               boolean playing, Bitmap artwork) {
        boolean hasMeta = (title != null && !title.isEmpty())
                || (artist != null && !artist.isEmpty())
                || (artwork != null && !artwork.isRecycled());
        if (!hasMeta) {
            artView.setImageDrawable(null);
            mediaCard.setVisibility(View.GONE);
            return;
        }
        mediaCard.setVisibility(View.VISIBLE);
        trackTitleView.setText(title == null ? "" : title);
        String sub = artist == null ? "" : artist;
        if (album != null && !album.isEmpty()) {
            sub = sub.isEmpty() ? album : sub + " — " + album;
        }
        trackArtistView.setText(sub);
        trackArtistView.setVisibility(sub.isEmpty() ? View.GONE : View.VISIBLE);
        playPauseBtn.setText(playing ? "Pause" : "Play");

        if (artwork != null && !artwork.isRecycled()) {
            artView.setImageBitmap(artwork);
            artView.setVisibility(View.VISIBLE);
        } else {
            artView.setImageDrawable(null);
            artView.setVisibility(View.GONE);
        }
    }
}
