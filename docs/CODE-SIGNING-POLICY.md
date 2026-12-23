# Code signing policy

Windows signing and Apple notarization are off for this version. The build includes an optional workflow for [SignPath.io](https://signpath.io/) and [SignPath Foundation](https://signpath.org/). The policy below describes how signing would work once configured.

## Project and scope

- **Project:** Spectral Temper (`Babinci/spectral-temper`)
- **Licence:** GNU General Public License v3.0 or later (`GPL-3.0-or-later`), no commercial dual-licensing and no proprietary components.
- **Windows x64 signing scope:** the VST® 3 plug-in (`Spectral Temper.vst3`), its bundled and standalone DSP/UI engine library (`engine-*.dll` / `Spectral-Temper-engine-Windows-x64.dll`), the CLAP plug-in (`Spectral Temper.clap`), and the Inno Setup installer (`Spectral-Temper-Windows-x64.exe`).
- **Build system:** automated releases are built directly from this repository on GitHub-hosted runners via [`.github/workflows/release.yml`](../.github/workflows/release.yml).
- **Source provenance:** only artifacts built from source code and build scripts maintained in this repository are submitted for signing. Every release signing request requires manual approval.
- **Embedded fallback note:** the single-file CLAP plug-in also contains a compressed copy of the compiled engine library as a fallback when no engine DLL sits beside it. Signing covers the outer `.clap` binary. Both `vst3/engine-*.dll` and the standalone `Spectral-Temper-engine-Windows-x64.dll` would be signed individually.

## Team roles

The maintainer handles review and signing approval. Enabling signing requires multi-factor authentication on GitHub and SignPath.

- **Authors:** [`Babinci`](https://github.com/Babinci)
- **Reviewers:** [`Babinci`](https://github.com/Babinci) (reviews all external pull requests before merging)
- **Approvers:** [`Babinci`](https://github.com/Babinci) (approves every signing request)

## Privacy policy

This program will not transfer any information to other networked systems unless specifically requested by the user or the person installing or operating it.

In detail, Spectral Temper performs no telemetry, analytics, crash reporting, or unsolicited network calls. The only optional network feature is **Check for updates** inside the **Updates** card (the download icon beside **?** in the header), which reads the public GitHub Releases list over HTTPS only when you click **Check for updates** or explicitly enable automatic checking on open. See [Updates](INSTALL.md#updates) for exact details.

## Uninstallation

On Windows, uninstall **Spectral Temper** anytime from Windows **Installed apps** (or **Add or remove programs**). The installer removes the VST3/CLAP plug-in files and documentation it placed. Optional user settings and cached engine updates live in `%APPDATA%\Spectral Temper` and can be deleted manually.

---

*VST is a registered trademark of Steinberg Media Technologies GmbH, registered in Europe and other countries.*
