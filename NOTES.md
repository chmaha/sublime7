# Sublime7 notes

Free, GPL-3.0-or-later true stereo convolution reverb: Concert7's DSP, the Sublime7 post-chain and GUI, playing Vapor7 (generated programs).

## Layout

- `src/concert7/` Concert7 0.3.1-beta (github.com/pschopen/concert7, commit 6054f9f), most of `dsp/` unchanged. Local changes, keep them small: `Parameters.*` only the parameter IDs, groups and value texts Sublime7 uses; `IRLibrary.*` and `WIRFile.*` removed (Sublime7 has its own library); `IRDesigner.*` Decay Time has one mode (the program's factory decay as the reference, fixedDamping, bandCorrection, lateStartDb), the other decay modes, the stretched copy and the file loaders are gone; `PostProcessing.*` Ducker split into `gains()` + `process()` (for Duck Mode Late); `IRDesigner.*` `makeVariant` takes seed and STFT size, plus `decorrelateIR` / `monoIR` for surround planes, and `nativeRT` is the arithmetic mean of the 400-1250 Hz third-octave bands (= the 500 Hz and 1 kHz octaves, ISO 3382-1 T mid) instead of the geometric mean of 500 Hz-2 kHz; `makeSourceIR` (split captures) takes `normalise` (false: the files' own level, gainDb on top, scaled by sourceRate / hostRate like the normalised gain) for the Vapor7 programs; the VLF band gain (`DesignParams::vlfDb`) may also be positive (it was taken as neutral above 0 dB) and acts on the finished response (`vlfFinal`: early, late, strands and takes alike) below 76 Hz, static or, with `DesignParams::vlfTimed`, along the program's time course (`VlfCourse`, a bump on a floor, coefficients per program in `src/sublime/VlfProfiles.cpp`; a cut leaves the line 1 + (ratio - 1) s smoothly near 0, `kVlfCutKnee`, so the course never empties the low band). Other changes go in `src/sublime` or `src/plugin`.
- `libs/FFTConvolver` from Concert7; `libs/JUCE` 8.0.15 (the commit Concert7 pins) with `patches/juce-linux-normal-cursor.patch` (the normal cursor on Linux is the arrow, not whatever the host window shows; `tools/cursor_check.c` checks it), applied by CMake on Linux at configure time; `libs/clap-juce-extensions` with `patches/clap-juce-extensions-surround.patch` (CLAP surround ports) applied by CMake at configure time. It works with Sublime7's sidechain bus: port configs only need one output bus, bus 0 is the main input, requests for other input ports are ignored, configs report every input port. Edit the patched file in libs/clap-juce-extensions and regenerate with `git -C libs/clap-juce-extensions diff > patches/clap-juce-extensions-surround.patch`.
- `src/sublime/Library.*` the program list from the data file or pack, with each program's levels and factory settings. Program ids keep the `LS/<Bank>/<NN Name>` form of version 1, so old sessions and presets load.
- `src/vapor/` the Vapor generator (`vapor.h` is the interface), the same as the original except for the stop check in `render`. The same program, take and rate always give the same samples.
- `src/sublime/VaporSource.*` `VaporBank` reads takes from the data file or the pack, scales them to one level at every rate (x 96000 / rate) and limits how many are generated at once (memory bandwidth is the limit: 4 at most); `VaporTakes` generates takes 2 to 8 in the background. `VaporPack.*` the `.irpack` format (CRC per block, FLAC per head and tail), reader and resumable writer. `PackBuilder.*` the background job behind the gear menu's Vapor7 IR Pack.
- `src/sublime/Surround.*` speaker layouts, planes (speaker pair or single speaker), rows, crossfeed edges per Propagation mode.
- `src/sublime/WeaveConvolver.*` Weave's late convolver: MatrixStage is a uniformly partitioned convolver from many sources (each strand's gated L and R input) to two outputs, with an input spectrum ring per source and a live flag per partition, so blocks a strand got no input in cost nothing; WeaveConvolver stacks three of them like FFTConvolver's two-stage scheme (head at the host block, the next tail block at the head block delayed one tail block, the rest at the tail block on its own thread).
- `src/sublime/Post.*` Sublime7 post-chain: VLF reverb (own Time), tone shelves, width, Master EQ (ramped stages, filters matched to the analogue curves after M. Vicanek, "Matched Second Order Digital Filters", 2016), gate, mix laws.
- `src/plugin/` processor (adapted from Concert7's), parameters, data file lookup, `Editor.*` (JUCE glue for the GUI).
- `src/gui/` the Sublime7 GUI (software renderer `Gfx`, `AmbienceGui` base trimmed to what `HexGui` uses, `HexGui` face). Control numbers (0 Mix, 1 Level, 2 Decay, 9 Width, 10 Pre-delay, 11-14 shelves, 17-19 gate, 37 Early/Late, 42-43 VLF, 44-46 duck, 47-65 Master EQ); Concert7 controls use 20-41 and 69-81 (38 Input, 81 Duck Mode; 68 and 78 are unused); surround 7 Propagation, 8 Crossfeed, 15 Crossfeed Delay, 16 Feed Centre, 30 Mono To Centre, 66 Flip, 82-87 / 88-93 / 94-99 wet trim / delay / width per row (front, centre, wide, side, rear, height); keep GUI numbers below 100 (100+k is the slider hit id). Meters 150-153 in, out, reverb, VLF; 154-159 output rows, 160-165 input rows, 166 row mask, 167 output channels. `Editor.cpp idOf()` is the map to parameter IDs.
- Programs start at their factory settings: early, late and master level come from the data file or pack (`VaporBank::levelsOf`), the rest from `FactoryTable.cpp` (Reverb Time, Pre-delay, Very Low Freq, LF / HF RT multiplier and crossover, early / reverb roll-off). A program change sets the controls to those values (`applyFactorySettings`, kept groups excepted); the programs already sound like them, so `toFactoryRelative` builds the response from the difference (decay x native / factory, early / late and VLF in dB, pre-delay beyond the factory value delays the late block, less moves it earlier (`lateOffsetMs`), multipliers as ratios, roll-offs below the factory value as a moved filter, above it as a lift). Double-click returns to the factory value (`factoryValue`). The programs keep their own levels (no equal loudness, `kProgramLevelDb`). VLF is the Very Low Freq control (Off, -20 .. 0 dB) on the band below 76 Hz; the post-chain VLF reverb is off.
- Early / Late slider (37) is not a parameter: it writes Concert7's Early and Late (left of centre cuts Late, right cuts Early, -24 dB = off; centre = both 0 dB, as recorded).
- Lock = keep the Output group (Mix, Level, Width, Output) on program change; Keep On Preset (Options tab / gear menu) sets every group. Kept groups are global (Shared settings); Output is kept by default.
- Colours: `kAccents` in `AmbienceGui.cpp` has one accent per category (step 11 of seven Radix Colors scales, dark and light); `applyTheme` derives the tinted greys from it. Auto takes the category of the loaded program (`sectionAccent`, matched by the start of its name, so second banks share). The choice is global (Shared setting `colour`, 0 = Auto, 1-7).
- `tools/title.py` draws the title outlines into `src/gui/title.inc` ("Sublime7" / "Convolution Reverb", League Spartan Bold; needs fonttools + uharfbuzz).

## Vapor7: lookup

`Shared::findVapor`: SUBLIME7_VAPOR / SUBLIME7_PACK (a file, or "off"), the saved `vaporFile` / `packFile`, then `Vapor7.irdata` / `Vapor7.irpack` in the data folders (`Shared::dataLocations`: beside the plugin, then per OS: Linux $XDG_DATA_HOME or ~/.local/share, /usr/local/share, /usr/share; macOS ~/Library/Application Support, /Library/Application Support; Windows %APPDATA%, %PROGRAMDATA%; each + "/Sublime7") and Downloads. Either file can also be dropped on the window. Programs are generated at the host rate up to 48 kHz and converted above that. The pack (48 kHz) is used at every host rate, but only if it was made from the same data file. A pack from other data is ignored and the panel says so; if the saved `packFile` is one, the pack in the build folder and the data folders are tried. SUBLIME7_PACK_TARGET moves the file the pack is written to, SUBLIME7_PACK_URL the address it is downloaded from.

`src/sublime/PackDownload.*` fetches the pack from the vapor7-1.0 release into `Vapor7.irpack.download`, resumes with a Range request, checks every block (`VaporPack::check`), renames it and calls `Shared::addVapor`. One download at a time per user (InterProcessLock). While there are no programs, the open window looks for the files again every 2 s (`Shared::lookAgain`), copies named `Vapor7(1).irpack` in Downloads included. `PackBuilder` is only used by the checks now. Linux: libcurl is loaded when a download starts, so it is not a dependency.

The LiquidSonics captures are the second set (`Source::Captures`): `src/sublime/Captures.*` finds the folder (SUBLIME7_LS: a folder or "off"; the saved `capturesFolder`; `*Bricasti*` in the data folders and Downloads) and reads `head-k.flac` / `tail-k.flac`, with the early, late and master levels from `FactoryTable` (the same values as in the Vapor7 data). `src/sublime/CapturesInstaller.*` unpacks the archive with 7-Zip or tar. Never ship or host the captures.

`Shared` keeps one `Library` per set and an atomic pointer to the one that plays (`playing` in the settings: vapor7 or captures). Libraries are never freed while the host runs, because builds hold pointers into them; the Builder thread rebuilds when the pointer changes. `Shared::remove` switches first, then moves the files to the trash, never deletes. Without any set the reverb is silenced (`silenced`).

Without any set `getLibrary()` is empty, only the dry signal plays and the window opens with both sets on offer. A build then sets `waitingForPrograms`; the Builder thread sees the programs arrive and `startPrograms()` loads the saved program, or the default one (Amsterdam Hall), in every open instance.

A program is first built from take 1; the takes follow (`interimBuild`), and an offline bounce waits for them. `prepareToPlay` never waits for generation, not even offline: REAPER sets VST3 plugins offline while its audio device is closed, and the window would freeze.

## Installers

Releases are built by GitHub Actions (.github/workflows/release.yml) on native runners: ubuntu-22.04 (older glibc than local Debian), windows-2022 (MSVC + NSIS), macos-15 (Xcode, universal arm64 + x86_64, deployment 10.15). A pushed tag `v*` builds all three and uploads them to that release (`--clobber` if it exists, else a draft); a manual run (workflow_dispatch) only keeps them as workflow artifacts. The Linux job also runs `Sublime7Dev start`, `vapor levels` and `vapor sessions`.

- No audio is in the repository or the installers, and since the change to the IR pack no programs either. `resources/vapor/Vapor7.irdata` stays for the checks. Installers never remove an existing `Vapor7.irdata` on an update (not checked on macOS, where Installer may remove files that left the package).
- `installer/package.sh linux|windows|macos <Release artefacts> <out>` makes one installer; CI and release.sh both use it.
- Linux: `Sublime7-<v>-linux-x86_64.tar.gz`, a folder with `install.sh` (installer/linux/install.sh). Per user ~/.vst3, ~/.clap, ~/.local/share/Sublime7; `--system` /usr/lib/vst3, /usr/lib/clap, /usr/share/Sublime7; `--uninstall`. Tested.
- Windows: NSIS (installer/windows/Sublime7.nsi). Common Files VST3 / CLAP, %PROGRAMDATA%\Sublime7, uninstaller registered. Tested under Wine.
- macOS: `.pkg` from pkgbuild/productbuild with a choice per format; bundles not relocatable, ad-hoc codesign. Installs to /Library/Audio/Plug-Ins and /Library/Application Support/Sublime7. Not signed or notarised: since macOS 15 users need System Settings → Privacy & Security → Open Anyway (right-click Open no longer works).
- All carry LICENSE.txt, THIRD_PARTY_NOTICES.md, licences/ and the manual.

Local fallback, `installer/release.sh`: Linux and Windows through package.sh, macOS as a zip with `Install Sublime7.command` (no pkgbuild on Linux; mkbom not installed). Build folders:

    cmake -S . -B build/linux -G Ninja -DCMAKE_BUILD_TYPE=Release
    cmake -S . -B build/win64 -G "Unix Makefiles" -DCMAKE_TOOLCHAIN_FILE=$PWD/cmake/clang-cl-xwin.cmake -DCMAKE_BUILD_TYPE=Release
    PATH=~/osxcross/target/bin:$PATH arm64-apple-darwin23.5-cmake -S . -B build/mac-arm64 -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_DEPLOYMENT_TARGET=11.0
    PATH=~/osxcross/target/bin:$PATH x86_64-apple-darwin23.5-cmake -S . -B build/mac-x86_64 -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_DEPLOYMENT_TARGET=10.15
    (build Sublime7_VST3 Sublime7_CLAP, plus Sublime7_AU on macOS; build the osxcross folders with the same <triple>-cmake --build, or a CMake re-run loses the toolchain)
    sh installer/release.sh

- Cross builds need juceaide built natively first in <build>/libs/JUCE/tools (env -i PATH=/usr/bin:/bin cmake -S libs/JUCE -B <build>/libs/JUCE/tools -DJUCE_BUILD_HELPER_TOOLS=ON -DCMAKE_BUILD_TYPE=Custom, then build juceaide). Cross builds skip LTO and the VST3 manifest; macOS links src/plugin/MacAvailability.c.

## Website and manual

- GitHub Pages from main /docs: docs/index.html, css/, js/, fonts/ (WOFF2 subsets of the repo fonts), img/*.webp. README and the repo About link https://chmaha.github.io/sublime7/.
- `python3 tools/site_shots.py` renders the website screenshots at 1.5x with the dev tool in an empty home folder and writes docs/img/<colour>/*.webp for the seven colours (the colour picker on the page, `COLOURS` in js/site.js, switches between them), and docs/img/sublime7.png (needs Pillow). The gui click checks scale with --scale.
- Manual: docs/manual/manual.src.html + manual.css -> `WEASYPRINT=<path> sh tools/manual.sh` -> docs/Sublime7-Manual.pdf (17 pages). @VERSION@ from CMakeLists, tour markers copied from docs/index.html.

## Build and checks

    cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
    cmake --build build --target Sublime7_VST3 Sublime7_CLAP Sublime7Dev
    SUBLIME7_VAPOR=off SUBLIME7_PACK=off build/Sublime7Dev_artefacts/Release/Sublime7Dev start [--data resources/vapor/Vapor7.irdata]  # no programs: dry only, start screen; --data adds the file to three open instances
    build/Sublime7Dev_artefacts/Release/Sublime7Dev plugin              # processor: all programs, decay, fuzz, state, CPU
    build/Sublime7Dev_artefacts/Release/Sublime7Dev gui [--out dir]           # renders every tab to PNG, clicks pills / slider / lock / arrows / decay reset
    build/Sublime7Dev_artefacts/Release/Sublime7Dev surround            # decorrelation, stereo / mono / 5.1 / 7.1.4: every speaker, correlation, Planes mode, LFE, CPU
    build/Sublime7Dev_artefacts/Release/Sublime7Dev sursweep [--quick]  # 5.1 every program + rebuild time, every Propagation mode, flip / feed centre, trim Off, rates / Low CPU / half rate / quad / LCR / 9.1.6 with CPU
    build/Sublime7Dev_artefacts/Release/Sublime7Dev weave                 # Weave: convolver vs direct, held tones, CPU and heap stereo + 7.1.4
    build/Sublime7Dev_artefacts/Release/Sublime7Dev vapor levels|play|offline|sessions|damaged|pack|build|renew  # needs SUBLIME7_VAPOR; levels compares with tools/levels.tsv (--record writes it); all 221 take long, so run parts side by side: --step 28 --from 0 .. 27
    python3 tools/download_check.py build/Sublime7Dev_artefacts/Release/Sublime7Dev <Vapor7.irpack> resources/vapor/Vapor7.irdata <empty folder>  # start screen, stop, resume, dropped connections, damaged and missing files, Downloads (3 GB of space)
    SUBLIME7_LS=<folder> build/Sublime7Dev_artefacts/Release/Sublime7Dev captures [--levels]  # switching between the sets, all programs at the same level; SUBLIME7_LS=off: no choice
    build/Sublime7Dev_artefacts/Release/Sublime7Dev sets alone | remove | unpack  # captures without Vapor7, removing each set, the real archive; ONLY in a throwaway home folder (HOME, XDG_DATA_HOME) named *vv-check* with hard links to the files
    build/Sublime7Dev_artefacts/Release/Sublime7Dev window [--path <vst3>]  # corner resizing keeps the ratio, size remembered per instance; --path opens the real plugin and waits 4 s for a drag of the corner
    build/Sublime7Dev_artefacts/Release/Sublime7Dev download-try       # first 5 MB from GitHub; not while download_check.py runs
    build/Sublime7Dev_artefacts/Release/Sublime7Dev takes | handover     # Weave's strands rebuild the eight takes; build and handover times
    build/Sublime7Dev_artefacts/Release/Sublime7Dev stopped [--layout stereo|surround]  # audio stops during a program change: the next programs still load
    build/Sublime7Dev_artefacts/Release/Sublime7Dev eq                    # Master EQ: error against the analogue curves, every setting stable
    build/Sublime7Dev_artefacts/Release/Sublime7Dev golden --out f.f32  # 7 stereo scenes as raw floats; cmp before / after a refactor
    build/Sublime7Dev_artefacts/Release/Sublime7Dev vst3 --path ~/.vst3/"Sublime7.vst3"   # also quad / 5.1 / 7.1 / 7.1.2 / 7.1.4 buses
