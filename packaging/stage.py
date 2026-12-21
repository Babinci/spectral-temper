# SPDX-License-Identifier: GPL-3.0-or-later
"""Assemble the two native formats with their distribution notices."""
from pathlib import Path
import shutil
import sys
import subprocess

out = Path("stage")
docs = out / "Documentation"
docs.mkdir(parents=True, exist_ok=True)
for file in ("LICENSE", "CREDITS.md", "THIRD-PARTY-NOTICES.md", "README.md", "CHANGELOG.md", "PROVENANCE.md"):
    shutil.copyfile(file, docs/file)
shutil.copytree("docs", docs/"docs", dirs_exist_ok=True, ignore=shutil.ignore_patterns("BRAINSTORM.md"))
shutil.copytree("screenshots", docs/"screenshots", dirs_exist_ok=True)
deps = Path(sys.argv[1]) if len(sys.argv)>1 else Path("build/_deps")
for name, path in {
    "ysfx": "ysfx-src/LICENSE", "WDL": "ysfx-src/thirdparty/WDL/LICENSE.txt",
    "eel2-gas": "ysfx-src/sources/eel2-gas/LICENSE.txt",
    "dr_libs": "ysfx-src/thirdparty/dr_libs/LICENSE", "stb": "ysfx-src/thirdparty/stb/LICENSE",
    "pffft": "pffft-src/LICENSE.txt",
    "JUCE": "juce-src/LICENSE.md",
    "VST3": "juce-src/modules/juce_audio_processors/format_types/VST3_SDK/LICENSE.txt",
    "clap-juce": "clapext-src/LICENSE.md", "clap": "clapext-src/clap-libs/clap/LICENSE",
    "clap-helpers": "clapext-src/clap-libs/clap-helpers/LICENSE",
}.items():
    shutil.copyfile(deps/path, docs/(name+"-LICENSE.txt"))
shutil.copyfile("assets/fonts/IBM-Plex-OFL.txt", docs/"IBM-Plex-OFL.txt")
# Retain the README's local documentation links in unpacked distributions.
for path in ("CONTRIBUTING.md", "DESIGN-depth-soul.md", "assets/fonts/IBM-Plex-OFL.txt",
             "tests/README.md", "tools/measure_filters.py",
             "Effects/Spectral Flex Shaper.jsfx"):
    (docs/path).parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(path, docs/path)
# Test sources and workflows stay in the matching tag. Keep the packaged
# guides usable outside a checkout, including on Windows.
tag = Path("version.txt").read_text().strip()
source_url = f"https://github.com/Babinci/spectral-temper/blob/v{tag}/"
for name in ("docs/TESTING.md", "tests/README.md"):
    guide = docs / name
    text = guide.read_text(encoding="utf-8")
    for folder in (".github", "tests"):
        text = text.replace(f"](../{folder}/", f"]({source_url}{folder}/")
    guide.write_text(text, encoding="utf-8")

for ext in ("vst3", "clap"):
    # A Windows VST3 has the same filename inside and outside the bundle.
    source = Path("build/Shaper_artefacts/Release") / ext.upper() / ("Spectral Temper."+ext)
    target=out/source.name
    if source.is_dir():
        shutil.copytree(source, target, dirs_exist_ok=True, symlinks=True)
    else:
        shutil.copy2(source, target)
    if sys.platform=="darwin":
        binary=target/"Contents/MacOS/Spectral Temper"
        subprocess.run(["lipo",binary,"-verify_arch","arm64","x86_64"],check=True)
        for dylib in sorted((target/"Contents/MacOS").glob("engine-*.dylib")):
            subprocess.run(["lipo",dylib,"-verify_arch","arm64","x86_64"],check=True)
            subprocess.run(["codesign","--force","--sign","-",dylib],check=True)
        subprocess.run(["codesign","--force","--sign","-",target],check=True)
        subprocess.run(["codesign","--verify","--deep","--strict",target],check=True)
Path("dist").mkdir(exist_ok=True)
engine_assets = {
    "linux": (".so", "Spectral-Temper-engine-Linux-x86_64.so"),
    "win32": (".dll", "Spectral-Temper-engine-Windows-x64.dll"),
    "darwin": (".dylib", "Spectral-Temper-engine-macOS-universal.dylib"),
}
plat_key = "linux" if sys.platform.startswith("linux") else sys.platform
if plat_key in engine_assets:
    ext, asset_name = engine_assets[plat_key]
    found = sorted(Path("build/engine-out").glob(f"engine-*{ext}"))
    if len(found) != 1:
        sys.exit(f"Expected 1 engine library in build/engine-out (found {found})")
    dest = Path("dist") / asset_name
    shutil.copy2(found[0], dest)
    if sys.platform == "darwin":
        subprocess.run(["lipo", dest, "-verify_arch", "arm64", "x86_64"], check=True)
        subprocess.run(["codesign", "--force", "--sign", "-", dest], check=True)
