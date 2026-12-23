# SPDX-License-Identifier: GPL-3.0-or-later
"""The contract and the checks may not shrink quietly: contract_rules.py REPOSITORY [TAG]

Compares this version with the last release tag. Prints PASS or FAIL lines for tools/gate.
  - A promise in contract.txt that changed or left, and every exception, needs a row in contract-decisions.txt.
    For a change the row must be new since the tag.
  - A check that left the tests needs a row in removed.txt that names what replaces it.
"""

import fnmatch
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(sys.argv[1])
E2E = "tests/e2e/"
failures = 0


def git(*args):
    p = subprocess.run(["git", "-C", str(ROOT), *args], capture_output=True, text=True, errors="replace")
    return p.stdout if p.returncode == 0 else None


def report(ok, name, text):
    global failures
    failures += not ok
    print(f"{'PASS' if ok else 'FAIL'} {name} | {text}", flush=True)


def last_tag():
    tags = [t for t in (git("tag", "-l", "v*", "--merged", "HEAD") or "").split() if "-" not in t]
    return max(tags, key=lambda t: [int(x) for x in re.findall(r"\d+", t)], default=None)


class Version:
    """The files of a tag, or of the working folder."""

    def __init__(self, tag=None):
        self.tag = tag

    def read(self, path):
        if self.tag:
            return git("show", f"{self.tag}:{path}") or ""
        file = ROOT / path
        return file.read_text() if file.exists() else ""

    def rows(self, path):
        return [[x.strip() for x in line.split("|")] for line in self.read(path).splitlines() if line.strip() and line[0] != "#"]

    def promises(self):
        """Every line of the contract under a short name, with the numbers behind it."""
        out = {}
        for r in self.rows(E2E + "contract.txt"):
            keys = {"base": 1, "filters": 1, "silent": 2, "scene": 2, "except": 3}.get(r[0], 5)
            out[" / ".join(r[:keys])] = r[keys:]
        return out

    def checks(self):
        cmake, render = self.read("tests/CMakeLists.txt"), self.read("tests/render.cpp")
        sweep, host = self.read(E2E + "sweep.cpp"), self.read(E2E + "reaper/real_host.py")
        names = {f"ctest {x}" for x in re.findall(r"add_test\(NAME (\S+)", cmake)}
        names |= {f"render {x}" for x in re.findall(r'require\([^;]*?"([^"\n]+)"[^;"]*\);', render)}
        names |= {f"sweep {x}" for x in re.findall(r'if\(cmd=="(\w+)"\)', sweep)}
        if m := re.search(r'"parts", nargs="\?", default="([^"]+)"', host):
            names |= {f"reaper {x}" for x in m[1].split(",")}
        names |= {f"seeded {x}" for x in re.findall(r'\{"name": "([^"]+)"', self.read(E2E + "seeded.py"))}
        names |= {f"regression {r}" for r in self.read(E2E + "regressions.txt").splitlines() if r.strip() and r[0] != "#"}
        return names


def main():
    tag = sys.argv[2] if len(sys.argv) > 2 else last_tag()
    if not tag or git("rev-parse", "--verify", "-q", tag + "^{commit}") is None:
        report(False, "contract rules", "no release tag in this clone; run git fetch --tags")
        return
    now, then = Version(), Version(tag)
    old_rows = {tuple(r) for r in then.rows(E2E + "contract-decisions.txt")}
    rows = now.rows(E2E + "contract-decisions.txt")
    fresh = [r for r in rows if tuple(r) not in old_rows]
    short = [r for r in rows if len(r) < 4 or not all(r[:4]) or not re.fullmatch(r"\d{4}-\d\d-\d\d", r[0])]
    report(not short, "decisions are complete", f"a row needs a date, a line, what changes and why: {short[0]}" if short else f"{len(rows)} rows")

    def decided(name, among):
        return any(fnmatch.fnmatchcase(name, r[1]) for r in among if len(r) > 1)

    a, b = then.promises(), now.promises()
    report(bool(b), "the contract is there", f"{len(b)} lines")
    if a:
        moved = [k for k, v in a.items() if b.get(k) != v]
        loose = [k for k in moved if not decided(k, fresh)]
        for k in loose[:20]:
            what = "left the contract" if k not in b else f"was {a[k]}, is {b[k]}"
            report(False, f"promise {k}", f"{what} since {tag}, and contract-decisions.txt has no new row for it")
        report(not loose, "promises since the last release", f"{len(moved)} changed, {len(loose)} without a decision")
    else:
        report(True, "promises since the last release", f"{tag} had no contract yet")
    for k in b:
        if k.startswith("except / "):
            ok = decided(k, rows)
            report(ok, f"exception {k[9:]}", "has a decision" if ok else "contract-decisions.txt has no row for it")

    before = then.checks()
    gone = sorted(before - now.checks())
    removed = [r for r in now.rows(E2E + "removed.txt") if len(r) >= 3 and all(r[:3])]
    lost = [n for n in gone if not any(fnmatch.fnmatchcase(n, r[0]) for r in removed)]
    for n in lost[:30]:
        report(False, f"removed check {n}", f"it ran in {tag}. Put it back, or add a row to removed.txt: what replaces it and why it left")
    report(not lost, "no check left quietly", f"{len(gone)} of {len(before)} checks left since {tag}, {len(lost)} without a word")


main()
sys.exit(bool(failures))
