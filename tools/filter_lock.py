#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""The sound of Heron, Canopy and Swallow stays as it is in the last public version.

tests/e2e/filter-reference.txt holds measured curves of each filter. Two checks lock them:
  1. tools/gate measures the current sound. It must match the file. There is no exception.
  2. The file itself must match the last public version. This is checked in every full gate run and again before a release.
To change a filter on purpose, gate/filter-changes.txt needs a line for this version that names the filter, and the file
needs the new curves. That line is the only way.

  tools/filter_lock.py check [REV]                    compare the files (REV: a commit, without it the files on disk)
  tools/filter_lock.py measure TOOL FX.jsfx FILTER... measure these filters again and write their curves
"""
import hashlib
import re
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from datetime import datetime
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
REFERENCE, CHANGES = "tests/e2e/filter-reference.txt", "gate/filter-changes.txt"
FILTERS = ("Heron", "Canopy", "Swallow")
# The first reference, measured on the public 1.6.2. It counts until a public version holds the file.
FIRST = "ddd2efacdee4b7a41cbbf7a8af7d6284b718e7bfd4907f4bd91dde2e62e84d37"


def git(*args, root=ROOT):
    p = subprocess.run(["git", "-C", str(root), *args], capture_output=True, text=True)
    return p.stdout if p.returncode == 0 else None


def key(version):
    m = re.fullmatch(r"v?(\d+)\.(\d+)\.(\d+)", version.strip())
    return tuple(map(int, m.groups())) if m else None


def parts(text):
    """The curves of each filter, and everything else (signals, start values, tolerance) as "all"."""
    found = {name: [] for name in (*FILTERS, "all")}
    for line in (text or "").splitlines():
        if line.strip() and not line.startswith("#"):
            w = [x.strip() for x in line.split("|")]
            found[w[1] if w[0] == "curve" and w[1] in FILTERS else "all"].append(line.strip())
    return {name: sorted(lines) for name, lines in found.items()}


def allowed(text, version, now=None):
    """Which filters this version may change, and what is wrong with the lines that say so."""
    names, bad = set(), []
    for line in (text or "").splitlines():
        if not line.strip() or line.startswith("#"):
            continue
        w = [x.strip() for x in line.split("|")]
        try:
            v, name, day, words = w
            good = key(v) and name in FILTERS and datetime.strptime(day, "%Y-%m-%d %H:%M") <= (now or datetime.now()) and re.fullmatch(r'".{10,}"', words)
        except ValueError:
            good = False
        if not good:
            bad.append(f'{CHANGES}: this line needs a version, one filter, a date with the time and the words in quotes: {line.strip()[:120]}')
        elif key(v) == key(version):
            names.add(name)
    return names, bad


def problems(rev=None, root=ROOT):
    """Everything that stops these files from being released."""
    read = (lambda f: git("show", f"{rev}:{f}", root=root)) if rev else (lambda f: (Path(root) / f).read_text() if (Path(root) / f).is_file() else None)
    version, now = (read("version.txt") or "").strip(), read(REFERENCE)
    if not now:
        return [f"{REFERENCE} is missing"]
    names, bad = allowed(read(CHANGES), version)
    mine = key(version.split("-")[0])
    if not mine:
        return bad + [f"version.txt is not a version: {version}"]
    public = sorted((key(t), t) for t in (git("tag", "--list", "v*", root=root) or "").split() if key(t) and key(t) < mine)
    then, source = git("show", f"{public[-1][1]}:{REFERENCE}", root=root) if public else None, public[-1][1] if public else ""
    if then is None:
        if hashlib.sha256(now.encode()).hexdigest() != FIRST:
            bad.append(f"{REFERENCE} is not the one measured on 1.6.2, and no public version holds another")
        return bad
    a, b = parts(then), parts(now)
    for name in FILTERS:
        if a[name] != b[name] and name not in names:
            bad.append(f"the stored curves of {name} are not those of {source}, and {CHANGES} has no line for {name} in {version}")
    if a["all"] != b["all"] and names != set(FILTERS):
        bad.append(f"the signals, start values or tolerance in {REFERENCE} are not those of {source}: that needs a line for every filter in {CHANGES}")
    return bad


def measure(tool, fx, names):
    path = ROOT / REFERENCE
    lines = [x for x in path.read_text().splitlines() if not (x.startswith("curve |") and x.split("|")[1].strip() in names)]
    run = lambda i: subprocess.run([tool, "measure", path, fx, f"{i}/36"], capture_output=True, text=True, check=True).stdout
    with ThreadPoolExecutor(3) as pool:
        new = sorted(x for text in pool.map(run, range(36)) for x in text.splitlines() if x.split("|")[1].strip() in names)
    path.write_text("\n".join(lines + new) + "\n")
    print(f"{len(new)} curves written, sha256 {hashlib.sha256(path.read_bytes()).hexdigest()}")


if __name__ == "__main__":
    if sys.argv[1:2] == ["measure"] and len(sys.argv) > 4 and set(sys.argv[4:]) <= set(FILTERS):
        measure(sys.argv[2], sys.argv[3], sys.argv[4:])
    elif sys.argv[1:2] == ["check"]:
        found = problems(*sys.argv[2:3])
        for line in found:
            print(f"FAIL the filters are those of the last public version | {line}")
        if not found:
            print("PASS the filters are those of the last public version | stored curves, signals and tolerance")
        sys.exit(bool(found))
    else:
        sys.exit(__doc__)
