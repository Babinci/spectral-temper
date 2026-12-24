#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Publish the files in DIST as release TAG, all of them or nothing. release.yml runs this after the three builds.

The files go to a draft first, which nobody sees and which has no tag. They are downloaded again and compared with
the sums made here. Only when every file is there, and no other, does the draft become public. Any failure before
that leaves no tag and no public release.

  packaging/publish.py TAG DIST --repo OWNER/NAME (--target COMMIT | --verify-tag)
"""
import argparse, hashlib, json, subprocess, sys, tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def gh(*args, check=True):
    r = subprocess.run(["gh", *args], capture_output=True, text=True)
    if check and r.returncode:
        sys.exit(f"gh {' '.join(args[:2])} failed: {r.stderr.strip()[:500]}")
    return r


def sums(folder):
    return {p.name: hashlib.sha256(p.read_bytes()).hexdigest() for p in sorted(Path(folder).iterdir())}


def remove_old_drafts(tag, repo):
    """A run that stopped halfway leaves a draft. A public release is never touched."""
    for _ in range(10):
        r = gh("release", "view", tag, "--repo", repo, "--json", "isDraft", check=False)
        if r.returncode:
            if "not found" in r.stderr:
                return
            sys.exit(f"cannot tell whether {tag} exists: {r.stderr.strip()[:500]}")
        if not json.loads(r.stdout)["isDraft"]:
            sys.exit(f"{tag} is public already")
        gh("release", "delete", tag, "--repo", repo, "--yes")
    sys.exit(f"more than 10 drafts of {tag}")


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("tag"); a.add_argument("dist", type=Path); a.add_argument("--repo", required=True)
    where = a.add_mutually_exclusive_group(required=True)
    where.add_argument("--target"); where.add_argument("--verify-tag", action="store_true")
    o = a.parse_args()
    if r := subprocess.run([sys.executable, str(ROOT / "packaging/check-release.py"), o.tag, str(o.dist)]).returncode:
        sys.exit(r)
    (o.dist / "SHA256SUMS").write_text("".join(f"{h}  {n}\n" for n, h in sums(o.dist).items()))
    want = sums(o.dist)
    remove_old_drafts(o.tag, o.repo)
    gh("release", "create", o.tag, *(str(o.dist / n) for n in want), "--repo", o.repo, "--draft",
       *(["--verify-tag"] if o.verify_tag else ["--target", o.target]), *(["--prerelease"] if "-" in o.tag else []),
       "--title", f"Spectral Temper {o.tag}", "--notes-file", str(ROOT / "docs/RELEASE-NOTES.md"))
    with tempfile.TemporaryDirectory() as d:
        gh("release", "download", o.tag, "--repo", o.repo, "--dir", d)
        got = sums(d)
    if bad := sorted(n for n in want.keys() | got.keys() if want.get(n) != got.get(n)):
        sys.exit(f"the draft of {o.tag} stays a draft, these files are missing, damaged or unexpected: {', '.join(bad)}")
    gh("release", "edit", o.tag, "--repo", o.repo, "--draft=false")
    print(f"{o.tag} is public with {len(want)} files, each compared with its sum")


if __name__ == "__main__":
    main()
