# SPDX-License-Identifier: GPL-3.0-or-later
"""Verify Windows PE binaries link the MSVC runtime statically (no MSVCP140/VCRUNTIME140/UCRT imports).

Usage:
  python packaging/check-win-imports.py                 # check staged VST3, bundled engine DLL, CLAP, and dist engine DLL
  python packaging/check-win-imports.py <pe> [<pe>...]  # check explicit PE files
  python packaging/check-win-imports.py --selftest      # verify parser and forbidden-DLL matcher
"""
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path

FORBIDDEN_RE = re.compile(
    r"^(?:msvcp\d+.*|vcruntime\d+.*|concrt\d+.*|vcomp\d+.*|msvcr\d+.*|ucrtbase.*|api-ms-win-crt-.*)\.dll$",
    re.I,
)
DUMPBIN_SECTION_RE = re.compile(r"Image has the following (?:delay load )?dependencies:", re.I)
OBJDUMP_DLL_RE = re.compile(r"^\s*DLL Name:\s*(\S+\.dll)\s*$", re.I)


def find_dumpbin() -> str | None:
    if hit := shutil.which("dumpbin"):
        return hit
    vswhere = Path(os.environ.get("ProgramFiles(x86)", r"C:\Program Files (x86)")) / (
        r"Microsoft Visual Studio\Installer\vswhere.exe"
    )
    if vswhere.is_file():
        r = subprocess.run(
            [
                str(vswhere),
                "-latest",
                "-products",
                "*",
                "-requires",
                "Microsoft.VisualStudio.Component.VC.Tools.x86.x64",
                "-property",
                "installationPath",
            ],
            capture_output=True,
            text=True,
            check=False,
        )
        install = r.stdout.strip()
        if install:
            for pattern in (
                "VC/Tools/MSVC/*/bin/Hostx64/x64/dumpbin.exe",
                "VC/Tools/MSVC/*/bin/Hostx86/x64/dumpbin.exe",
                "VC/Tools/MSVC/*/bin/Hostx64/x86/dumpbin.exe",
            ):
                hits = sorted(Path(install).glob(pattern), reverse=True)
                if hits:
                    return str(hits[0])
    return None


def parse_dumpbin(text: str) -> list[str]:
    dlls: list[str] = []
    in_section = False
    for raw in text.splitlines():
        line = raw.strip()
        if DUMPBIN_SECTION_RE.search(line):
            in_section = True
            continue
        if in_section:
            if not line:
                continue
            if line.lower() == "summary" or line.endswith(":"):
                in_section = False
                continue
            if line.lower().endswith(".dll") and " " not in line:
                dlls.append(line)
    return dlls


def parse_objdump(text: str) -> list[str]:
    return [m.group(1) for line in text.splitlines() if (m := OBJDUMP_DLL_RE.match(line))]


def inspect_pe(path: Path) -> tuple[str, list[str]]:
    if not path.is_file():
        raise SystemExit(f"Missing Windows binary: {path}")
    if path.read_bytes()[:2] != b"MZ":
        raise SystemExit(f"Not a Windows PE binary (missing MZ header): {path}")
    if sys.platform == "win32":
        if dumpbin := find_dumpbin():
            p = subprocess.run([dumpbin, "/nologo", "/dependents", str(path)], capture_output=True, text=True, check=True)
            return "dumpbin", parse_dumpbin(p.stdout)
    for tool in ("llvm-objdump", "objdump"):
        if exe := shutil.which(tool):
            p = subprocess.run([exe, "-p", str(path)], capture_output=True, text=True, check=True)
            return tool, parse_objdump(p.stdout)
    raise SystemExit("Neither dumpbin nor objdump/llvm-objdump was found to inspect Windows PE imports")


def default_targets(root: Path) -> list[Path]:
    vst3_dir = root / "stage/Spectral Temper.vst3/Contents/x86_64-win"
    bundled_engines = sorted(vst3_dir.glob("engine-*.dll"))
    if len(bundled_engines) != 1:
        raise SystemExit(f"Expected 1 bundled engine DLL in {vst3_dir} (found {bundled_engines})")
    return [
        vst3_dir / "Spectral Temper.vst3",
        bundled_engines[0],
        root / "stage/Spectral Temper.clap",
        root / "dist/Spectral-Temper-engine-Windows-x64.dll",
    ]


def forbidden_imports(dlls: list[str]) -> list[str]:
    return [d for d in dlls if FORBIDDEN_RE.match(d)]


def selftest() -> None:
    sample_dynamic_dumpbin = """
Dump of file Spectral-Temper-engine-Windows-x64.dll

File Type: DLL

  Image has the following dependencies:

    KERNEL32.dll
    MSVCP140.dll
    VCRUNTIME140.dll
    VCRUNTIME140_1.dll
    api-ms-win-crt-runtime-l1-1-0.dll

  Summary
"""
    sample_static_dumpbin = """
Dump of file Spectral-Temper-engine-Windows-x64.dll

File Type: DLL

  Image has the following dependencies:

    KERNEL32.dll
    USER32.dll
    GDI32.dll
    ADVAPI32.dll

  Summary
"""
    sample_delay_dumpbin = """
  Image has the following dependencies:
    KERNEL32.dll
  Image has the following delay load dependencies:
    ucrtbase.dll
  Summary
"""
    sample_objdump = """
\tDLL Name: KERNEL32.dll
\tDLL Name: MSVCP140.dll
\tDLL Name: VCRUNTIME140_1.dll
"""
    dyn = parse_dumpbin(sample_dynamic_dumpbin)
    assert forbidden_imports(dyn) == [
        "MSVCP140.dll",
        "VCRUNTIME140.dll",
        "VCRUNTIME140_1.dll",
        "api-ms-win-crt-runtime-l1-1-0.dll",
    ], dyn
    assert forbidden_imports(parse_dumpbin(sample_static_dumpbin)) == []
    assert forbidden_imports(parse_dumpbin(sample_delay_dumpbin)) == ["ucrtbase.dll"]
    assert forbidden_imports(parse_objdump(sample_objdump)) == ["MSVCP140.dll", "VCRUNTIME140_1.dll"]
    print("check-win-imports selftest OK")


def main() -> None:
    if sys.argv[1:] == ["--selftest"]:
        selftest()
        return
    root = Path(__file__).resolve().parents[1]
    targets = [Path(a) for a in sys.argv[1:]] if len(sys.argv) > 1 else default_targets(root)
    if not targets:
        raise SystemExit("No PE files to inspect")
    failures: list[str] = []
    for target in targets:
        tool, dlls = inspect_pe(target)
        if not dlls:
            failures.append(f"{target}: {tool} reported 0 DLL imports (unexpected)")
            continue
        bad = forbidden_imports(dlls)
        size_mb = target.stat().st_size / (1024 * 1024)
        print(f"[{tool}] {target} ({size_mb:.2f} MiB): {', '.join(dlls)}")
        if bad:
            failures.append(f"{target}: forbidden dynamic CRT imports: {', '.join(bad)}")
    if failures:
        raise SystemExit("Windows static CRT check FAILED:\n  " + "\n  ".join(failures))
    print(f"Windows static CRT check OK ({len(targets)} binaries, 0 dynamic MSVC/UCRT runtime imports)")


if __name__ == "__main__":
    main()
