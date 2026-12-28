# Spectral Temper — Contributor Guide

Architecture, permanent compatibility invariants, gate checks, and release process for contributors working on `Babinci/spectral-temper`.

## 1. Repository Layout

- **`Effects/Spectral Flex Shaper.jsfx`** — single source of truth for the DSP, spectrum/GR UI, 56 hover help cards, and inline editing. Keep the filename unchanged so saved REAPER projects keep loading. Must remain strictly **plain ASCII** (no UTF-8 bytes `>= 0x80`) and keep `gfx_drawstr(` count `== 1` (all text goes through `label()`).
- **`src/native/sfs_native.cpp`, `src/native/vmath.h`** — C++17 double-precision accelerated DSP kernels (`pffft`) linked into VST3/CLAP builds. Check the native output against JSFX with the sound suite.
- **`src/EngineApi.h`, `src/EngineLib.cpp`, `src/EngineHub.h`, `src/Plugin.cpp`** — thin permanent host shim + versioned dynamically loaded engine (`engine-<version>.so/.dll/.dylib`) enabling live in-place updates without restarting the DAW.
- **`src/UpdatePanel.h`, `src/FeedbackPanel.h`, `src/Updater.h`, `src/SfsLookAndFeel.h`** — native **Updates** card, **Feedback** form, HTTPS GitHub Releases updater (SHA256SUMS-verified), and bundled IBM Plex Sans styling.
- **`packaging/`** — `stage.py` (bundles binaries + `THIRD-PARTY-NOTICES.md` + dependency licences), `check-release.py` (version/link/inventory gate), `check-win-imports.py` (Windows `/MT` import verification via `dumpbin`), `public_text.py` (public-text hygiene & SPDX/notice checks), `setup.iss` (Inno Setup Windows installer).
- **`docs/`** — `UI-PRINCIPLES.md`, `GLOSSARY.md`, `INSTALL.md`, `TESTING.md`, `FILTER-DESIGN.md`, `WHY-THE-FILTERS.md`, `RELEASE-NOTES.md`.
- **`tests/`** — CTest headless regression suite (`js_audio`, `embedded_audio`, `native_audio`, `redraw`, `update.cpp`/`update.py`, `swap.cpp`/`swap_host.cpp`/`swap_host.py`, `resize`, `engine_abi`, `help`, `hover`, `public_text_test.py`, `attest_test.py`) plus `tests/e2e/` (`twin.cpp`, `shell.cpp`, `sweep.cpp`, `reaper/real_host.py`).
- **`tools/`** — `gate` (`quick` / `full`), `release`, `attest.py`, `capture_demos.py`, `measure_filters.py`.

## 2. Permanent Compatibility Invariants (Never Break)

1. **Permanent plug-in and file IDs (internal IDs kept for compatibility in saved projects):**
   - VST® 3 class ID: `Bbnc` / `Sfsh`
   - CLAP ID: `com.babinci.spectralflexshaper`
   - Windows installer `AppId`: `com.babinci.spectralflexshaper`
   - JSFX path: `Effects/Spectral Flex Shaper.jsfx`
   - Keep the first 250 shared controls in order. Filter type is slider 251 in JSFX. In native formats sfs251–sfs282 hold per-point Max cut, sfs283 holds Filter type and sfs284–sfs315 hold per-point Edge. Append any new slots.
   - Trailing state chunk tags: `SFSW`, `SFSC`, `SFSD`.
2. **Audio comparisons** • For UI and packaging changes, require identical output within each format. Test saved settings, reported delay and native versus JSFX audio. Document intentional audio differences in `tests/e2e/baseline.txt`.
3. **Shim C ABI (`SFS_SHIM_ABI`):** Currently `4u` (`src/EngineApi.h`, `src/native/engine-abi.txt`). Keep `SFS_SHIM_ABI` unchanged unless the C boundary struct changes; never unwind C++ exceptions across `extern "C"` boundaries (`src/EngineLib.cpp`), especially because Windows binaries link MSVC `/MT` statically. Run `python3 src/engine_abi.py accept` after backwards-compatible comment edits to `src/EngineApi.h`.
4. **Windows self-contained builds:** Windows binaries link MSVC statically (`/MT`) via `CMAKE_MSVC_RUNTIME_LIBRARY` so they run on a fresh Windows install with no external `MSVCP140` / `VCRUNTIME140` imports (enforced in CI by `packaging/check-win-imports.py`).
5. **Privacy & zero background telemetry:** Clicking **Updates** never starts a network request; checks run only when explicitly clicked (or if the user opts into **Check when the plugin opens**). Never embed tokens or send audio, settings, project names, or machine IDs.

## 3. UI & Documentation Standards

- Follow [docs/UI-PRINCIPLES.md](docs/UI-PRINCIPLES.md) (flat dark surfaces, 4 px grid, one control in one place, zero text overlap down to `720 x 440`, opaque in-window native menus, auto-close help cards on menu open).
- Use the canonical terms in [docs/GLOSSARY.md](docs/GLOSSARY.md) consistently across JSFX labels, tooltips, help cards, README, and docs.
- Every code/script file carries an `SPDX-License-Identifier: GPL-3.0-or-later` header.
- All public text must be self-contained, free of local paths/personal emails/private domains, and pass `python3 packaging/public_text.py` and `python3 tests/public_text_test.py`.

## 4. Development & Gated Release Workflow

```sh
# Fast local verification (headless build + CTest + release/public-text checks)
tools/gate quick

# Full verification before release (adds twin UI parity, shell, sound null, isolated Linux REAPER)
tools/gate full
```

### Release preparation
1. Update `CMakeLists.txt`, `version.txt`, `packaging/setup.iss`, `Effects/Spectral Flex Shaper.jsfx` (`version:` and `#guide_title`), `docs/RELEASE-NOTES.md` (use absolute GitHub URLs, never relative links), `CHANGELOG.md`, `index.xml`, and run `tools/release --sync-links <version>`.
2. Run `python3 packaging/check-release.py` and commit the version bump on `main`.
3. Run `tools/gate full` — a green run writes `gate/attestation.json` for that exact tree.
4. Run `tools/release <version>` — commits the attestation and pushes to `main`. GitHub Actions (`auto-release.yml`) re-verifies the attestation, builds Linux/Windows/macOS, checks Windows static imports, tags `v<version>`, and publishes the GitHub release (marked as a pre-release only when the tag contains `-`).
