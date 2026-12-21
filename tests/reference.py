# SPDX-License-Identifier: GPL-3.0-or-later
"""Generate a test-only ysfx translation unit from the pinned two-engine audio snapshot."""

import hashlib
import re
import sys
from pathlib import Path

root = Path(sys.argv[1]) / "sources"
data = Path(__file__).with_name("engine.golden.eel").read_bytes()
if hashlib.sha256(data).hexdigest() != "e4964d4696082334031dbfb57290c91b2df657559b4a8bcadca3a2c7086e6423":
    raise ValueError("Unexpected audio reference")
source = (root / "ysfx.cpp").read_text()
if source.count('#include "sfs.inc"') != 1:
    raise ValueError("Expected the embedded reader")


def make_reader(name, script):
    # Adapt the host API only. Neither reader gets the native DSP transform.
    s = re.sub(rb"slider_automate\((slider\(\w+\)),[-]?1\)", rb"slider_automate(\1)", script)
    s = s.replace(b"removed[i]=1;", b"removed[i]=0;")
    if b"sfs_native_block=1" in s:
        raise ValueError("Expected standalone JSFX")
    Path(name + ".inc").write_text(
        "\n".join(",".join(map(str, s[i : i + 32])) + "," for i in range(0, len(s), 32))
    )
    Path(name + ".cpp").write_text(source.replace('"sfs.inc"', f'"{name}.inc"'))


make_reader("golden", data)
make_reader("standalone", (Path(__file__).resolve().parents[1] / "Effects/Spectral Flex Shaper.jsfx").read_bytes())
