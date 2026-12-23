# SPDX-License-Identifier: GPL-3.0-or-later
"""Reject mixed release identifiers and missing package assets before publishing."""
import re
import sys
import xml.etree.ElementTree as ET
from pathlib import Path
from urllib.parse import quote

root = Path(__file__).resolve().parents[1]
version = (root / "version.txt").read_text().strip()
tag = "v" + version
effect = "Effects/Spectral Flex Shaper.jsfx"
if not re.fullmatch(r"\d+\.\d+\.\d+(?:-beta\.\d+)?", version):
    sys.exit("Invalid version")
# "main" checks a rolling build from the main branch: no tag, same package inventory.
if len(sys.argv) > 1 and sys.argv[1] not in (tag, "main"):
    sys.exit("Tag differs from version.txt")

for name, text in {
    effect: "version:" + version,
    "packaging/setup.iss": "AppVersion=" + version,
    "docs/RELEASE-NOTES.md": "# Spectral Temper " + tag,
    "CHANGELOG.md": "## " + version,
}.items():
    if text not in (root / name).read_text(encoding="utf-8").splitlines():
        sys.exit(f"Version mismatch in {name}")
iss_lines = (root / "packaging/setup.iss").read_text(encoding="utf-8").splitlines()
if "VersionInfoProductName=Spectral Temper" not in iss_lines:
    sys.exit("VersionInfoProductName mismatch in packaging/setup.iss")
# Inno Setup takes only numbers as the product version. A test version is written out in the text one.
for line in ("VersionInfoProductVersion=" + version.split("-")[0] + ".0", "VersionInfoProductTextVersion=" + version):
    if line not in iss_lines:
        sys.exit(line.split("=")[0] + " mismatch in packaging/setup.iss")
if f'    #guide_title="Help   -   Spectral Temper {version}";' not in (root / effect).read_text(encoding="utf-8").splitlines():
    sys.exit("Version mismatch in the Help card")
download_base = f"https://github.com/Babinci/spectral-temper/releases/download/{tag}/"
required_assets = (
    "Spectral-Temper-Windows-x64.exe",
    "Spectral-Temper-macOS-universal.zip",
    "Spectral-Temper-Linux-x86_64.tar.gz",
    "Spectral-Temper.jsfx",
    "SHA256SUMS",
)
reapack_url = "https://raw.githubusercontent.com/Babinci/spectral-temper/main/index.xml"
dl_tag_re = re.compile(r"https://github\.com/Babinci/spectral-temper/releases/download/(v[^/\s)\"']+)/")
for name in ["README.md", "docs/INSTALL.md"]:
    doc = (root / name).read_text(encoding="utf-8")
    if version not in doc:
        sys.exit(f"Missing release identifier in {name}")
    found_tags = set(dl_tag_re.findall(doc))
    if not found_tags:
        sys.exit(f"Missing direct release download links in {name}")
    stale = sorted(t for t in found_tags if t != tag)
    if stale:
        sys.exit(f"Stale release download tag(s) {', '.join(stale)} in {name} (expected {tag})")
    for asset in required_assets:
        if download_base + asset not in doc:
            sys.exit(f"Missing direct download link for {asset} ({tag}) in {name}")
    if reapack_url not in doc:
        sys.exit(f"Missing ReaPack index URL in {name}")

index = ET.parse(root / "index.xml")
package = index.find("./category/reapack")
entries = package.findall("version")
names = [v.get("name") for v in entries]
if names[0] != version or len(set(names)) != len(names):
    sys.exit("Incorrect first entry or repeated version in ReaPack index")
url = f"https://raw.githubusercontent.com/Babinci/spectral-temper/{tag}/{quote(effect)}"
if entries[0].findtext("source") != url or package.get("name") != Path(effect).name:
    sys.exit("ReaPack source differs from release effect")
if len(sys.argv) > 2:
    dist = Path(sys.argv[2])
    expected = {"Spectral-Temper-" + suffix for suffix in (
        "Windows-x64.exe", "macOS-universal.zip", "Linux-x86_64.tar.gz")}
    engines = {
        "Spectral-Temper-engine-Linux-x86_64.so": b"\x7fELF",
        "Spectral-Temper-engine-Windows-x64.dll": b"MZ",
        "Spectral-Temper-engine-macOS-universal.dylib": b"\xca\xfe\xba\xbe",
    }
    jsfx = "Spectral-Temper.jsfx"
    if {p.name for p in dist.iterdir()} != expected | set(engines) | {jsfx}:
        sys.exit("Release inventory does not match expected artifacts")
    if (dist / jsfx).read_bytes() != (root / effect).read_bytes():
        sys.exit("Packaged JSFX differs from the tag")
    for name, magic in engines.items():
        data = (dist / name).read_bytes()
        if len(data) < 100000 or not data.startswith(magic):
            sys.exit("Damaged or truncated engine library " + name)
    for name in expected:
        if (dist / name).stat().st_size < 100000:
            sys.exit("Truncated package " + name)

sys.path.insert(0, str(Path(__file__).resolve().parent))
import public_text  # noqa: E402
public_text.check_repo(root)
print(f"{tag} metadata and public text OK")
