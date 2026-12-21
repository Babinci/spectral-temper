# SPDX-License-Identifier: GPL-3.0-or-later
"""The permanent C ABI contract between the thin host shim and versioned engine libraries.

An engine shared library (engine-<version>.so / .dll / .dylib) loads into any
Spectral Temper VST3/CLAP shim with the same SFS_SHIM_ABI number. DSP kernels,
ysfx, UI script, help cards, presets and fonts live inside the engine library,
so changing them does NOT break compatibility and swaps live in place.

Only changing src/EngineApi.h can break the shim/engine C ABI; bump `abi` in
src/native/engine-abi.txt (and SFS_SHIM_ABI in EngineApi.h) when a breaking ABI
change is unavoidable, or run `accept` for a backwards-compatible comment/doc edit.

usage: engine_abi.py check | accept | bump
"""

import hashlib
import re
import sys
from pathlib import Path

root = Path(__file__).resolve().parents[1]
record = root / "src/native/engine-abi.txt"
CONTRACT = ["src/EngineApi.h"]


def _files(paths):
    out = []
    for p in paths:
        p = root / p
        out += sorted(f for f in p.rglob("*") if f.is_file()) if p.is_dir() else [p]
    return [f for f in out if "__pycache__" not in f.parts and f != record]


def _digest(paths):
    h = hashlib.sha256()
    for f in _files(paths):
        h.update(f.relative_to(root).as_posix().encode() + b"\0")
        h.update(f.read_bytes().replace(b"\r\n", b"\n") + b"\0")
    return h.hexdigest()


def fingerprint():
    return _digest(CONTRACT)


def header_abi():
    text = (root / "src/EngineApi.h").read_text(encoding="utf-8")
    m = re.search(r"#define\s+SFS_SHIM_ABI\s+(\d+)u?", text)
    if not m:
        raise ValueError("Missing SFS_SHIM_ABI in src/EngineApi.h")
    return int(m.group(1))


def read():
    fields = dict(line.split("=", 1) for line in record.read_text().split() if "=" in line)
    return int(fields["abi"]), fields["fingerprint"]


def write(abi):
    record.write_text(f"abi={abi}\nfingerprint={fingerprint()}\n")


if __name__ == "__main__":
    mode = sys.argv[1] if len(sys.argv) > 1 else "check"
    abi, saved = read()
    hdr = header_abi()
    if mode == "check":
        if abi != hdr:
            sys.exit(f"src/native/engine-abi.txt has abi={abi}, but src/EngineApi.h defines SFS_SHIM_ABI {hdr}")
        if saved != fingerprint():
            sys.exit("The shim/engine C ABI header changed (src/EngineApi.h).\n"
                     "If engine libraries built from this tree no longer fit the previous shim, bump SFS_SHIM_ABI and run\n"
                     "  python3 src/engine_abi.py bump\nelse\n  python3 src/engine_abi.py accept")
        print(f"shim ABI {abi}: contract fingerprint matches")
    elif mode == "accept":
        write(hdr)
        print(f"shim ABI {hdr}: fingerprint refreshed")
    elif mode == "bump":
        write(hdr)
        print(f"shim ABI {hdr}")
    else:
        sys.exit(__doc__)
