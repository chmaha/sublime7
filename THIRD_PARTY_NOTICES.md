# Third-party notices

Sublime7 is GPL-3.0-or-later (see LICENSE). It includes or builds on:

- **Concert7** by pschopen, GPL-3.0-or-later: `src/concert7` (DSP and parameters from commit 6054f9f; changed since: `IRDesigner.cpp` reports the native decay as the ISO 3382 T mid and has a single decay mode, the parameters are reduced to those Sublime7 uses, and the library and file loaders are removed) and the processor in `src/plugin/Processor.*`, which is adapted from it. https://github.com/pschopen/concert7
- **FFTConvolver** and **AudioFFT** by HiFi-LoFi, MIT licence (text in each file): `libs/FFTConvolver`. AudioFFT's fallback FFT is based on Takuya Ooura's radix-4 routines.
- **JUCE** 8, used under AGPL-3.0: `libs/JUCE`.
- **clap-juce-extensions** (MIT) and the **CLAP** SDK (MIT): `libs/clap-juce-extensions`.
- **stb_truetype** by Sean Barrett, public domain or MIT: `libs/stb`.
- **Fira Sans**, **Doto** and **Liberation Sans**, SIL Open Font License 1.1 (licence texts beside the fonts): `resources/fonts`. The title lettering is outlines of League Spartan Bold (SIL OFL 1.1, `resources/fonts/leaguespartan/OFL.txt`), made by `tools/title.py`.
- **LiquidSonics Fusion-IR sources for the Bricasti M7** are not part of Sublime7 and are not in this repository or the installers: users download them from LiquidSonics, and Sublime7 plays that copy. The copyright in the captures rests with Bricasti; LiquidSonics makes them freely available for use in free or commercial convolution products, and any further distribution needs Bricasti's permission.
- Sublime7 is by chmaha, with pschopen as co-author. Weave, the interface, the processing after the convolution (VLF layer, tone, gate, width, Master Equaliser) and surround are by chmaha.
