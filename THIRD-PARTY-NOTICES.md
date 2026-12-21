# Third-Party Notices and Licensing

Copyright 2026 Wojtek and contributors. Spectral Temper is licensed under the **GNU General Public License, version 3 or any later version** (`GPL-3.0-or-later`). See [LICENSE](LICENSE).

This file summarises the upstream lineage, bundled third-party components, required copyright/trademark attributions, and distribution notes for Spectral Temper source and binary packages. Full third-party licence texts are also bundled in the `Documentation/` folder of every native release archive and Windows installation.

---

## 1. Upstream Lineage (GPL-3.0-or-later)

Spectral Temper started as a point-editing extension to **chmaha's Intelligent Spectral Compressor (ISC)**, a REAPER JSFX port of **Robbert van der Helm's [Spectral Compressor](https://github.com/robbert-vdh/nih-plug/tree/master/plugins/spectral_compressor)** (`nih-plug`), and was subsequently rewritten with an independent detector and three filter engines (Heron, Canopy and Swallow). Both upstream works are GPL-3.0-or-later. See [PROVENANCE.md](PROVENANCE.md) for the source credits.

---

## 2. Bundled Libraries and Notices

### JUCE 7.0.12 (GPLv3) and Embedded Image Libraries
- **Upstream:** [juce-framework/JUCE](https://github.com/juce-framework/JUCE/tree/7.0.12)
- **Licence:** GNU General Public License v3 (`Documentation/JUCE-LICENSE.txt`).
- **Independent JPEG Group (IJG) libjpeg 6b notice (bundled inside JUCE):**
  > This software is based in part on the work of the Independent JPEG Group.
- JUCE also embeds `libpng` (PNG Reference Library Licence) and `zlib` (zlib Licence).

### Steinberg VST® 3 SDK (GPLv3 Dual-Licence Option)
- **Upstream:** Bundled in JUCE 7.0.12 (`modules/juce_audio_processors/format_types/VST3_SDK`).
- **Licence:** GNU General Public License v3 (`Documentation/VST3-LICENSE.txt`).
- **Trademark notice:**
  > VST is a registered trademark of Steinberg Media Technologies GmbH, registered in Europe and other countries.

### CLAP, CLAP Helpers, and CLAP JUCE Extensions (MIT)
- **Upstream:** [free-audio/clap](https://github.com/free-audio/clap), [free-audio/clap-helpers](https://github.com/free-audio/clap-helpers), and [free-audio/clap-juce-extensions](https://github.com/free-audio/clap-juce-extensions) by Paul Walker and contributors.
- **Licence:** MIT (`Documentation/clap-LICENSE.txt`, `Documentation/clap-helpers-LICENSE.txt`, `Documentation/clap-juce-LICENSE.txt`).

### ysfx (Apache-2.0)
- **Upstream:** [jpcima/ysfx](https://github.com/jpcima/ysfx/tree/8077347ccf4115567aed81400281dca57acbb0cc) by Jean Pierre Cimalando.
- **Licence:** Apache License 2.0 (`Documentation/ysfx-LICENSE.txt`), compatible with GPLv3.
- **Summary of modifications made for Spectral Temper (per Apache-2.0 §4(b)):**
  - Extended slider capacity and mask handling for the 250-slider JSFX plus native parameter bridge (`src/embed.py`).
  - Added an embedded source reader, single-argument host automation helpers, and host parameter hooks for point deletion state (`src/embed.py`).
  - Registered native C++ double-precision DSP kernels and block processor functions (`src/native_embed.py`, `src/native/sfs_native.cpp`).

### Cockos WDL, NS-EEL, LICE, and SWELL (zlib)
- **Upstream:** Bundled via `ysfx` (`thirdparty/WDL`).
- **Copyright:** Cockos Incorporated and contributors.
- **Licence:** zlib Licence (`Documentation/WDL-LICENSE.txt`).

### eel2-gas (zlib)
- **Upstream:** Bundled via `ysfx` (`sources/eel2-gas`).
- **Copyright:** Copyright (C) 2005 and later Cockos Incorporated; Copyright (C) 2021 and later Jean Pierre Cimalando; portions copyright other contributors.
- **Licence:** zlib Licence (`Documentation/eel2-gas-LICENSE.txt`).

### dr_libs (MIT-0 / Public Domain)
- **Upstream:** Bundled via `ysfx` (`thirdparty/dr_libs`), by David Reid.
- **Licence:** MIT No Attribution / Public Domain (`Documentation/dr_libs-LICENSE.txt`).

### stb (MIT / Public Domain)
- **Upstream:** Bundled via `ysfx` (`thirdparty/stb`), by Sean Barrett and contributors.
- **Licence:** MIT / Public Domain (`Documentation/stb-LICENSE.txt`).

### pffft (BSD-style + UCAR FFTPACK Notice)
- **Upstream:** [marton78/pffft](https://github.com/marton78/pffft/tree/4d219e1fa29609b74b6026aa41b902b91d67db1c) by Julien Pommier, Hayati Ayguen, Dario Mambro, and contributors (based on FFTPACKv4 / UCAR).
- **Licence:** BSD-style Licence (`Documentation/pffft-LICENSE.txt`). Used for double-precision real FFTs in the native VST3/CLAP DSP kernels (`src/native/`). REAPER JSFX uses REAPER's host FFT.

### IBM Plex Sans Font (SIL OFL 1.1)
- **Upstream:** [IBM/plex](https://github.com/IBM/plex) — `IBM Plex Sans` Regular and Bold (unmodified).
- **Copyright:** Copyright © 2017–2018 IBM Corporation. Reserved Font Name: `"Plex"`.
- **Licence:** SIL Open Font License 1.1 (`assets/fonts/IBM-Plex-OFL.txt`, bundled in every native package as `Documentation/IBM-Plex-OFL.txt`).
- **Distribution note:** The unmodified font files are embedded inside the versioned native engine library (including standalone engine update binaries downloaded by the in-plugin updater) and are not sold or distributed separately from the software. Users receive the full SIL OFL 1.1 text in `Documentation/IBM-Plex-OFL.txt` and in the source repository.

---

## 3. Build Toolchain and Installer Notes

### Windows Microsoft Visual C++ Static Runtime (`/MT`)
- Windows x64 binaries (`Spectral Temper.vst3`, `Spectral Temper.clap`, and the versioned engine DLL) are built on GitHub Actions with MSVC and statically linked against the Microsoft C/C++ runtime (`/MT`) so they run on a fresh Windows system without requiring a separate Visual C++ Redistributable download.
- This relies on the GPLv3 Section 1 "System Libraries" exception for standard compiler runtime libraries accompanying the operating system/toolchain, and Microsoft's Visual Studio runtime redistribution terms. Complete corresponding source code and exact CI build instructions are provided in this repository (`.github/workflows/release.yml`, `CMakeLists.txt`).

### Windows Installer (Inno Setup)
- The Windows installer (`Spectral-Temper-Windows-x64.exe`) is packaged with **Inno Setup 6** (Copyright 1997–2026 Jordan Russell; portions Copyright 2000–2026 Martijn Laan) under the Inno Setup Licence. It installs the plug-ins and copies this notice file and all dependency licence files into `{app}` (`Program Files\Babinci\Spectral Temper`).

### macOS SDK Compatibility Patch
- On macOS, `packaging/mac-sdk.py` disables an unused JUCE 7 window-snapshot helper (`createNSWindowSnapshot`) that references a `CGWindowListCreateImage` API removed in the macOS 15 SDK.
