# Sonidex

Sonidex is an ultra-low-latency desktop-to-Android audio bridge that streams uncompressed 16-bit 48 kHz stereo PCM audio directly to your mobile device, with ~10–15 ms latency over a physical USB connection using automated ADB tunneling.

Wireless ADB and direct WiFi connections are also supported for cable-free setups, at the cost of some added latency and jitter compared to USB.

The Linux and Windows builds are the **streamer** (capture system audio and send it). The Android build is the **receiver** (listen and play it).
---

### Screenshots
To be updated soon
---

### Features
* **Zero Terminal Setup:** GUI-based; automatically discovers connected devices and provisions ADB tunnels behind the scenes.
* **Lossless PCM:** Raw 48 kHz stereo streaming without compression overhead or fidelity loss.
* **Native, ultra-light UI on every platform — no GPU toolkit:**
  * **Linux (Qt6):** C++17 **Qt6 Widgets** streamer (`desktop-qt/`). Pure CPU-rendered (no QML, QtQuick, OpenGL, or Vulkan), event-driven with zero idle timers, dynamic `libpulse-simple.so.0` loading, and MPRIS2 artwork/media control sync.
  * **Linux (Go fallback):** pure-Go software-rendered toolkit for Wayland/X11, plus the Bubble Tea TUI.
  * **Windows:** plain Win32 controls (visual styles, per-monitor DPI) plus a GDI patchbay.
  * **Android:** stock `android.widget` views in a tiny APK (no AppCompat, Kotlin, or Gradle) backed by a `mediaPlayback` foreground service (`MediaSession` + `Notification.MediaStyle`) so playback stays alive in the background on low-RAM phones.
* **Terminal UI option:** An alternative to the GUI — a [Bubble Tea](https://github.com/charmbracelet/bubbletea)-based TUI streamer for Linux that talks to the same backend, with no GUI toolkit dependency. It opens in its own full-screen terminal window (alternate screen, like vim or htop), adapts to the window size and puts your terminal back as it was when you quit.
* **Small RAM Footprint:** Efficient Go-based runtime and no UI toolkit runtime on top of it.
---

### Downloads
Grab the binary for your platform — no local Go toolchain or compiling needed.
* `sonidex-windows-amd64.exe`: GUI streamer, run on Windows.
* `sonidex-qt-linux-amd64`: ultra-lightweight Qt6 Widgets streamer for Linux (CPU-only, MPRIS2 media sync).
* `sonidex-linux-amd64`: GUI streamer for Linux. A single binary for both Wayland and Xorg/XLibre sessions (Wayland is used when `WAYLAND_DISPLAY` is set, otherwise X11).
* `sonidex-tui-linux-amd64`: terminal streamer for Linux — same streaming backend, no GUI at all.
* `Sonidex.apk`: receiver (native Android app, Android 6.0+), install on the Android phone.
---

### Prerequisites
* **Host PC:** `adb` (Android Debug Bridge) installed in system `$PATH`.
* **Android:** Enable **USB Debugging** in *Developer Options*.
* **Linux hosts:** PulseAudio or PipeWire (with its Pulse shim) running, with a `Monitor of ...` source available for your output device — this is what loopback capture reads from. Check with `pactl list sources short`. Plain ALSA-only setups with no Pulse/PipeWire server aren't supported for loopback capture. musl-based distros (e.g. Alpine) need a glibc compat layer (such as `gcompat`) to run the prebuilt binary, or should build from source.
---

### Windows audio routing (patchbay)
On Windows the streamer has an **Audio routing (patchbay)…** button, the counterpart of routing in Helvum/PipeWire. Apps with an audio session appear on the left, **Sonidex → Phone** on the right. Drag from an app's port to Sonidex (or click the port) to stream only that app; click a cable to remove it.
* Default is **System (all apps)**, as before. Linking an app replaces the system link and vice versa, so audio is never doubled.
* Per-app capture uses WASAPI process loopback and needs Windows 10 2004+ or Windows 11. The app keeps playing on the PC speakers too.
---

### Usage
1. Connect your Android phone to the PC via USB.
2. Launch **Sonidex Receiver** on Android and tap **Start Receiving**.
3. Launch **Sonidex Streamer** on the PC, pick your phone under **Android Target Device** (use **Refresh Devices** if the list is empty), and tap **Start Streaming**.
---

### Linux GUI notes
* **Backend:** chosen automatically; force one with `SONIDEX_BACKEND=wayland` or `SONIDEX_BACKEND=x11`.
* **Scale:** X11 follows `Xft.dpi`, Wayland follows the output scale (whole numbers). Override with `SONIDEX_SCALE=1.5`. `SONIDEX_THEME=light` switches to the light palette (dark by default).
* **Wayland keyboard input** loads `libxkbcommon.so.0` at run time (present on any Wayland system); without it only Tab/Enter/arrows/Backspace work. Window borders come from the compositor (server-side decorations).
* The old *Disable GPU* checkbox and `SONIDEX_NO_GPU` are gone: the UI never uses the GPU.
* There is no clipboard support in the entry fields yet, so type addresses rather than pasting them.
---

### Power / battery
Every capture period wakes the audio server, this process and the network stack, so the period size is the main battery lever on a laptop.
* **Latency / power profile** (GUI dropdown, `l` in the TUI): *Low latency* (10 ms, default), *Balanced* (20 ms), *Battery saver* (40 ms). `SONIDEX_PERIOD_FRAMES` still overrides it.
* **Pause sending while silent** (GUI checkbox, `s` in the TUI, `SONIDEX_SILENCE_SUPPRESS=0` to disable): after ~0.75 s of digital silence nothing is sent until sound resumes, so the WiFi radio/USB link can idle. The receiver needs no changes.
* The GUIs are event-driven (no render loop), so an idle window costs nothing; the TUI is still the lightest option on battery.
---

### Android background playback & media controls
The Android receiver runs inside a `mediaPlayback` foreground service (`ReceiverService`) with `AudioFocus`, `THREAD_PRIORITY_URGENT_AUDIO`, and conditional `WakeLock`/`WifiLock` (held only while audio is actively playing). It stays alive when the app is backgrounded or swiped from Recents, even on low-end phones.
* **No visualizer:** removed to keep RAM, CPU, and APK size minimal.
* **Artwork & playback controls:** optional TCP side-channel on `port + 1` (default `8081`, automatically forwarded over ADB by `sonidex-qt`). Receives track metadata (`0x01`), capped 256×256 artwork (`0x02`, decoded as `RGB_565`), and clear-artwork (`0x03`). Sends 1-byte **Play/Pause (`0x10`)**, **Next (`0x11`)**, and **Previous (`0x12`)** commands back from the app, notification shade, lock screen, or headset buttons to the desktop MPRIS2 player.
* **Battery optimization:** tap **Battery Settings (Prevent Kill)** in the app to exempt Sonidex on aggressive OEM battery savers.

### Building the Qt6 desktop streamer (`desktop-qt/`)
```bash
sudo apt install cmake g++ qt6-base-dev
cmake -S desktop-qt -B desktop-qt/build -DCMAKE_BUILD_TYPE=Release
cmake --build desktop-qt/build -j$(nproc)
./desktop-qt/build/sonidex-qt
```
Requires `libpulse-simple.so.0` (PulseAudio or PipeWire Pulse shim) at runtime only — no Pulse/ALSA `-dev` headers needed to build.
---

### Credits
* Linux windowing: [go-wayland](https://github.com/rajveermalviya/go-wayland) (BSD), [jezek/xgb](https://github.com/jezek/xgb) (BSD), Go fonts via [golang.org/x/image](https://pkg.go.dev/golang.org/x/image) (BSD-3)
* TUI Framework: [Bubble Tea](https://github.com/charmbracelet/bubbletea), [Bubbles](https://github.com/charmbracelet/bubbles), [Lip Gloss](https://github.com/charmbracelet/lipgloss) (MIT)
* Audio Backend: [malgo / miniaudio](https://github.com/gen2brain/malgo) (MIT)
