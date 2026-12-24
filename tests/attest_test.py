#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""tools/attest.py: the attested tree is the commit's tree without gate/attestation.json, and a release
needs a green attestation of exactly the released files. Runs in a throwaway Git repository."""
import hashlib, json, subprocess, sys, tempfile
from datetime import datetime
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "tools"))
import attest  # noqa: E402
import filter_lock  # noqa: E402

STAGES = [{"stage": s, "checks": 3, "failed": 0, "known": 0, "seconds": 1} for s in attest.FULL_STAGES]
failures = 0


def check(ok, what):
    global failures
    print(("PASS " if ok else "FAIL ") + what)
    failures += not ok


with tempfile.TemporaryDirectory() as d:
    root = Path(d)
    git = lambda *a: subprocess.run(["git", "-C", d, *a], capture_output=True, text=True, check=True).stdout.strip()
    git("init", "-q", "-b", "main"); git("config", "user.email", "t@example.invalid"); git("config", "user.name", "t")
    (root / "version.txt").write_text("1.0.0-beta.8\n")
    (root / "CHANGELOG.md").write_text("# Changelog\n\n## 1.0.0-beta.8\n\n- x\n\n## 1.0.0-beta.7\n")
    (root / "a.txt").write_text("one\n")
    curves = "tolerance | 0.1\n" + "".join(f"curve | {f} | Live | one point | 75 | 12 | -6.00 -9.00\n" for f in filter_lock.FILTERS)
    (root / "tests/e2e").mkdir(parents=True); (root / "gate").mkdir()
    (root / filter_lock.REFERENCE).write_text(curves); (root / filter_lock.CHANGES).write_text("# version | filter | date | words\n")
    filter_lock.FIRST = hashlib.sha256(curves.encode()).hexdigest()
    git("add", "-A"); git("commit", "-q", "-m", "base"); git("tag", "v1.0.0-beta.7", "HEAD")

    # 1. Without an attestation the attested tree is the commit's own tree.
    check(attest.attested_tree("HEAD", root) == git("rev-parse", "HEAD^{tree}"), "attested tree = commit tree when there is no attestation")
    tested = attest.attested_tree("HEAD", root)

    # 2. A green attestation committed on top: the attested tree is unchanged, verify passes.
    attest.write(STAGES, "full", "", root)
    git("add", "-A"); git("commit", "-q", "-m", "attest")
    check(attest.attested_tree("HEAD", root) == tested, "adding gate/attestation.json leaves the attested tree unchanged")
    check(git("rev-parse", "HEAD^{tree}") != tested, "...while the commit's own tree did change")
    check(attest.problems("HEAD", "1.0.0-beta.8", root) == [], "green attestation of these files: accepted")
    check(attest.release_problems("HEAD", root) == [], "version above the latest tag with its CHANGELOG section: accepted")

    # 3. Any other change after the gate: refused.
    (root / "a.txt").write_text("two\n"); git("commit", "-qam", "change after the gate")
    check(any("tree" in p for p in attest.problems("HEAD", None, root)), "a file changed after the gate: refused")

    # 4. A red attestation of the right tree: refused.
    git("reset", "-q", "--hard", "HEAD~1")
    r = json.loads((root / attest.PATH).read_text()); r["stages"][4]["failed"] = 1; r["stages"][4]["passed"] = False; r["verdict"] = "RED"
    (root / attest.PATH).write_text(json.dumps(r)); git("commit", "-qam", "red")
    p = attest.problems("HEAD", None, root)
    check(any("twin" in x for x in p) and any("verdict" in x for x in p), "a red stage: refused")

    # 5. A doctored attestation that says GREEN but lists a failure: refused.
    r["verdict"] = "GREEN"; (root / attest.PATH).write_text(json.dumps(r)); git("commit", "-qam", "doctored")
    check(any("twin" in x for x in attest.problems("HEAD", None, root)), "GREEN verdict with a failed stage: refused")

    # 6. A stage left out (a partial run): refused.
    r = json.loads(json.dumps(r)); r["stages"] = [s | {"failed": 0, "passed": True} for s in r["stages"] if s["stage"] != "reaper"]
    (root / attest.PATH).write_text(json.dumps(r)); git("commit", "-qam", "partial")
    check(any("missing: reaper" in x for x in attest.problems("HEAD", None, root)), "a run without the real REAPER stage: refused")

    r["stages"] = [s for s in STAGES if s["stage"] != "update"]
    (root / attest.PATH).write_text(json.dumps(r)); git("commit", "-qam", "no update test")
    check(any("missing: update" in x for x in attest.problems("HEAD", None, root)), "a run without the Update button stage: refused")

    # Results of an earlier run do not count, not even well named ones.
    for reused in ([{"part": "random lives", "tested_commit": "a" * 40, "committed": True, "time": r["time"]}], []):
        r["stages"] = [s | {"passed": True} | ({"reused": reused} if s["stage"] == "twin" else {}) for s in STAGES]
        (root / attest.PATH).write_text(json.dumps(r)); git("commit", "-q", "--allow-empty", "-am", "reuse")
        check(attest.problems("HEAD", None, root) == ["stage twin: takes over results of an earlier run, a release needs a full run"], f"a stage with {len(reused)} reused parts: refused")

    # 7. Version rules.
    git("reset", "-q", "--hard", "HEAD~6")
    git("tag", "v1.0.0-beta.8", "HEAD~1")
    check(any("not higher" in x for x in attest.release_problems("HEAD", root)), "version not above the latest tag: refused")
    git("tag", "-d", "v1.0.0-beta.8")
    (root / "CHANGELOG.md").write_text("# Changelog\n\n## Unreleased\n\n- x\n")
    git("commit", "-qam", "no section")
    check(any("no '## 1.0.0-beta.8'" in x for x in attest.release_problems("HEAD", root)), "CHANGELOG without the version's section: refused")
    check(attest.version_key("1.0.0-beta.10") > attest.version_key("1.0.0-beta.9") > attest.version_key("1.0.0-beta.8") and
          attest.version_key("1.0.0") > attest.version_key("1.0.0-rc.1"), "versions sort as semantic versions")

    # The filters stay as in the last public version, unless this version names the filter.
    git("checkout", "-q", "--detach")
    (root / "CHANGELOG.md").write_text("# Changelog\n\n## 1.0.1\n\n- x\n"); (root / "version.txt").write_text("1.0.1\n")
    git("commit", "-qam", "next")

    def lock(text=None, line=""):
        (root / filter_lock.REFERENCE).write_text(text or curves)
        (root / filter_lock.CHANGES).write_text("# version | filter | date | words\n" + line)
        git("commit", "-q", "--allow-empty", "-am", "filters")
        return attest.release_problems("HEAD", root)
    heron = curves.replace("Heron | Live | one point | 75 | 12 | -6.00", "Heron | Live | one point | 75 | 12 | -6.20")
    today = datetime.now().strftime("%Y-%m-%d")
    yes = f'1.0.1 | Heron | {today} 00:00 | "Heron may cut a little deeper"\n'
    check(any("not the one measured" in p for p in lock(heron)), "before a public version holds the curves, only the first ones count")
    lock(); git("tag", "v1.0.0", "HEAD")
    check(lock() == [], "the curves of the last public version: accepted")
    check(any("Heron" in p for p in lock(heron)), "other curves of a filter: refused")
    check(lock(heron, yes) == [], "other curves with a line for this filter and version: accepted")
    check(any("Heron" in p for p in lock(heron, yes.replace("Heron", "Canopy"))), "a line for another filter: refused")
    check(any("Heron" in p for p in lock(heron, yes.replace("1.0.1", "1.0.0"))), "a line for another version: refused")
    check(any("needs a version" in p for p in lock(heron, yes.replace('"', ""))), "a line without quoted words: refused")
    check(lock(heron, yes.replace(today, "2999-01-01")) != [], "a line with a date to come: refused")
    check(lock(heron, yes.replace(" 00:00", "")) != [], "a line without the time: refused")
    check(any("tolerance" in p for p in lock(curves.replace("| 0.1\n", "| 3\n"), yes)), "a wider tolerance: refused")
    check(any("Swallow" in p for p in lock("".join(x for x in curves.splitlines(True) if "Swallow" not in x), yes)), "a filter left out of the curves: refused")
    git("rm", "-q", filter_lock.REFERENCE); git("commit", "-qm", "gone")
    check(any("missing" in p for p in attest.release_problems("HEAD", root)), "no curves at all: refused")
    git("tag", "-d", "v1.0.0"); git("checkout", "-q", "main")

    # 8. Commit message and author/committer identity hygiene in attest.problems.
    git("reset", "-q", "--hard", "HEAD~1")
    trailer = "Co-" + "Authored-By: " + "Cla" + "ude <noreply@" + "anthro" + "pic.com>"
    git("commit", "--allow-empty", "-q", "-m", "Empty attest\n\n" + trailer)
    check(any("commit-ai-process" in x for x in attest.problems("HEAD", None, root)),
          "commit with AI trailer: refused by attest.problems")
    git("reset", "-q", "--hard", "HEAD~1")
    git("config", "user.email", "dev@" + "gm" + "ail.com")
    git("commit", "--allow-empty", "-q", "-m", "Clean message with personal email")
    check(any("commit-identity-email" in x for x in attest.problems("HEAD", None, root)),
          "commit with personal email: refused by attest.problems")

print(f"{'all attestation checks passed' if not failures else f'{failures} attestation checks FAILED'}")
sys.exit(1 if failures else 0)
