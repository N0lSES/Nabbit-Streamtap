# Nabbit Streamtap

Part of [Nabbit](https://github.com/N0lSES/Nabbit). A VST3 plugin for Windows that lets **Discord Go Live** (or OBS) hear your DAW while the DAW uses ASIO.

Put it on your master. Audio passes through unchanged, and as soon as the plugin loads, a copy plays on a
Windows output device. There's nothing to set up and nothing to press. Its window, drawn in Nabbit's style,
only shows what it's doing: the output device, LIVE / STANDBY, the delay and the signal.

**Why it's needed:** with ASIO, the DAW talks straight to your audio interface and skips Windows. Discord's
Go Live only hears sound the shared app plays through Windows, so it gets silence. Streamtap plays the sound
through Windows from inside the DAW, so Discord treats it as the DAW's own audio.

## Install

**From Nabbit** (0.9 or later): Toolbox → **Apps** → Nabbit Streamtap → Install. It keeps it up to date, too.

**By hand:**

1. Download `Nabbit-Streamtap-win64.zip` from [Releases](https://github.com/N0lSES/Nabbit-Streamtap/releases/latest).
2. Close your DAW, unzip, and copy the whole `Nabbit Streamtap.vst3` folder to
   `C:\Program Files\Common Files\VST3\`.
3. In FL Studio: Options → Manage plugins → Find installed plugins. It shows up as **Nabbit Streamtap**.

## Use (FL Studio)

1. Load Nabbit Streamtap in the **last** slot of the **Master** mixer track.
2. In the plugin's wrapper settings, leave **Make bridged** off. Discord listens to the FL Studio process, and a
   bridged plugin runs in a separate process.
3. In Discord, start Go Live, pick **FL Studio**, and make sure Sound is on.

Save it in your default template so every project already has it.

## The window

| | |
|---|---|
| **LIVE** | Sound is going out to the device. |
| **STANDBY** | The device is open but the DAW is sending silence. |
| **NO DEVICE** | The device can't be opened. It retries every 2 seconds; the red line says why. |
| **OFF** | The plugin is switched off, or the DAW is exporting. |
| **DEVICE.TXT** | Opens the file that picks the output device, in Notepad. |

## Which output it plays to

You don't have to choose. It picks the first of these that exists:

1. **CABLE Input** (VB-CABLE, free from vb-audio.com): silent by default. Recommended.
2. **Voicemeeter Input**: the first virtual strip in Voicemeeter. Turn off all of that strip's bus buttons
   (A1–A5, B1–B3) so nothing hears it except Discord.
3. The Windows default output (you'll hear the DAW twice, slightly delayed).

To force a device, press **DEVICE.TXT** (or open `%APPDATA%\Nabbit\Streamtap\device.txt`) and write part of the
device's name on a line without `#`, or the word `default`. It switches
over within a second or two. Nabbit's **Apps** page can do this for you, from a list.
`%APPDATA%\Nabbit\Streamtap\status.txt` keeps the last full status message.

## Details

- About 20–100 ms of delay, depending on your DAW buffer size. Discord's own delay is far bigger.
- The DAW and the output device run on separate clocks. Streamtap corrects for the drift with a tiny speed
  change (at most 0.5 %), so there are no clicks or growing delay.
- If the device disappears (Voicemeeter restarted, cable unplugged), it reconnects by itself.
- Nothing plays during an export, as long as the DAW reports it as offline rendering.
- Stereo or mono, 32- or 64-bit. VST3 only. The window follows Windows display scaling when the DAW asks it to.

## Build

GitHub builds it on every push (see `.github/workflows/build.yml`). The run also
renders the window to PNGs (artifact *Nabbit-Streamtap-screenshots*). A new version
number in `CMakeLists.txt`, with its section in `CHANGELOG.md`, is released by itself.

By hand, with Visual Studio 2022 and CMake 3.25 or later:

    cmake -S . -B b -G "Visual Studio 17 2022" -A x64
    cmake --build b --config Release --target NabbitStreamtap validator ring_test paint_test

CMake downloads the VST3 SDK (MIT licence), or reuses Nabbit vsthost's copy with
`-DVST3_SDK_ROOT=<Nabbit>/vsthost/vst3sdk`. The letters (IBM VGA from The Ultimate Oldschool
PC Font Pack by VileR, CC BY-SA 4.0, see `assets/fonts/IBMVGA-LICENSE.txt`) and the picture behind them are Nabbit's, kept in `assets/`,
and are built into the plugin.

| File | What it does |
|---|---|
| `source/plugin.cpp` | The VST3 plugin: passes audio through, feeds the output, links the window to its instance |
| `source/output_wasapi.cpp` | Picks the device and plays to it (WASAPI shared mode), retries, writes status.txt |
| `source/ring.h` | Lock-free queue and the clock-drift reader |
| `source/editor_win.cpp` | The window: timer, meters, DEVICE.TXT button, display scaling |
| `source/editor_paint.cpp` | Draws the window in Nabbit's style (GDI+) |
| `test/` | Ring buffer tests and the window renderer |

## License

GPL-3.0-or-later, like [Nabbit](https://github.com/N0lSES/Nabbit) (see `LICENSE`). VST is a registered trademark of Steinberg Media
Technologies GmbH.
