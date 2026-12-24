# SPDX-License-Identifier: GPL-3.0-or-later
"""Write the scripts the end-to-end checks run: scripts.py EFFECT.jsfx OUT_DIR [NAME]

NAME.jsfx         the effect as REAPER loads it, with the two host adaptations of tests/reference.py
With NAME "working" also:
working.native.jsfx  the effect exactly as src/embed.py puts it into the VST3 and CLAP
lives.*              working.* with 0.0.0 as its version number, for the random lives
sound.*              lives.* without the window (@gfx), for the sound sweeps, which never open it

A check that gets lives.* cannot depend on the version. One that gets sound.* cannot depend on the window either.
tools/reuse.py builds on that. The listed lives, the unit tests and REAPER get the real thing.
"""

import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "src"))
import native_embed  # noqa: E402


def without_version(s):
    """Replace the version in the three known places. Anywhere else it stays, and then a new version counts as a change."""
    m = re.search(r"^version:(\S+)$", s, re.M)
    if not m:
        return s
    s = s.replace(m[0] + "\n", "version:0.0.0\n", 1)
    return re.sub(rf'"(Help   -   Spectral Temper )?{re.escape(m[1])}"', r'"\g<1>0.0.0"', s)


def without_window(s):
    """Cut from @gfx to the next section or the end."""
    return re.sub(r"^@gfx\b.*?(?=^@[a-z]+|\Z)", "", s, flags=re.M | re.S)


if __name__ == "__main__":
    effect, out = map(Path, sys.argv[1:3])
    name = sys.argv[3] if len(sys.argv) > 3 else "working"
    s = re.sub(r"slider_automate\((slider\(\w+\)),[-]?1\)", r"slider_automate(\1)", effect.read_text())
    s = s.replace("removed[i]=1;", "removed[i]=0;")
    out.mkdir(parents=True, exist_ok=True)
    (out / f"{name}.jsfx").write_text(s)
    if name == "working":
        native = native_embed.transform(s).replace("@init", "@init\nnative_host=1;", 1)
        for kind, text in ((".jsfx", s), (".native.jsfx", native)):
            (out / f"working{kind}").write_text(text)
            (out / f"lives{kind}").write_text(without_version(text))
            (out / f"sound{kind}").write_text(without_window(without_version(text)))
