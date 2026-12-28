# SPDX-License-Identifier: GPL-3.0-or-later
"""In-place engine update of two running instances of the built VST3.

usage: swap_host.py <sfs_swap_host> <VST3 bundle> <new engine .so> <slow engine .so> <new version>
Three real-time runs of sfs_swap_host (synthetic input, host automation on A):
  ref      no update;
  swap     an engine newer than the built-in one is installed at 3.0 s;
  latency  an engine reporting 64 more samples of delay is installed at 2.0 s while
           playing, and playback stops at 4.0 s.
Then a copy is added after a full install moved the plug-in's files away, before the restart.
Checks: both instances switch within a second; output identical to ref before the
switch; no click (sample steps and high-frequency energy around the switch against
ref); all 347 values and the saved state equal; a reopened instance loads the new
engine with the same values; a delay change waits for the stop.
"""
import array, json, math, os, re, shutil, subprocess, sys, tempfile
from pathlib import Path

hostexe, bundle, new_engine, slow_engine = map(Path, sys.argv[1:5])
NEW = sys.argv[5]
work = Path(tempfile.mkdtemp(prefix="sfs-swap-host-"))
RATE = 48000

failed = []
def check(ok, what):
    print(("ok   " if ok else "FAIL ") + what)
    if not ok:
        failed.append(what)

def run(name, seconds, engine=None, install_at=None, stop_at=None):
    home = work / name
    (home / ".config").mkdir(parents=True)
    args = [str(hostexe), str(bundle), str(home / "out"), str(seconds)]
    if engine:
        args += [str(engine), str(install_at)]
        if stop_at:
            args.append(str(stop_at))
    env = {**os.environ, "HOME": str(home)}
    env.pop("XDG_CONFIG_HOME", None)
    p = subprocess.run(args, capture_output=True, text=True, env=env, timeout=300)
    if p.returncode:
        print(p.stdout, p.stderr)
        raise SystemExit(f"{name}: host exited {p.returncode}")
    out = home / "out"
    data = json.loads((out / "run.json").read_text())
    for k in "ab":
        a = array.array("d")
        a.frombytes((out / f"{k}.f64").read_bytes())
        data[k] = a
    data["log"] = p.stderr
    return data

def db(x):
    return 20 * math.log10(x) if x > 0 else -400.0

ref = run("ref", 6.0)
swap = run("swap", 6.0, new_engine, 3.0)
lat = run("latency", 6.0, slow_engine, 2.0, 4.0)

print("     " + "\n     ".join(l for l in swap["log"].splitlines() if "engine" in l))
installed = swap["installed_at"]
check(swap["log"].count(f"engine {NEW} running (crossfaded)") == 2, "swap: both instances report the new engine running (crossfaded)")
check("unloaded engine library" in swap["log"], "swap: old engine library was unloaded cleanly after crossfade")
for k in "ab":
    r, s = ref[k], swap[k]
    n = min(len(r), len(s)) // 2
    diff = [max(abs(r[2 * i] - s[2 * i]), abs(r[2 * i + 1] - s[2 * i + 1])) for i in range(n)]
    start = next((i for i in range(n) if diff[i] != 0), None)
    check(start is not None and start >= installed,
          f"{k}: output bit-identical to the run without update until the switch")
    if start is None:
        continue
    took = (start - installed) / RATE
    check(took < 1.0, f"{k}: new engine audible {took * 1000:.0f} ms after the install")
    peak = max(abs(x) for x in r)
    resid = max(diff[start:])
    tail = max(diff[start + RATE // 2:]) if n > start + RATE // 2 else 0.0
    print(f"     {k}: residual against no update: {db(resid):.1f} dBFS after the switch, {db(tail):.1f} dBFS from 0.5 s after it"
          f" (signal peak {db(peak):.1f} dBFS)")
    # Click detector: largest sample step and high-frequency energy (first difference) in 5 ms
    # windows from 100 ms before to 300 ms after the switch, against the same windows without update.
    lo, hi = start - RATE // 10, min(n - 1, start + 3 * RATE // 10)
    step = lambda x: max(max(abs(x[2 * i] - x[2 * i - 2]), abs(x[2 * i + 1] - x[2 * i - 1])) for i in range(lo, hi))
    win = RATE // 200
    def hf(x):
        return [sum((x[2 * i] - x[2 * i - 2]) ** 2 + (x[2 * i + 1] - x[2 * i - 1]) ** 2 for i in range(a, a + win))
                for a in range(lo, hi - win, win)]
    hr, hs = hf(r), hf(s)
    worst = max(db(math.sqrt(b / a)) if a > 0 else 0 for a, b in zip(hr, hs))
    check(step(s) <= step(r) * 1.05 + 1e-9 and worst < 1.0,
          f"{k}: no click: largest step {step(s):.4f} vs {step(r):.4f} without update, HF energy at most {worst:+.2f} dB per 5 ms window")
for k in "ab":
    check(swap[k + "_values"] == ref[k + "_values"], f"{k}: all 347 values equal to the run without update")
    check(swap[k + "_state"] == ref[k + "_state"], f"{k}: saved state equal")
check(swap["a_values"][1] == ref["a_values"][1] and abs(swap["a_values"][1] - (4 + 12) / 40) < 1e-6,
      "automation: Threshold ramp reached +4 dB on the new engine")
for n, (x, y) in enumerate(zip(swap["a_values"], swap["reopened_values"]), 1):
    if x != y:
        print(f"     reopen: parameter {n} was {x}, now {y}")
check(swap["reopened_values"] == swap["a_values"] and f"engine {NEW} loaded (installed update)" in swap["log"],
      "reopen: a new instance loads the installed engine and the saved 347 values")
check(f"engine {NEW}" not in ref["log"], "ref: no engine change without an install")

# Delay change: waits while playing, applies after the stop.
stop = 4 * RATE // 256
for k in "ab":
    d, d0 = lat[k + "_delay"], ref[k + "_delay"]
    before = d[:stop] == d0[:stop]
    if not before:
        i = next(i for i in range(stop) if d[i] != d0[i])
        print(f"     {k}: block {i} ({i * 256 / RATE:.2f} s) reports {d[i]} samples, {d0[i]} without update")
    after = next((i for i in range(stop, len(d)) if d[i] == d0[i] + 64), None)
    check(before and after is not None and (after - stop) * 256 / RATE < 1.0,
          f"{k}: delay unchanged while playing, +64 samples {((after or stop) - stop) * 256 / RATE * 1000:.0f} ms after the stop")

# A full install moves the files away; copies added before the restart must still load.
for name, engine in (("its own engine", []), ("an engine from Update", [str(new_engine)])):
    home = Path(tempfile.mkdtemp(dir=work))
    (home / ".config").mkdir()
    shutil.copytree(bundle, home / bundle.name)
    env = {**os.environ, "HOME": str(home)}
    env.pop("XDG_CONFIG_HOME", None)
    p = subprocess.run([str(hostexe), "moved", str(home / bundle.name), *engine], capture_output=True, text=True, env=env, timeout=60)
    check(p.returncode == 0, f"new copy after a full install, running {name}: exit {p.returncode} {' '.join(l for l in p.stderr.splitlines() if 'what()' in l or 'refused' in l)}")

shutil.rmtree(work)
print(f"{'FAILED ' + str(len(failed)) if failed else 'all'} engine swap host cases {'' if failed else 'passed'}")
sys.exit(1 if failed else 0)
