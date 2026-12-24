# SPDX-License-Identifier: GPL-3.0-or-later
"""Does the fingerprint of every part hold all it reads? tools/gate reads runs a piece of each part under strace and compares.

A file counts as covered when it was hashed for that part, lies in a hashed folder, is a library that was hashed, belongs to an
installed package (for parts that start a host) or was made by the test itself. Any other file that was opened is a FAIL.
"""

import re
import shutil
import subprocess
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import reuse

# Made by the kernel, or settings of this computer that are the same for every program and decide nothing in a test.
SYSTEM = ("/proc/", "/sys/", "/dev/", "/run/", "/etc/ld.so.cache", "/etc/localtime", "/usr/share/zoneinfo/", "/usr/lib/locale/")
FONTS = ("/etc/fonts/", "/usr/share/fontconfig/", "/usr/share/fonts/", "/usr/local/share/fonts/", "/var/cache/fontconfig/")
OPENED = re.compile(r'(?:open|openat|openat2)\(.*?(O_\w+(?:\|\w+)*|flags=\S+).*\) = \d+<(.*?)>(?:<.*>)?$')
STARTED = re.compile(r'execve\("([^"]+)".*\) = 0$')


def trace(cmd, env, cwd, timeout=900):
    """Every regular file that was opened for reading, by the program and all it starts."""
    with tempfile.TemporaryDirectory() as d:
        log = Path(d) / "trace"
        try:
            subprocess.run(["strace", "-f", "-y", "--seccomp-bpf", "-qq", "-e", "trace=open,openat,openat2,execve", "-e", "signal=none", "-o", str(log), *map(str, cmd)],
                           env=env, cwd=cwd, capture_output=True, timeout=timeout)
        except subprocess.TimeoutExpired:
            pass
        seen, written = set(), set()
        for line in log.read_text(errors="replace").splitlines():
            if m := OPENED.search(line):
                (written if re.search("O_WRONLY|O_RDWR|O_CREAT", m[1]) else seen).add(m[2])
            elif m := STARTED.search(line):
                seen.add(str(Path(m[1]).resolve()))
        return {p.removesuffix(" (deleted)") for p in seen if not Path(p).is_dir()}, written


def audit(gate, python_homes):
    """One line for each part: PASS, or FAIL with the files its fingerprint lacks."""
    if not shutil.which("strace"):
        return "FAIL reads | strace is not installed\n"
    stages, pool_jobs, tests = gate.surveyed
    commands = {}
    for _, stage, name, _, cmd, env in pool_jobs:
        if stage != "contract":   # it reads the git history, so it always runs and is never taken over
            commands.setdefault(name, []).append((cmd, env))
    commands = {n: [c[0], c[-1]] if len(c) > 1 else c for n, c in commands.items()}   # the first and the last piece
    for name, part in gate.parts_seen.items():
        if part.stage == "ctest":
            commands[name] = [(tests[t], gate.env) for t in (["reference"] if name.endswith("_audio") else []) + [name]]
    owned = {}

    def in_package(path):
        if path not in owned:
            real = str(Path(path).resolve())
            merged = {path, real, real.removeprefix("/usr"), path.removeprefix("/usr")}
            owned[path] = any(subprocess.run(["dpkg", "-S", p], capture_output=True).returncode == 0 for p in merged)
        return owned[path]

    def covered(path, part, host, folders, written):
        p = Path(path)
        if path.startswith(SYSTEM) or "fonts" in part.inputs and path.startswith(FONTS) or path in written:
            return True
        if p in gate.hashes_of[part.name] or any(p.is_relative_to(f) for f in folders):
            return True
        if any(p.is_relative_to(h) for h in python_homes) or p.suffix == ".pyc":
            return True
        if str(p.resolve()) in gate.libraries.known:
            return True
        if p.is_relative_to(gate.source) and not p.is_relative_to(gate.build):
            return str(p.relative_to(gate.source)) in part.inputs
        if p.is_relative_to(gate.build):
            return any(p.is_relative_to(gate.lab / own) for own in ("home", "reaper", "update"))   # new and empty for every run
        if host and path in reuse.SYSTEM_FILES:
            return True
        if p.is_relative_to(tempfile.gettempdir()):
            return True
        return host and in_package(path)

    def judge(name, seen, written):
        part = gate.parts_seen[name]
        folders = [f for f in gate.hashes_of[name] if f.is_dir()]
        folders += [real for f in folders for p in f.rglob("*") if (real := reuse.outside(p, f))]
        lacks = sorted(p for p in seen if not covered(p, part, "installed software" in part.inputs, folders, written))
        return f"{'FAIL' if lacks or not seen else 'PASS'} reads {name} | {len(seen)} files opened" + (f", not in the fingerprint: {', '.join(lacks[:12])}" + (f" and {len(lacks) - 12} more" if len(lacks) > 12 else "") if lacks else "") + "\n"

    def one(item):
        name, runs = item
        part, seen, written = gate.parts_seen[name], set(), set()
        with tempfile.TemporaryDirectory() as cwd:
            for cmd, env in runs:
                a, b = trace(cmd, env, cwd if part.stage == "ctest" else gate.source)
                seen |= a
                written |= b
        return judge(name, seen, written)

    def in_reaper(name, parts):
        """The gate starts these two itself. Watch it instead of running them."""
        found = []
        gate.run = lambda *cmd, **_: found.append(trace(cmd, gate.env, gate.source)) or "PASS every case was run | watched\n"
        gate.parts = parts
        getattr(gate, "do_" + name)()
        del gate.run
        return judge(name, *found[0]) if found else f"FAIL reads {name} | did not start\n"

    with ThreadPoolExecutor(8) as pool:
        text = "".join(pool.map(one, commands.items()))
    for name, parts in (("reaper", ()), ("update", ("1.5.0 to *, Beta*", "this version to the next, Beta*"))):
        if name in gate.parts_seen:
            text += in_reaper(name, parts)
    return text
