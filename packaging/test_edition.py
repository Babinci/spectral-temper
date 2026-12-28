# SPDX-License-Identifier: GPL-3.0-or-later
"""Write the script of a test build that stands beside the released plug-in: test_edition.py EFFECT.jsfx NAME OUT.jsfx

Only names change: the title in the plug-in list and in the window, and the version text. The sound code is not touched.
CMakeLists.txt uses this when SFS_TEST_EDITION is set.
"""

import sys
from pathlib import Path

RELEASED = "Spectral Temper"


def edition(text, name):
    version = next(line.split(":", 1)[1].strip() for line in text.splitlines() if line.startswith("version:"))
    full = f"{RELEASED} {name}"
    for old, new, count in (
        (f"desc:{RELEASED}\n", f"desc:{full}\n", 1),
        (f'gfx_measurestr("{RELEASED}",', f'gfx_measurestr("{full}",', 1),
        (f'2,c_text,"{RELEASED}")', f'2,c_text,"{full}")', 1),
        (f"{RELEASED} {version}", f"{full}, test version", 1),
        (f'c_dim,"{version}")', f'c_dim,"{version} test")', 1),
    ):
        if text.count(old) != count:
            raise SystemExit(f"test_edition.py: expected {count} x {old!r}, found {text.count(old)}")
        text = text.replace(old, new)
    return text


if __name__ == "__main__":
    source, name, out = Path(sys.argv[1]), sys.argv[2], Path(sys.argv[3])
    text = edition(source.read_text(encoding="utf-8"), name)
    if not out.exists() or out.read_text(encoding="utf-8") != text:
        out.write_text(text, encoding="utf-8")
