# Sublime7

**A free true stereo and surround convolution reverb with Weave**, VST3 and CLAP (plus AU on macOS), for Linux, macOS and Windows.

![Sublime7](docs/img/sublime7.png)

**[Website](https://chmaha.github.io/sublime7/)** · **[PDF manual](https://chmaha.github.io/sublime7/Sublime7-Manual.pdf)**

**Weave: convolution that is never the same twice.** Plain convolution freezes one moment of a reverb. Every program here has eight takes that differ slightly. Weave moves between them, early reflections and tail together, crossfading to a random one each second. Held notes gain a faint shimmer; level and tone stay put. Always on; Low CPU turns it off.

Sublime7 plays 221 true stereo programs in eleven banks, from halls, plates, rooms and chambers to the second banks and Nonlin. They come from either of two sources, with the same names and controls:

- **[Vapor7](https://chmaha.github.io/vapor/)**, included: programs modelled on the Bricasti M7. Every sample is generated when you choose a program; there are no recordings inside. The models are fitted to measurements of existing captures.
- **The free [LiquidSonics](https://www.liquidsonics.com/) captures of the Bricasti M7**, a separate download. When they are there, Sublime7 plays them; the gear menu switches.

Choosing a program sets the controls to its factory values, and you can reshape it from there:

- **Decay Time** rebuilds the captured response to any reverb time from 0.2 to 30 s, with low and high multipliers; double-click the knob to return to the program's factory value.
- **Early / Late** balance, 32 early-reflection **patterns**, separate roll-offs, and pre-delay with tempo sync.
- **Very Low Freq**: the level of the reverb below about 80 Hz (Off, -20 to 0 dB).
- **Delay** copies feeding the late reverb, free or synced to the tempo.
- **Ducker**: threshold, ratio, attack, release and trim with a gain reduction meter. Ducks only the tail, leaving the early reflections, or the whole reverb, from the main input or the sidechain.
- **Master Equaliser**: lo cut, three shelf/bell bands and hi cut on the reverb.
- **Surround**: from quad and 5.1 up to 7.1.4 and 9.1.6. Every speaker pair gets its own decorrelated reverb, with propagation modes, crossfeed, and trim, delay and width for each speaker row. The levels panel turns into per-row input or output meters.
- Preset files to save and share your settings, separate early, late and VLF meters, tooltips on every control, a colour for every category (or one of seven for all) in a dark and a light theme, program automation, and Large Blocks, Low CPU and Half Rate modes.

## Download and install

Get the installer for your system from the [Releases](https://github.com/chmaha/sublime7/releases) page.

| System | Installer | Plugins go to |
|---|---|---|
| Linux | `Sublime7-<version>-linux-x86_64.tar.gz`: unpack it and run `./install.sh` in the folder (add `--system` with sudo for all users, `--uninstall` to remove) | `~/.vst3`, `~/.clap` |
| macOS | `Sublime7-<version>-macos.pkg` (universal, Apple silicon and Intel) | `/Library/Audio/Plug-Ins/VST3`, `CLAP`, `Components` |
| Windows | `Sublime7-<version>-windows-x64.exe` | `C:\Program Files\Common Files\VST3`, `CLAP` |

The macOS and Windows installers are not signed by Apple or Microsoft, so the system warns the first time:

- **macOS:** if the installer is blocked, open *System Settings → Privacy & Security* and click **Open Anyway** next to the message about Sublime7, or clear the download flag in Terminal first: `xattr -d com.apple.quarantine ~/Downloads/Sublime7-*-macos.pkg`.
- **Windows:** "Windows protected your PC" → **More info** → **Run anyway**.

### Add the LiquidSonics captures (optional)

Sublime7 plays Vapor7 straight after installing. The captures are a separate free download from LiquidSonics and are not included in the installers. A short welcome the first time you open Sublime7 offers them, and **Add The LiquidSonics Captures** in the gear menu does so at any time:

![Adding the captures](docs/img/start.webp)

1. **Download** opens the [LiquidSonics download](<https://www.liquidsonics.com/dl/serve.php?link=https://us-east-1.linodeobjects.com/liquidsonics/fusion-ir/sources/LiquidSonics_Bricasti_M7_Fusion-IR_Sources.7z>) in your browser (7z, about 2.6 GB). If that link stops working, the archive is on the [LiquidSonics Knowledge Base](https://www.liquidsonics.com/knowledge-base/) under "Can I use the Bricasti M7 captures for free without purchasing a Fusion-IR compatible convolver?"
2. **Add It** appears when Sublime7 finds the archive in Downloads, Desktop or Documents; or drop the archive on the window, or choose it. There is no need to unpack it. An already unpacked folder works too.

You do this once: every instance and every plugin format uses the same copy, and plays it instead of Vapor7.

To switch, open **Programs** in the gear menu and choose **LiquidSonics Captures** or **Vapor7**. The program and your settings stay, and the choice applies to every instance.

### Vapor7 IR pack (optional)

Sublime7 generates each Vapor7 program when you choose it: the first take plays as soon as it is ready, the other seven follow in the background. **Vapor7 IR Pack** in the gear menu writes all 221 programs to one file (1.4 GB, 15 minutes or more), so they load faster. You can stop and carry on later. Or download the [finished pack](https://github.com/chmaha/vapor/releases/tag/vapor7-1.0) and drop it on the window.

## Building from source

    git clone --recursive https://github.com/chmaha/sublime7
    cmake -S sublime7 -B sublime7/build -G Ninja -DCMAKE_BUILD_TYPE=Release
    cmake --build sublime7/build --target Sublime7_VST3 Sublime7_CLAP

The installers put `resources/vapor/Vapor7.irdata` in the Sublime7 data folder (`~/.local/share/Sublime7` on Linux); copy it there after building. The captures are not in this repository; Sublime7 finds them as described above, or in the folder named by the `SUBLIME7_LS` environment variable. [NOTES.md](NOTES.md) covers the layout, the checks in `tools/DevMain.cpp` and the installer scripts. Changes are listed in [CHANGELOG.md](CHANGELOG.md).

## Credits and licence

Sublime7 is created and developed by chmaha, with contributions from [pschopen](https://github.com/pschopen). It is free software under the GNU General Public License, version 3 or later ([LICENSE](LICENSE)).

- The interface, Weave, [Vapor](https://github.com/chmaha/vapor), surround, the ducker and the Master Equaliser are by chmaha.
- The convolution engine, decay rebuilding, roll-offs and delay are based on [Concert7](https://github.com/pschopen/concert7) by pschopen (GPL-3.0-or-later).
- Vapor7 is modelled on the Bricasti M7 and fitted to measurements of existing captures. It holds no recordings, and Bricasti Design has no part in it.
- The LiquidSonics Fusion-IR sources for the Bricasti M7 are not included: Sublime7 plays your own copy. The copyright in the captures rests with Bricasti; LiquidSonics makes them freely available for use in free or commercial convolution products, and any further distribution needs Bricasti's permission. Sublime7 is not affiliated with or endorsed by Bricasti or LiquidSonics.
- FFTConvolver and AudioFFT (HiFi-LoFi, MIT), JUCE 8, clap-juce-extensions and the CLAP SDK, stb_truetype, the Fira Sans, Doto, Liberation Sans and League Spartan fonts, and Radix Colors (MIT). See [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

Claude generated some of this code.
