# Third-party notices

Sublime7 is GPL-3.0-or-later (see LICENSE). It includes or builds on:

- **Concert7** by pschopen, GPL-3.0-or-later: `src/concert7` (DSP and parameters from commit 6054f9f; changed since: `IRDesigner.cpp` reports the native decay as the ISO 3382 T mid and has a single decay mode, the parameters are reduced to those Sublime7 uses, and the library and file loaders are removed) and the processor in `src/plugin/Processor.*`, which is adapted from it. https://github.com/pschopen/concert7
- **FFTConvolver** and **AudioFFT** by HiFi-LoFi, MIT licence (text in each file): `libs/FFTConvolver`. AudioFFT's fallback FFT is based on Takuya Ooura's radix-4 routines.
- **JUCE** 8, used under AGPL-3.0: `libs/JUCE`.
- **clap-juce-extensions** (MIT) and the **CLAP** SDK (MIT): `libs/clap-juce-extensions`.
- **stb_truetype** by Sean Barrett, public domain or MIT: `libs/stb`.
- **Fira Sans**, **Doto** and **Liberation Sans**, SIL Open Font License 1.1 (licence texts beside the fonts): `resources/fonts`. The title lettering is outlines of League Spartan Bold (SIL OFL 1.1, `resources/fonts/leaguespartan/OFL.txt`), made by `tools/title.py`.
- **Radix Colors** 3.0.0, MIT licence (text below): the accent colours in `src/gui/AmbienceGui.cpp`, also used on the website. https://www.radix-ui.com/colors
- **LiquidSonics Fusion-IR sources for the Bricasti M7** are not part of Sublime7 and are not in this repository or the installers: users download them from LiquidSonics, and Sublime7 plays that copy. The copyright in the captures rests with Bricasti; LiquidSonics makes them freely available for use in free or commercial convolution products, and any further distribution needs Bricasti's permission.
- **Vapor7** (`src/vapor`, `resources/vapor/Vapor7.irdata`) is by chmaha, GPL-3.0-or-later (https://github.com/chmaha/vapor). Its programs are modelled on the Bricasti M7 and fitted to measurements of existing captures; every sample is generated and it holds no recordings. Bricasti is a trademark of its owner, who has no part in Vapor7 and does not endorse it.
- Sublime7 is created and developed by chmaha, with contributions from pschopen. Weave, the interface, the processing after the convolution (VLF layer, tone, gate, width, Master Equaliser) and surround are by chmaha.

## Radix Colors licence

MIT License

Copyright (c) 2021 Radix

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
