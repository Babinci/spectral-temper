#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""tools/release and the release workflows against a pretend GitHub in a temporary folder: links on main never name
files that do not exist. Uses the real tools/release, the real shell steps of the two workflows, and local copies of
Git. Nothing here reaches the network."""
import fnmatch, json, os, re, shutil, subprocess, sys, tempfile
from importlib.machinery import SourceFileLoader
from importlib.util import module_from_spec, spec_from_loader
from pathlib import Path
from urllib.parse import unquote

ROOT = Path(__file__).resolve().parent.parent
PROJECT = "Babinci/spectral-temper"
LINK_FILES = ("README.md", "docs/INSTALL.md", "index.xml")

GH = r'''#!{python}
import json, os, shutil, subprocess, sys
from pathlib import Path
home = Path(os.environ["PRETEND_GITHUB"]); a = sys.argv[1:]; store = home / "releases"
def opt(name): return a[a.index(name) + 1] if name in a else None
def fail(text): sys.exit(text)
def log(text): (home / "log").open("a").write(text + "\n")
assert a[0] == "release"; verb, tag = a[1], a[2]; here = store / tag
meta = json.loads((here / "meta").read_text()) if (here / "meta").exists() else None
def publish():
    subprocess.run(["git", "-C", str(home / "origin.git"), "update-ref", "refs/tags/" + tag, meta["target"]], check=True)
    log("public " + tag)
if verb == "create":
    if meta: fail("a release with the same tag name already exists")
    meta = dict(target=opt("--target"), isDraft="--draft" in a); (here / "files").mkdir(parents=True)
    fault = (home / "fault").read_text() if (home / "fault").exists() else ""
    for f in a[3:a.index("--repo")]:
        name = Path(f).name
        if fault == "missing" and "macOS-universal.zip" in name: continue
        shutil.copy(f, here / "files" / name)
        if fault == "damaged" and "Windows-x64.exe" in name: (here / "files" / name).write_bytes(b"MZ cut off")
    (here / "meta").write_text(json.dumps(meta))
    log("draft " + tag) if meta["isDraft"] else publish()
elif not meta: fail("release not found")
elif verb == "view": print(json.dumps({"isDraft": meta["isDraft"]}))
elif verb == "delete": shutil.rmtree(here); log("draft gone " + tag)
elif verb == "download":
    for f in (here / "files").iterdir(): shutil.copy(f, opt("--dir"))
elif verb == "edit" and "--draft=false" in a:
    meta["isDraft"] = False; (here / "meta").write_text(json.dumps(meta)); publish()
else: fail("unknown: " + " ".join(a))
'''


def run(*args, cwd=None, env=None, check=True):
    r = subprocess.run([str(a) for a in args], cwd=cwd, env=env, capture_output=True, text=True)
    if check and r.returncode:
        raise RuntimeError(f"{args}: {r.stdout}{r.stderr}")
    return r


def shell_step(workflow, name):
    """The run block of the step NAME, as GitHub would run it."""
    lines = workflow.splitlines()
    i = next(n for n, l in enumerate(lines) if l.strip() == f"- name: {name}")
    i = next(n for n in range(i, len(lines)) if lines[n].strip() == "run: |") + 1
    indent = len(lines[i]) - len(lines[i].lstrip())
    block = []
    while i < len(lines) and (not lines[i].strip() or lines[i].startswith(" " * indent)):
        block.append(lines[i][indent:]); i += 1
    return "\n".join(block)


class PretendGitHub:
    """State in HOME: origin.git, releases/, log (pushes, drafts and releases in their order), fault, runs."""

    def __init__(self, home):
        self.home, self.origin = Path(home), Path(home) / "origin.git"

    def git(self, *args, check=True):
        return run("git", "-C", self.origin, *args, check=check).stdout.strip()

    def events(self):
        return (self.home / "log").read_text().splitlines() if (self.home / "log").exists() else []

    def fault(self):
        return (self.home / "fault").read_text() if (self.home / "fault").exists() else ""

    def set_fault(self, name):
        (self.home / "fault").write_text(name)

    def answer(self, url):
        """The status somebody without a login gets."""
        if m := re.fullmatch(rf"https://github\.com/{PROJECT}/releases/download/([^/]+)/([^/]+)", url):
            here = self.home / "releases" / m[1]
            return 200 if (here / "meta").exists() and not json.loads((here / "meta").read_text())["isDraft"] and (here / "files" / m[2]).exists() else 404
        if m := re.fullmatch(rf"https://raw\.githubusercontent\.com/{PROJECT}/([^/]+)/(.+)", url):
            return 404 if run("git", "-C", self.origin, "cat-file", "-e", f"{m[1]}:{unquote(m[2])}", check=False).returncode else 200
        return 200 if url.rstrip("/") == f"https://github.com/{PROJECT}" else 404

    def runs(self, url):
        done = json.loads((self.home / "runs").read_text()) if (self.home / "runs").exists() else {}
        sha = re.search(r"head_sha=(\w+)", url)[1]
        return {"workflow_runs": [{"status": "completed", "conclusion": done[sha], "html_url": "run page"}] if sha in done else []}

    def work(self, again=False):
        """Do what the pushes since the last call start. AGAIN: run the failed jobs of the newest run again."""
        seen = self.home / "seen"
        start = int(seen.read_text()) if seen.exists() else 0
        events = self.events(); seen.write_text(str(len(events)))
        pushes = [e.split()[1:] for e in events[0 if again else start:] if e.startswith("push refs/heads/")]
        for ref, sha in pushes[-1:] if again else pushes:
            auto = self.git("show", f"{sha}:.github/workflows/auto-release.yml")
            branches = re.search(r"^  push:\n    branches: \[(.*)\]", auto, re.M)[1].replace("'", "").replace('"', "").split(",")
            if any(fnmatch.fnmatch(ref.removeprefix("refs/heads/"), b.strip()) for b in branches):
                result = "success" if self.release(ref, sha, auto) else "failure"
                done = json.loads((self.home / "runs").read_text()) if (self.home / "runs").exists() else {}
                (self.home / "runs").write_text(json.dumps(done | {sha: result}))

    def release(self, ref, sha, auto):
        with tempfile.TemporaryDirectory(dir=self.home) as d:
            run("git", "clone", "-q", self.origin, d); run("git", "-C", d, "checkout", "-q", sha)
            env = dict(os.environ, GITHUB_REF=ref, GITHUB_EVENT_NAME="push", GITHUB_SHA=sha, GITHUB_REPOSITORY=PROJECT, DISPATCH_DRY_RUN="",
                       GITHUB_REF_NAME=ref.split("/", 2)[2], GITHUB_OUTPUT=f"{d}/.git/out", GITHUB_STEP_SUMMARY=f"{d}/.git/summary",
                       PRETEND_GITHUB=str(self.home), PATH=f"{self.home / 'bin'}:{os.environ['PATH']}")
            step = lambda text: run("bash", "-e", "-o", "pipefail", "-c", text, cwd=d, env=env, check=False)
            r = step(shell_step(auto, "Gate attestation, version and changelog"))
            if r.returncode:
                print("  pretend GitHub refuses:", (r.stdout + r.stderr).strip()[-400:]); return False
            out = dict(l.split("=", 1) for l in Path(env["GITHUB_OUTPUT"]).read_text().splitlines())
            if self.fault() == "no mac":
                return False
            if out["dry_run"] == "true":
                return True
            dist = Path(d) / "dist"; dist.mkdir()
            for name, magic in {"Windows-x64.exe": b"MZ", "macOS-universal.zip": b"PK", "Linux-x86_64.tar.gz": b"\x1f\x8b", "engine-Linux-x86_64.so": b"\x7fELF",
                                "engine-Windows-x64.dll": b"MZ", "engine-macOS-universal.dylib": b"\xca\xfe\xba\xbe"}.items():
                (dist / f"Spectral-Temper-{name}").write_bytes(magic + name.encode() * 10000)
            shutil.copy(Path(d) / "Effects/Spectral Flex Shaper.jsfx", dist / "Spectral-Temper.jsfx")
            env["AUTO_TAG"] = "v" + out["version"]
            r = step(shell_step((Path(d) / ".github/workflows/release.yml").read_text(), "Publish release and checksums"))
            if r.returncode:
                print("  pretend GitHub:", (r.stdout + r.stderr).strip()[-300:])
            return r.returncode == 0


def drive(home, clone, stop, args):
    """tools/release of CLONE with the pretend GitHub behind it. Each time it waits, GitHub gets on with its work."""
    hub = PretendGitHub(home)
    loader = SourceFileLoader("release", str(Path(clone) / "tools/release")); tool = module_from_spec(spec_from_loader("release", loader)); loader.exec_module(tool)
    waits = []

    def wait(_):
        waits.append(1)
        if stop or len(waits) > 5:
            sys.exit("STOPPED WAITING")
        hub.work()
        if (Path(home) / "move main").exists():
            (Path(home) / "move main").unlink(); other_commit(hub)
    tool.sleep = wait
    tool.http = lambda url, limit=1: (200, json.dumps(hub.runs(url)).encode()) if url.startswith("https://api.") else (hub.answer(url), b"")
    sys.argv = ["tools/release", *args]
    tool.main()


def other_commit(hub):
    with tempfile.TemporaryDirectory(dir=hub.home) as d:
        run("git", "clone", "-q", "-b", "main", hub.origin, d); (Path(d) / "PROVENANCE.md").open("a").write("\nAnother line.\n")
        run("git", "-C", d, *WHO, "commit", "-qam", "Something else"); run("git", "-C", d, "push", "-q", "origin", "HEAD:main")


WHO = ("-c", "user.email=t@example.invalid", "-c", "user.name=t")
if sys.argv[1:2] == ["--drive"]:
    drive(sys.argv[2], sys.argv[3], sys.argv[4] == "stop", sys.argv[5:]); sys.exit()

failures = 0
VERSION = (ROOT / "version.txt").read_text().strip()
OLD = re.findall(r'<version name="([^"]+)"', (ROOT / "index.xml").read_text())[1]


def check(ok, what, detail=""):
    global failures
    print(("PASS " if ok else "FAIL ") + what + (f" | {detail}" if detail and not ok else ""), flush=True)
    failures += not ok


def attest_green(clone):
    stages = "[{'stage': s, 'checks': 3, 'failed': 0, 'known': 0, 'seconds': 1} for s in attest.FULL_STAGES]"
    run(sys.executable, "-c", f"import sys; sys.path.insert(0, 'tools'); import attest; attest.write({stages}, 'full', '')", cwd=clone)


def prepare(base):
    """HOME with the old version public on main, and a clone with the tested new version committed."""
    hub = PretendGitHub(base / "github"); clone = base / "clone"; hub.home.mkdir()
    (hub.home / "bin").mkdir(); gh = hub.home / "bin/gh"; gh.write_text(GH.replace("{python}", sys.executable)); gh.chmod(0o755)
    files = run("git", "-C", ROOT, "ls-files", "-co", "--exclude-standard", check=False).stdout.splitlines()
    for f in files or [p.relative_to(ROOT).as_posix() for p in ROOT.rglob("*") if p.relative_to(ROOT).parts[0] not in (".git", "build", "build-gate", "dist", "stage")]:
        if (ROOT / f).is_file():
            (clone / f).parent.mkdir(parents=True, exist_ok=True); shutil.copy(ROOT / f, clone / f)
    (clone / "gate/attestation.json").unlink(missing_ok=True)
    log = (clone / "CHANGELOG.md").read_text()
    (clone / "CHANGELOG.md").write_text(re.sub(r"^## Unreleased\s*\n.*?(?=^## )", "", log, flags=re.M | re.S))
    new = {f: (clone / f).read_text() for f in (*LINK_FILES, "version.txt")}
    git = lambda *a: run("git", "-C", clone, *a).stdout.strip()
    git("init", "-q", "-b", "main"); git("config", "user.email", "t@example.invalid"); git("config", "user.name", "t")
    for f, text in new.items():
        (clone / f).write_text(re.sub(rf"^      <version name=\"{re.escape(VERSION)}\".*?</version>\n", "", text, flags=re.M | re.S) if f == "index.xml" else text.replace(VERSION, OLD))
    git("add", "-A"); git("commit", "-qm", f"Version {OLD}")
    for v in re.findall(r'<version name="([^"]+)"', new["index.xml"])[1:]:
        git("tag", f"v{v}")
    run("git", "clone", "-q", "--bare", clone, hub.origin)
    old = hub.home / "releases" / f"v{OLD}"; (old / "files").mkdir(parents=True); (old / "meta").write_text('{"isDraft": false}')
    for n in ("Spectral-Temper-Windows-x64.exe", "Spectral-Temper-macOS-universal.zip", "Spectral-Temper-Linux-x86_64.tar.gz", "Spectral-Temper.jsfx", "SHA256SUMS"):
        (old / "files" / n).write_text("old")
    hook = hub.origin / "hooks/post-receive"
    hook.write_text(f'#!/bin/sh\nwhile read old new ref; do echo "push $ref $new" >> "{hub.home}/log"; done\n'); hook.chmod(0o755)
    git("remote", "add", "origin", str(hub.origin)); git("fetch", "-q", "origin")
    for f, text in new.items():
        (clone / f).write_text(text)
    git("commit", "-qam", f"Version {VERSION}")
    attest_green(clone)
    return hub, clone


def main_links(hub):
    """(every link on main works, the versions its download links name)"""
    urls = {u.rstrip(".,") for f in LINK_FILES for u in re.findall(rf"https://(?:github|raw\.githubusercontent)\.com/{PROJECT}[^\s<>\"'`)\]]*", hub.git("show", f"main:{f}"))}
    return [u for u in urls if hub.answer(u) != 200], {m[1] for u in urls if (m := re.search(r"/download/v([^/]+)/", u))}


def still_old(hub, before, what):
    dead, named = main_links(hub)
    check(hub.git("rev-parse", "main") == before and not dead and named == {OLD}, f"{what}: main has not moved and all its links work", f"{len(dead)} dead links, main names {named}")
    check(not hub.git("tag", "--list", f"v{VERSION}") and hub.answer(f"https://github.com/{PROJECT}/releases/download/v{VERSION}/SHA256SUMS") == 404, f"{what}: no tag, nothing public")


def scenario(template, name, base):
    home = base / name; shutil.copytree(template, home, symlinks=True)
    hub, clone = PretendGitHub(home / "github"), home / "clone"
    run("git", "-C", clone, "remote", "set-url", "origin", hub.origin)
    hook = hub.origin / "hooks/post-receive"; hook.write_text(hook.read_text().replace(str(template), str(home)))

    def tool(*args, stop=False):
        r = run(sys.executable, "-B", __file__, "--drive", hub.home, clone, "stop" if stop else "go", *args, check=False)
        if not stop:
            hub.work()  # what a push still started after the tool went home
        return r.returncode, r.stdout + r.stderr
    return hub, tool, hub.git("rev-parse", "main")


def kinds(hub):
    return [" ".join(e.split()[:2]) for e in hub.events()]


with tempfile.TemporaryDirectory() as d:
    base = Path(d); template = base / "template"; template.mkdir(); prepare(template)
    branch, tag = f"push refs/heads/release/{VERSION}", f"v{VERSION}"

    hub, tool, before = scenario(template, "dry", base)
    code, text = tool(VERSION, "--dry-run")
    check(code == 0 and not hub.events() and f"release/{VERSION}" in text, "a dry run pushes nothing and names the branch", text[-300:])

    hub, tool, before = scenario(template, "workflow", base); clone = base / "workflow/clone"
    with (clone / ".github/workflows/release.yml").open("a") as f:
        f.write("# changed\n")
    run("git", "-C", clone, "commit", "-qam", "Change a workflow"); attest_green(clone)
    code, text = tool(VERSION, "--dry-run")
    check(code != 0 and not hub.events() and "release.yml" in text, "a workflow file that main does not have yet: refused before the push", text[-300:])

    hub, tool, before = scenario(template, "mac", base); hub.set_fault("no mac")
    code, text = tool(VERSION)
    still_old(hub, before, "no Mac for the build")
    check(code != 0 and "failed" in text, "no Mac for the build: tools/release says so and ends", text[-300:])
    code, text = tool(VERSION, "--finish")
    check(code != 0 and hub.git("rev-parse", "main") == before, "--finish before the release is public: refused", text[-300:])
    hub.set_fault(""); hub.work(again=True); code, text = tool(VERSION, "--finish")
    check(code == 0 and not main_links(hub)[0] and main_links(hub)[1] == {VERSION}, "failed jobs run again, then --finish: main names the new version and all links work", text[-300:])
    count = len(hub.events()); code, text = tool(VERSION, "--finish")
    check(code == 0 and len(hub.events()) == count and "Nothing to do" in text, "--finish a second time changes nothing", text[-300:])

    for fault in ("missing", "damaged"):
        hub, tool, before = scenario(template, fault, base); hub.set_fault(fault)
        code, text = tool(VERSION)
        still_old(hub, before, f"one {fault} file in the draft")
        hub.set_fault(""); hub.work(again=True); code, text = tool(VERSION, "--finish")
        check(code == 0 and main_links(hub) == ([], {VERSION}) and f"draft gone {tag}" in "\n".join(hub.events()), f"one {fault} file, then a second try: the old draft goes, the release is whole", text[-300:])

    hub, tool, before = scenario(template, "good", base)
    code, text = tool(VERSION)
    check(kinds(hub) == [branch, f"draft {tag}", f"public {tag}", "push refs/heads/main"], "all builds pass: branch, draft, public release, and main last", f"{kinds(hub)} {text[-300:]}")
    check(code == 0 and main_links(hub) == ([], {VERSION}) and hub.git("rev-parse", "main") == hub.git("rev-parse", tag), "main is the released commit and all its links work", text[-300:])

    hub, tool, before = scenario(template, "stopped", base)
    tool(VERSION, stop=True); check(hub.git("rev-parse", "main") == before, "waiting stopped: main has not moved")
    hub.work(); code, text = tool(VERSION, "--finish")
    check(code == 0 and main_links(hub) == ([], {VERSION}), "waiting stopped, --finish later moves main", text[-300:])

    hub, tool, before = scenario(template, "moved", base); (hub.home / "move main").touch()
    code, text = tool(VERSION)
    check(code != 0 and "Nothing was forced" in text and hub.git("log", "-1", "--format=%s", "main") == "Something else", "main moved meanwhile: stop, nothing forced", text[-300:])
    check(main_links(hub) == ([], {OLD}), "main moved meanwhile: its links work")

    hub, tool, before = scenario(template, "gone", base)
    tool(VERSION, stop=True); hub.work(); (hub.home / "releases" / tag / "files/SHA256SUMS").unlink(missing_ok=True)
    code, text = tool(VERSION, "--finish")
    check(code != 0 and "SHA256SUMS answers 404" in text and hub.git("rev-parse", "main") == before, "a public file that does not answer: main stays", text[-300:])

    hub, tool, before = scenario(template, "pushmain", base)
    run("git", "-C", base / "pushmain/clone", "add", "-A"); run("git", "-C", base / "pushmain/clone", "commit", "-qm", "Attestation")
    run("git", "-C", base / "pushmain/clone", "push", "-q", "origin", "HEAD:main"); hub.work()
    check(not hub.git("tag", "--list", tag) and not (hub.home / "runs").exists(), "a push to main starts no release")

print("all release checks passed" if not failures else f"{failures} release checks FAILED")
sys.exit(1 if failures else 0)
