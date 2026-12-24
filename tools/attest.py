#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Gate attestations: proof that `tools/gate full` passed on exactly the files of a commit.

The attested tree of a commit is the Git tree of that commit with the one file gate/attestation.json
left out. It is what `git write-tree` gives for an index made from the commit minus that file, so an
attestation can sit in the commit it describes. A commit without the file has the same attested tree as
its own tree.

  tools/attest.py tree [REV]                 print the attested tree of REV (default HEAD)
  tools/attest.py write --stages FILE ...    write gate/attestation.json for HEAD (used by tools/gate)
  tools/attest.py verify [REV] [--version V] exit 0 only if REV holds a green attestation of its own files
"""
import argparse, json, os, platform, re, subprocess, sys, tempfile
from datetime import datetime, timezone
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
PATH = "gate/attestation.json"
SCHEMA = 1
ISO = "%Y-%m-%dT%H:%M:%SZ"
# Every stage a full run has; an attestation that misses one is not a full run.
FULL_STAGES = ["build", "release", "portability", "ctest", "twin", "shell", "contract", "sound", "reaper", "update"]

sys.path[:0] = [str(ROOT / "packaging"), str(ROOT / "tools")]
import filter_lock  # noqa: E402
try:
    import public_text  # noqa: E402
except ImportError:
    public_text = None


def git(*args, env=None, root=ROOT):
    return subprocess.run(["git", "-C", str(root), *args], capture_output=True, text=True, check=True,
                          env=env).stdout.strip()


def attested_tree(rev="HEAD", root=ROOT):
    """The tree of REV without gate/attestation.json."""
    with tempfile.TemporaryDirectory() as d:
        env = dict(os.environ, GIT_INDEX_FILE=str(Path(d) / "index"))
        git("read-tree", rev, env=env, root=root)
        git("rm", "--cached", "--quiet", "--ignore-unmatch", PATH, env=env, root=root)
        return git("write-tree", env=env, root=root)


def reaper_version(reaper):
    try:
        first = (Path(reaper).resolve().parent / "whatsnew.txt").read_text(errors="replace").splitlines()[0]
        return first.split(" - ")[0].strip()
    except (OSError, IndexError, TypeError):
        return "unknown"


def write(stages, tier, reaper, root=ROOT):
    """stages: [{"stage", "checks", "failed", "known", "seconds"}] from a run with no stage left out."""
    record = {
        "schema": SCHEMA,
        "tree": attested_tree("HEAD", root),
        "tested_commit": git("rev-parse", "HEAD", root=root),
        "version": (root / "version.txt").read_text().strip(),
        "gate": tier,
        "verdict": "GREEN" if all(s["failed"] == 0 for s in stages) else "RED",
        "stages": [dict(s, passed=s["failed"] == 0) for s in stages],
        "time": datetime.now(timezone.utc).strftime(ISO),
        # The host is described, not named: the repository is public.
        "host": f"{platform.system()} {platform.machine()}, {os.cpu_count()} threads",
        "reaper": reaper_version(reaper),
    }
    out = root / PATH
    out.parent.mkdir(exist_ok=True)
    out.write_text(json.dumps(record, indent=1) + "\n")
    return record


def version_key(v):
    """1.0.0-beta.8 -> sortable; a plain release sorts after its pre-releases."""
    m = re.fullmatch(r"v?(\d+)\.(\d+)\.(\d+)(?:-([0-9A-Za-z.-]+))?", v)
    if not m:
        raise ValueError(f"not a version: {v}")
    pre = m.group(4)
    parts = tuple((0, int(p), "") if p.isdigit() else (1, 0, p) for p in pre.split(".")) if pre else ((2, 0, ""),)
    return (int(m.group(1)), int(m.group(2)), int(m.group(3)), parts)


def latest_tag(root=ROOT):
    tags = [t for t in git("tag", "--list", "v*", root=root).split() if re.fullmatch(r"v\d+\.\d+\.\d+(-[0-9A-Za-z.-]+)?", t)]
    return max(tags, key=version_key) if tags else None


def problems(rev="HEAD", version=None, root=ROOT):
    """Everything that stops REV from being released; empty means it may be tagged."""
    try:
        record = json.loads(git("show", f"{rev}:{PATH}", root=root))
    except subprocess.CalledProcessError:
        return [f"{rev} holds no {PATH}"]
    except json.JSONDecodeError as e:
        return [f"{PATH} is not JSON: {e}"]
    bad = []
    if record.get("schema") != SCHEMA:
        bad.append(f"schema {record.get('schema')} is not {SCHEMA}")
    want = attested_tree(rev, root)
    if record.get("tree") != want:
        bad.append(f"the gate ran on tree {record.get('tree')}, but these files are tree {want}")
    if record.get("gate") not in ("full", "nightly"):
        bad.append(f"gate tier {record.get('gate')!r} is not full")
    stages = {s.get("stage"): s for s in record.get("stages", [])}
    if missing := [s for s in FULL_STAGES if s not in stages]:
        bad.append(f"stages missing: {', '.join(missing)}")
    for name, s in stages.items():
        if s.get("failed") != 0 or not s.get("passed") or not s.get("checks"):
            bad.append(f"stage {name}: {s.get('failed')} of {s.get('checks')} checks failed")
        if "reused" in s:
            bad.append(f"stage {name}: takes over results of an earlier run, a release needs a full run")
    if record.get("verdict") != "GREEN":
        bad.append(f"verdict {record.get('verdict')}")
    file_version = git("show", f"{rev}:version.txt", root=root).strip()
    if record.get("version") != file_version:
        bad.append(f"attestation is for {record.get('version')}, version.txt says {file_version}")
    if version and version != file_version:
        bad.append(f"asked to release {version}, version.txt says {file_version}")
    if public_text is not None:
        bad.extend(public_text.scan_git_history(Path(root), rev))
    return bad


def release_problems(rev="HEAD", root=ROOT):
    """The checks for a new version on top of a valid attestation."""
    v = git("show", f"{rev}:version.txt", root=root).strip()
    bad = []
    try:
        version_key(v)
    except ValueError as e:
        return [str(e)]
    if (tag := latest_tag(root)) and version_key(v) <= version_key(tag):
        bad.append(f"version {v} is not higher than the latest tag {tag}")
    if git("tag", "--list", f"v{v}", root=root):
        bad.append(f"tag v{v} exists already")
    changelog = git("show", f"{rev}:CHANGELOG.md", root=root)
    if not re.search(rf"^## {re.escape(v)}\s*$", changelog, re.M):
        bad.append(f"CHANGELOG.md has no '## {v}' section")
    if re.search(r"^## Unreleased\s*$", changelog, re.M):
        bad.append("CHANGELOG.md still has an Unreleased section: move it under the version")
    bad += filter_lock.problems(rev, root)
    return bad


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = a.add_subparsers(dest="cmd", required=True)
    t = sub.add_parser("tree"); t.add_argument("rev", nargs="?", default="HEAD")
    w = sub.add_parser("write"); w.add_argument("--stages", required=True); w.add_argument("--tier", default="full"); w.add_argument("--reaper", default="")
    v = sub.add_parser("verify"); v.add_argument("rev", nargs="?", default="HEAD"); v.add_argument("--version"); v.add_argument("--release", action="store_true", help="also check version and CHANGELOG for a new tag")
    o = a.parse_args()
    if o.cmd == "tree":
        print(attested_tree(o.rev))
    elif o.cmd == "write":
        r = write(json.loads(Path(o.stages).read_text()), o.tier, o.reaper)
        print(f"{PATH}: {r['verdict']} for tree {r['tree']}")
    else:
        bad = problems(o.rev, o.version) + (release_problems(o.rev) if o.release else [])
        for b in bad:
            print(f"REFUSED: {b}")
        if bad:
            sys.exit(1)
        print(f"attestation OK: {o.rev} passed tools/gate full on exactly these files")


if __name__ == "__main__":
    main()
