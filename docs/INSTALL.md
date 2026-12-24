# Install Spectral Temper 1.6.4

[**Windows x64 installer**](https://github.com/Babinci/spectral-temper/releases/download/v1.6.4/Spectral-Temper-Windows-x64.exe) · [macOS universal](https://github.com/Babinci/spectral-temper/releases/download/v1.6.4/Spectral-Temper-macOS-universal.zip) · [Linux x86-64](https://github.com/Babinci/spectral-temper/releases/download/v1.6.4/Spectral-Temper-Linux-x86_64.tar.gz) · [REAPER JSFX](https://github.com/Babinci/spectral-temper/releases/download/v1.6.4/Spectral-Temper.jsfx) · [SHA256SUMS](https://github.com/Babinci/spectral-temper/releases/download/v1.6.4/SHA256SUMS)

ReaPack index • `https://raw.githubusercontent.com/Babinci/spectral-temper/main/index.xml`

## VST3 and CLAP

Close the host before replacing a native plug-in. Keep each bundle intact, including its engine. Rescan in the host and look for **Spectral Temper** on a stereo track.

| System | Installation |
| --- | --- |
| Windows x64 | Run the installer and select VST3, CLAP or both. The installer uses the system Common Files folders and requires administrator access. |
| macOS 11 or later, Apple silicon and Intel | Unzip and copy Spectral Temper.vst3 to `~/Library/Audio/Plug-Ins/VST3/` or Spectral Temper.clap to `~/Library/Audio/Plug-Ins/CLAP/`. If Gatekeeper blocks first scan, open **System Settings → Privacy & Security** and click **Open Anyway** for the verified download. |
| Linux x86-64 | Extract and copy the entire Spectral Temper.vst3 folder to `~/.vst3/` or Spectral Temper.clap to `~/.clap/`. The Linux build uses FreeType, fontconfig and libcurl. |

Windows packages are unsigned. macOS bundles have ad hoc signatures without notarization. Both are built in CI and have not yet been tested on physical Windows or Mac hardware. Live testing in the gate runs in REAPER `v7.86` on Linux. There is no Audio Unit (AU) build yet (Logic Pro requires AU). Use the official downloads and compare the file hash against SHA256SUMS. See the [code signing policy](CODE-SIGNING-POLICY.md).

## REAPER JSFX

Choose one method to avoid duplicate entries. When updating a manual install, keep the same filename and location so REAPER can find saved instances.

- **ReaPack** • Open Extensions → ReaPack → Import repositories. Paste the index address above, browse packages, select Spectral Temper and apply. Use Synchronize packages for updates.
- **Manual** • Open Options → Show REAPER resource path, put the downloaded script in Effects and refresh the FX browser. Load **JS: Spectral Temper**.

## Updates

The native plug-ins keep the same identifiers in every version. Click the download icon beside **?** in the header (Updates) and choose **Check for updates**. The check reads public GitHub release information. It sends no project, settings or audio. Automatic checking on open is optional.

Compatible updates can switch the engine in open instances. Downloads are checked against SHA256SUMS and the engine interface is checked before use. Some updates replace the whole plug-in. **Update** does that for you too, on Windows by starting the installer. Then restart your host once. 1.6.3 is one of these.

[Filter guide](WHY-THE-FILTERS.md) · [Code signing policy](CODE-SIGNING-POLICY.md) · [Release notes](RELEASE-NOTES.md) · [Credits](../CREDITS.md)
