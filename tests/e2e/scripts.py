# SPDX-License-Identifier: GPL-3.0-or-later
"""Write the three scripts the end-to-end checks run: scripts.py EFFECT.jsfx OUT_DIR [NAME]

NAME.jsfx         the effect as REAPER loads it, with the two host adaptations of tests/reference.py
NAME.native.jsfx  the effect exactly as src/embed.py puts it into the VST3 and CLAP (only with NAME "working")
"""

import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "src"))
import native_embed  # noqa: E402

effect, out = map(Path, sys.argv[1:3])
name = sys.argv[3] if len(sys.argv) > 3 else "working"
s = re.sub(r"slider_automate\((slider\(\w+\)),[-]?1\)", r"slider_automate(\1)", effect.read_text())
s = s.replace("removed[i]=1;", "removed[i]=0;")
out.mkdir(parents=True, exist_ok=True)
(out / f"{name}.jsfx").write_text(s)
if name == "working":
    (out / f"{name}.native.jsfx").write_text(native_embed.transform(s).replace("@init", "@init\nnative_host=1;", 1))
