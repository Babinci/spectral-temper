# SPDX-License-Identifier: GPL-3.0-or-later
"""Which tests a change can affect, decided by what each test reads. docs/TESTING.md explains it.

Every slow part of the gate gets a fingerprint: a hash of each thing it reads. The built programs stand for our sources,
the flags, the compiler and the libraries compiled into them. When all hashes equal those of a part of an earlier GREEN run
on this computer, tools/gate changed takes over that result. Anything else runs, and full and nightly run everything. Cheap checks have no fingerprint: they always run.
"""

import fnmatch
import hashlib
import json
import os
import platform
import re
import subprocess
import sys
from datetime import datetime, timedelta, timezone
from importlib import metadata
from pathlib import Path

MAX_AGE = timedelta(days=7)   # an older result is measured again, whatever its fingerprint says

# Files that need no hash of their own, because of who sees a change in them. Every other file counts for every part.
CLAIMED = {
    "in the built programs and scripts, which are hashed": (
        "src/*", "Effects/*", "assets/*", "version.txt", "tests/*.cpp", "tests/reference.py", "tests/engine.golden.eel",
        "tests/e2e/shell.cpp", "tests/e2e/sweep.cpp", "tests/e2e/twin.cpp", "tests/e2e/heron-original.jsfx.xz"),
    "read by checks that always run": (
        "*.md", "docs/*", "screenshots/*", ".github/*", ".gitignore", "LICENSE", "index.xml", "gate/attestation.json",
        "packaging/check-release.py", "packaging/public_text.py", "packaging/check-win-imports.py", "packaging/setup.iss",
        "packaging/engine-version.rc.in", "packaging/stage.py", "packaging/publish.py", "tools/release", "tests/attest_test.py", "tests/release_test.py", "tests/public_text_test.py",
        "tests/reuse_test.py", "tests/help.py", "tests/e2e/portability.py",
        "tests/e2e/contract.cpp", "tests/e2e/drag.cpp", "tests/e2e/contract.txt", "tests/e2e/contract_rules.py", "tests/e2e/contract-decisions.txt", "tests/e2e/removed.txt",
        "tests/e2e/filter-reference.txt", "tools/filter_lock.py", "gate/filter-changes.txt"),
    "hashed by the parts that read them": (
        "tests/swap_host.py", "tests/update.py", "tests/e2e/regressions.txt", "tests/e2e/known.txt", "tests/e2e/baseline.txt",
        "tests/e2e/update_from.txt", "tests/e2e/reaper/real_host.py", "tests/e2e/reaper/rig.py", "tests/e2e/reaper/server.lua",
        "tests/e2e/reaper/update_button.py"),
    "read by no stage of a full run": ("tests/e2e/seeded.py", "tests/benchmark.py", "tools/capture_demos.py", "tools/measure_filters.py"),
}
DOCUMENTS = ("*.md", "docs/*", "screenshots/*")   # a new one of these is no reason to run everything
GATE = ("tools/gate", "tools/reuse.py", "tools/attest.py", "tests/e2e/cases.h", "tests/e2e/CMakeLists.txt", "tests/e2e/engine.py",
        "tests/e2e/scripts.py", "tests/e2e/reads.py", "tests/CMakeLists.txt", "CMakeLists.txt")


# Not part of a package: users and names, and what the system makes from the installed packages for GTK.
LIB = "/usr/lib/x86_64-linux-gnu"
SYSTEM_FILES = ("/etc/passwd", "/etc/group", "/etc/hosts", "/etc/nsswitch.conf", "/usr/share/mime/mime.cache", "/usr/share/glib-2.0/schemas/gschemas.compiled",
                f"{LIB}/gio/modules/giomodule.cache", f"{LIB}/gdk-pixbuf-2.0/2.10.0/loaders.cache")


def match(path, patterns):
    return any(fnmatch.fnmatchcase(path, p) for p in patterns)


def sha(data):
    return hashlib.sha256(data if isinstance(data, bytes) else str(data).encode()).hexdigest()


def file_hash(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        while block := f.read(1 << 20):
            h.update(block)
    return h.hexdigest()


def outside(p, folder):
    """Where a link leads, if that exists and is not in this folder."""
    if p.is_symlink() and p.exists() and not (real := p.resolve()).is_relative_to(folder.resolve()):
        return real


def tree_hash(path, names_only=()):
    """A file, or a folder with the names, links and contents of everything in it. names_only: contents do not count.
    What a link brings in from outside the folder counts with its contents."""
    path = Path(path)
    if path.is_file():
        return file_hash(path)
    rows = []
    for p in sorted(path.rglob("*")):
        name = str(p.relative_to(path))
        if "__pycache__" not in name:
            rows.append((name, os.readlink(p) if p.is_symlink() else "" if p.is_dir() or match(name, names_only) else file_hash(p)))
            if (real := outside(p, path)) and not match(name, names_only) and (real.is_file() or any(real.iterdir())):
                rows.append((name, tree_hash(real)))
    if not rows:
        raise RuntimeError(f"nothing to hash in {path}")
    return sha(json.dumps(rows))


def out(*cmd):
    try:
        return subprocess.run([str(c) for c in cmd], capture_output=True, text=True, errors="replace").stdout.strip()
    except OSError:
        return f"no {cmd[0]}"


def source_files(source):
    """Every file Git would commit, with the hash of what is in the folder now."""
    source = Path(source)
    if (source / ".git").exists():
        raw = subprocess.run(["git", "-C", str(source), "ls-files", "-z", "--cached", "--others", "--exclude-standard"], capture_output=True, check=True).stdout
        names = sorted({os.fsdecode(f) for f in raw.split(b"\0") if f})
    else:
        names = sorted(str(p.relative_to(source)) for p in source.rglob("*") if "__pycache__" not in p.parts)
    return {n: file_hash(source / n) for n in names if (source / n).is_file()}


def from_source(source, root, files):
    """What the files alone say about every part."""
    claims = [p for group in CLAIMED.values() for p in group]
    gate = []
    for name in GATE:
        path = (Path(root) if name.startswith("tools/") else Path(source)) / name
        data = path.read_text() if path.is_file() else "none"
        if name == "CMakeLists.txt":   # the version number reaches the programs, and is seen there
            data = re.sub(r"(project\(SpectralTemper VERSION )[\d.]+", r"\g<1>0", data)
        gate.append((name, sha(data)))
    return {
        "the gate and its helpers": sha(json.dumps(gate)),
        "names of the code files": sha(json.dumps([n for n in files if not match(n, DOCUMENTS)])),
        "files that no test claims": sha(json.dumps({n: h for n, h in files.items() if not match(n, claims) and n not in GATE})),
    }


# Places, not contents: the release files behind SFS_RELEASES count with their contents in the update part.
NOT_AN_INPUT = ("SFS_KNOWN", "SFS_GATE_RESULTS", "SFS_RELEASES")


def from_computer(build, env):
    """The compiler, the dependencies and this computer."""
    cache = (Path(build) / "CMakeCache.txt").read_text()
    compiler = [out("cmake", "--version")]
    for language, front in (("C", "cc1"), ("CXX", "cc1plus")):
        exe = re.search(rf"^CMAKE_{language}_COMPILER:\w+=(.*)$", cache, re.M)[1]
        inner = out(exe, f"-print-prog-name={front}")
        compiler += [out(exe, "--version"), file_hash(os.path.realpath(exe)), file_hash(inner) if os.path.isfile(inner) else inner]
        compiler += re.findall(rf"^CMAKE_{language}_FLAGS\w*:.*$", cache, re.M)
    deps = {}
    for name in ("JUCE", "CLAPEXT", "YSFX", "PFFFT"):
        place = re.search(rf"^FETCHCONTENT_SOURCE_DIR_{name}:\w+=(.+)$", cache, re.M)
        git = ("git", "-C", place[1] if place else Path(build) / "_deps" / f"{name.lower()}-src")
        deps[name] = [out(*git, "rev-parse", "HEAD")]
        # embed.py writes our script and patches into ysfx. That shows in the programs, so only its commit counts here.
        if name != "YSFX":
            deps[name] += [sha(out(*git, "diff", "HEAD")), out(*git, "status", "--porcelain")]
    cpuinfo = Path("/proc/cpuinfo")
    cpu = re.search(r"^model name.*$", cpuinfo.read_text(), re.M) if cpuinfo.exists() else None
    ours = re.compile(r"SFS_|LC_|LANG|CFLAGS|CXXFLAGS|CPPFLAGS|LDFLAGS|LD_|JUCE")
    return {
        "the compiler": sha(json.dumps(compiler)),
        "the dependencies": sha(json.dumps(deps)),
        "this computer": sha(json.dumps([platform.machine(), platform.release(), cpu[0] if cpu else ""])),
        "Python": sha(json.dumps([sys.version, sorted(f"{d.metadata['Name']} {d.version}" for d in metadata.distributions())])),
        "fonts": sha("\n".join(sorted(out("fc-list").splitlines()))),
        "settings": sha(json.dumps(sorted((k, v) for k, v in env.items() if ours.match(k) and k not in NOT_AN_INPUT))),
    }


def installed_software():
    """Every package of this computer and SYSTEM_FILES: for parts that start a host, which loads what it likes."""
    status = Path("/var/lib/dpkg/status")
    return sha(json.dumps([file_hash(status) if status.exists() else out("rpm", "-qa"), *(file_hash(f) for f in SYSTEM_FILES if Path(f).exists())]))


class Libraries:
    """The shared libraries a program loads at its start. Each is hashed once per run."""
    def __init__(self):
        self.known = {}

    def of(self, program):
        rows = []
        for name, path in re.findall(r"^\s*(\S+) => (/\S+)", out("ldd", program), re.M):
            real = os.path.realpath(path)
            if real not in self.known:
                self.known[real] = file_hash(real)
            rows.append((name, self.known[real]))
        return sha(json.dumps(sorted(rows)))


class Store:
    """Results of earlier runs on this computer: one file for each part and fingerprint."""
    def __init__(self, place=None):
        self.place = Path(place or os.environ.get("SFS_GATE_RESULTS") or Path.home() / ".cache/sfs-gate/results")
        self.place.mkdir(parents=True, exist_ok=True)

    def path(self, part, inputs):
        return self.place / f"{part.replace(' ', '_')}-{sha(json.dumps(inputs, sort_keys=True))[:32]}.json"

    def read(self, path):
        try:
            return json.loads(path.read_text())
        except (OSError, ValueError):
            return None

    def write(self, part, inputs, state, **more):
        path = self.path(part, inputs)
        tmp = path.with_suffix(f".{os.getpid()}.tmp")
        tmp.write_text(json.dumps({"part": part, "state": state, "inputs": inputs, "time": stamp(), **more}))
        tmp.replace(path)

    def failed(self, part, inputs, what):
        """Remembered for good: a test that failed once with these inputs is broken or unsteady, never reusable."""
        self.write(part, inputs, "failed", what=what[:300])

    def green(self, part, inputs, **more):
        old = self.read(self.path(part, inputs))
        if proves(more["text"]) and not (old and old["state"] == "failed"):
            self.write(part, inputs, "green", **more)

    def look(self, part, inputs):
        """The usable earlier result, or None, and the reason."""
        r = self.read(self.path(part, inputs))
        if r and r["state"] == "failed":
            return None, "failed before with exactly these inputs"
        if r and r["inputs"] == inputs and not proves(r.get("text", "")):
            return None, "the earlier run shows no passed check"
        if r and r["inputs"] == inputs:
            if datetime.now(timezone.utc) - when(r["time"]) <= MAX_AGE:
                return r, "nothing it reads has changed"
            return None, f"the last result is older than {MAX_AGE.days} days"
        if not (last := self.latest(part)):
            return None, "no green run yet"
        a, b = last["inputs"], inputs
        return None, "changed: " + ", ".join(k for k in dict.fromkeys([*b, *a]) if a.get(k) != b.get(k))

    def latest(self, part):
        rows = [r for p in self.place.glob(f"{part.replace(' ', '_')}-*.json") if (r := self.read(p)) and r["state"] == "green"]
        return max(rows, key=lambda r: r["time"], default=None)

    def tidy(self):
        """Old green results are of no use, but the newest of each part stays, to name what changed since. Failed ones stay."""
        green = {}
        for p in self.place.glob("*.json"):
            if (r := self.read(p)) and r["state"] == "green":
                green.setdefault(r["part"], []).append((r["time"], p))
        for rows in green.values():
            for t, p in sorted(rows)[:-1]:
                if datetime.now(timezone.utc) - when(t) > MAX_AGE:
                    p.unlink(missing_ok=True)


def allowed(command, fresh):
    """Only daily work may take results over. What goes out is tested as a whole."""
    return command == "changed" and not fresh


def proves(text):
    """At least one check that passed."""
    return bool(re.search(r"^PASS ", text, re.M))


def stamp():
    return datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")


def when(text):
    return datetime.strptime(text, "%Y-%m-%dT%H:%M:%SZ").replace(tzinfo=timezone.utc)
