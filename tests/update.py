# SPDX-License-Identifier: GPL-3.0-or-later
"""End-to-end update test against a local fake GitHub release server.

usage: update.py <sfs_update> <sfs_host> <dir with the built VST3 and CLAP> <new engine .so> <bad-abi engine .so> <new version>
Runs offline/timeout/checksum/unsafe-archive/Windows-installer cases, the live
engine shared-library cases (same shim ABI: live in place, no binary download,
no restart; changed shim ABI: falls back to staging binary + restart; bad engine
checksum: nothing installed), then verifies a headless host start loads the
installed engine library and ignores a tampered one.
"""
import hashlib, http.server, io, json, os, re, shutil, socket, subprocess, sys, tarfile, tempfile, threading, time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

updater, hostexe, built, new_eng_path, bad_abi_path = map(Path, sys.argv[1:6])
NEW_VER = sys.argv[6]
OLD = "1.0.0"
VST3, CLAP = "Spectral Temper.vst3", "Spectral Temper.clap"
LINUX, WIN = "Spectral-Temper-Linux-x86_64.tar.gz", "Spectral-Temper-Windows-x64.exe"
ENG_LIN = "Spectral-Temper-engine-Linux-x86_64.so"
ENG_WIN = "Spectral-Temper-engine-Windows-x64.dll"
work = Path(tempfile.mkdtemp(prefix="sfs-update-"))
sha = lambda b: hashlib.sha256(b).hexdigest()
V = (Path(__file__).resolve().parents[1] / "version.txt").read_text().strip()
ABI = int(dict(line.split("=", 1) for line in (Path(__file__).resolve().parents[1] / "src/native/engine-abi.txt").read_text().split() if "=" in line)["abi"])

def package(evil=False):
    buf = io.BytesIO()
    with tarfile.open(fileobj=buf, mode="w:gz", format=tarfile.GNU_FORMAT) as t:
        t.add(built / "VST3" / VST3, "./" + VST3)
        t.add(built / "CLAP" / CLAP, "./" + CLAP)
        doc = b"docs\n"
        info = tarfile.TarInfo("./Documentation/" + "long-name-" * 12 + ".md"); info.size = len(doc)
        t.addfile(info, io.BytesIO(doc))
        if evil:
            info = tarfile.TarInfo("./" + VST3 + "/../../escaped"); info.size = 4
            t.addfile(info, io.BytesIO(b"evil"))
    return buf.getvalue()

good, evil, exe = package(), package(evil=True), os.urandom(300000)
new_eng = new_eng_path.read_bytes()
bad_abi_eng = bad_abi_path.read_bytes()
win_eng = b"MZ" + os.urandom(200000)

files = {
    "good": {LINUX: good, WIN: exe},
    "evil": {LINUX: evil, WIN: exe},
    "badsum": {LINUX: good, WIN: exe},
    "stall": {LINUX: good, WIN: exe},
    # Releases with a versioned engine library. The matching engine calls itself NEW_VER, so that is their number.
    "engine": {LINUX: good, WIN: exe, ENG_LIN: new_eng, ENG_WIN: win_eng},
    "newabi": {LINUX: good, WIN: exe, ENG_LIN: bad_abi_eng, ENG_WIN: win_eng},
    "badengine": {LINUX: good, WIN: exe, ENG_LIN: new_eng, ENG_WIN: win_eng},
}
def sums(kind):
    f = files[kind]
    bad = {"badsum": LINUX, "badengine": ENG_LIN}.get(kind)
    lines = [f"{sha(b) if n != bad else sha(b + b'x')}  {n}" for n, b in f.items()]
    return ("\n".join(lines) + "\n").encode()

class Handler(http.server.BaseHTTPRequestHandler):
    def log_message(self, *a): pass
    def send(self, body, code=200, kind="application/octet-stream"):
        self.send_response(code); self.send_header("Content-Type", kind)
        self.send_header("Content-Length", str(len(body))); self.end_headers(); self.wfile.write(body)
    def do_GET(self):
        part = self.path.strip("/").split("/")
        base = f"http://127.0.0.1:{port}"
        if part[0] == "old-api":
            self.send_response(301); self.send_header("location", f"{base}/api/{part[1]}")
            self.send_header("Content-Length", "0"); self.end_headers(); return
        if part[0] == "api" and part[1] == "hang":
            time.sleep(30); return
        if part[0] == "api" and part[1] == "empty": return self.send(b"[]", kind="application/json")
        if part[0] == "api":
            kind = part[1]
            dl_prefix = "old-redirect" if kind == "engine" else "redirect"
            assets = [{"name": n, "browser_download_url": f"{base}/{dl_prefix}/{kind}/{n}"} for n in [*files["good" if kind == "testonly" else kind], "SHA256SUMS"]]
            public = NEW_VER if kind in ("engine", "badengine") else V
            body = [{"tag_name": "main-20261217-abc1234", "draft": False, "prerelease": True, "html_url": f"{base}/page",
                     "name": f"Spectral Temper {NEW_VER}+main.999", "assets": assets},
                    {"tag_name": "v100.0.0", "draft": True, "html_url": "x", "assets": assets},
                    {"tag_name": "v100.0.0-beta.1", "draft": False, "prerelease": True, "html_url": "x", "assets": assets},
                    *([{"tag_name": f"v{public}", "draft": False, "html_url": f"{base}/page", "assets": assets}] if kind != "testonly" else [])]
            return self.send(json.dumps(body).encode(), kind="application/json")
        if part[0] == "old-redirect":
            self.send_response(301); self.send_header("location", f"{base}/redirect/{part[1]}/{part[2]}")
            self.send_header("Content-Length", "0"); self.end_headers(); return
        if part[0] == "redirect":
            self.send_response(302); self.send_header("Location", f"{base}/dl/{part[1]}/{part[2]}")
            self.send_header("Content-Length", "0"); self.end_headers(); return
        if part[0] == "dl":
            kind, name = part[1], part[2].replace("%20", " ")
            body = sums(kind) if name == "SHA256SUMS" else files[kind][name]
            if kind == "stall" and name != "SHA256SUMS":
                self.send_response(200); self.send_header("Content-Length", str(len(body))); self.end_headers()
                self.wfile.write(body[: len(body) // 2]); self.wfile.flush(); time.sleep(30); return
            return self.send(body)
        self.send(b"", 404)

server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler)
server.daemon_threads = True
port = server.server_address[1]
threading.Thread(target=server.serve_forever, daemon=True).start()
closed = socket.socket(); closed.bind(("127.0.0.1", 0)); dead = closed.getsockname()[1]; closed.close()

failed = []
def check(ok, what):
    print(("ok   " if ok else "FAIL ") + what)
    if not ok: failed.append(what)

def fresh_home(name):
    home = work / name
    (home / ".vst3").mkdir(parents=True)
    (home / ".clap").mkdir()
    shutil.copytree(built / "VST3" / VST3, home / ".vst3" / VST3)
    (home / ".vst3" / VST3 / "OLD").write_text("old copy")
    shutil.copy2(built / "CLAP" / CLAP, home / ".clap" / CLAP)
    with open(home / ".clap" / CLAP, "ab") as f: f.write(b"OLD")
    return home

def tree(home):
    return sorted((str(p.relative_to(home)), p.is_file() and sha(p.read_bytes())) for p in home.rglob("*")
                  if ".config" not in p.parts)

def run(api, current, home, timeout=4000, os_name="linux", *more):
    env = {**os.environ, "HOME": str(home)}; env.pop("XDG_CONFIG_HOME", None)
    t = time.time()
    out = subprocess.run([updater, "run", api, current, str(home), str(timeout), os_name, *more],
                         capture_output=True, text=True, env=env, timeout=120)
    return out.stdout + out.stderr, time.time() - t

api = lambda k: f"http://127.0.0.1:{port}/api/{k}"

home = fresh_home("offline")
out, took = run(f"http://127.0.0.1:{dead}/api", OLD, home)
check("Check failed: No connection" in out and took < 5, f"offline: refused connection reported in {took:.1f} s")

out, took = run(api("hang"), OLD, home, 2000)
check("Check failed" in out and took < 15, f"server that never answers: gave up after {took:.1f} s")

out, _ = run(api("empty"), OLD, home)
check("Check failed: the server sent an empty list" in out, "empty answer: says so, and does not blame the system")

# A settings file from a version that still had a Channel list, with each choice it could hold.
for saved in (None, "stable", "beta", "latest"):
    home = fresh_home(f"saved-{saved}")
    settings = home / ".config/Spectral Temper/updates.json"
    if saved:
        settings.parent.mkdir(parents=True)
        settings.write_text(json.dumps({"checkOnOpen": True, "channel": saved, "channelSchema": 3}))
    before = tree(home)
    out, _ = run(api("good"), V, home)
    check(f"{V} is installed. The newest public version is {V}." in out and tree(home) == before,
          f"saved channel {saved}, same version: nothing newer (draft, test version and main build ignored)")
    out, _ = run(api("testonly"), V, home)
    check(f"{V} is installed. There is no public version yet." in out and tree(home) == before,
          f"saved channel {saved}, only test versions on the page: none offered")
    out, _ = run(api("good"), OLD, home)
    kept = json.loads(settings.read_text())
    check(f"check: {V} available" in out and f"install: {V} is installed" in out and (not saved or kept["checkOnOpen"] is True),
          f"saved channel {saved}, on {OLD}: offers and installs {V}, the other settings stay")

for kind, expect in [("badsum", "Checksum mismatch, nothing was installed"),
                     ("evil", "Install failed: Unsafe archive path"),
                     ("stall", "Download failed")]:
    home = fresh_home(kind)
    before = tree(home)
    out, took = run(api(kind), OLD, home, 2000)
    check(expect in out and tree(home) == before and not (work / "escaped").exists(),
          f"{kind}: '{expect}', installed copies unchanged ({took:.1f} s)")

# Closing the project while the server keeps silent must not hold the host up.
for kind, what in [("hang", "the check"), ("stall", "the download")]:
    home = fresh_home("close-" + kind)
    env = {**os.environ, "HOME": str(home)}; env.pop("XDG_CONFIG_HOME", None)
    out = subprocess.run([updater, "run", api(kind), OLD, str(home), "8000", "linux", "close"], capture_output=True, text=True, env=env, timeout=120).stdout
    took = int(re.search(r"closed in (\d+) ms", out).group(1))
    check(out.startswith("busy") and took < 3000, f"closing during {what}: {out.strip()}")

# Several hosts press Update at the same moment.
home = fresh_home("together")
with ThreadPoolExecutor(6) as pool:
    outs = [o for o, _ in pool.map(lambda _: run(api("engine"), OLD, home), range(6))]
folder = home / ".config/Spectral Temper/engines"
m = json.loads((folder / "current.json").read_text())
check(all("live in every open instance" in o for o in outs) and (folder / m["file"]).read_bytes() == new_eng and m["sha256"] == sha(new_eng)
      and not [p for p in folder.iterdir() if p.name.startswith("probe-") or p.name.endswith(".tmp")],
      f"six updates at the same moment: all report success, one whole engine, nothing left over ({sum('live in every' in o for o in outs)} of 6)")

# Folders that cannot be written.
for part in ("engines", ".vst3"):
    home = fresh_home("locked" + part)
    folder = home / (".config/Spectral Temper/engines" if part == "engines" else part)
    folder.mkdir(parents=True, exist_ok=True)
    before = tree(home)
    folder.chmod(0o555)
    out, _ = run(api("engine" if part == "engines" else "good"), OLD, home)
    folder.chmod(0o755)
    check("Install failed" in out and tree(home) == before, f"folder {part} is read-only: {out.strip().splitlines()[-1]}; nothing changed")

home = fresh_home("windows")
out, _ = run(api("good"), OLD, home, 4000, "windows")
saved = home / f"Spectral-Temper-{V}-setup.exe"
check("Close your DAW, finish the installer" in out and saved.exists() and saved.read_bytes() == exe,
      "Windows fallback without engine asset: installer downloaded, verified and saved")

home = fresh_home("e2e")
live, prev = home / ".vst3" / VST3, home / ".vst3" / (VST3 + ".previous")
so = live / "Contents/x86_64-linux/Spectral Temper.so"
out, _ = run(api("good"), OLD, home)
print("     " + out.strip().replace("\n", "\n     "))
settings = json.loads((home / ".config/Spectral Temper/updates.json").read_text())
check(f"{V} is installed. Restart your DAW to use it" in out and "REAPER" not in out, f"update without engine library: staged with restart")
check(not (live / "OLD").exists() and (prev / "OLD").exists(), "VST3 swapped by rename, old copy set aside as .previous")
check(so.read_bytes() == (built / "VST3" / VST3 / "Contents/x86_64-linux/Spectral Temper.so").read_bytes()
      and os.access(so, os.X_OK), "VST3 binary is the release's, executable")
check((home / ".clap" / CLAP).read_bytes() == (built / "CLAP" / CLAP).read_bytes(), "CLAP swapped too")
check(settings.get("pending", {}).get("version") == f"{V}", "pending swap recorded")
check(not any(p.name.endswith(".incoming") for p in home.rglob("*")), "no unpacked leftovers")

env = {**os.environ, "HOME": str(home)}; env.pop("XDG_CONFIG_HOME", None)
host = subprocess.run([hostexe, str(live)], capture_output=True, text=True, env=env, timeout=120)
print("     " + (host.stdout + host.stderr).strip())
settings = json.loads((home / ".config/Spectral Temper/updates.json").read_text())
check(host.returncode == 0 and str(live) in host.stdout, "next start: headless host loaded the new VST3")
check(not prev.exists() and not (home / ".clap" / (CLAP + ".previous")).exists() and "pending" not in settings,
      "next start: the plug-in finished the swap and removed the old copies")

# Versioned engine shared libraries: live swap without restart when shim ABI matches!
# Also exercises 301 repository-rename redirect on both the API call and the 301->302 asset chain.
engines = lambda home: home / ".config/Spectral Temper/engines"

home = fresh_home("engine-live")
before = tree(home)
out, _ = run(f"http://127.0.0.1:{port}/old-api/engine", OLD, home)
manifest = engines(home) / "current.json"
m = json.loads(manifest.read_text()) if manifest.exists() else {}
saved_eng = engines(home) / m.get("file", "") if m else Path()
check(f"Updated to {NEW_VER} live in every open instance" in out
      and manifest.exists() and m.get("shimAbi") == ABI and m.get("sha256") == sha(new_eng)
      and saved_eng.exists() and saved_eng.read_bytes() == new_eng
      and tree(home) == before,
      "engine-live: installed shared library live without touching plug-in binary or asking to restart")

out2, _ = run(api("engine"), OLD, home)
check(f"{NEW_VER} is installed. " in out2, "after live engine update, check counts the installed engine library")

# Next start loads the installed engine shared library; tampering falls back to bundled.
env = {**os.environ, "HOME": str(home)}; env.pop("XDG_CONFIG_HOME", None)
host = subprocess.run([hostexe, str(home / ".vst3" / VST3)], capture_output=True, text=True, env=env, timeout=120)
check(host.returncode == 0 and f"engine {NEW_VER} loaded (installed update)" in host.stderr,
      f"next start: new instance loads installed engine library {NEW_VER}")
saved_eng.write_bytes(new_eng + b"tampered")
host = subprocess.run([hostexe, str(home / ".vst3" / VST3)], capture_output=True, text=True, env=env, timeout=120)
check(host.returncode == 0 and "loaded (installed update)" not in host.stderr,
      "tampered installed engine library is ignored: bundled engine runs")

# Shim ABI mismatch falls back cleanly to staging the full plug-in binary + restart.
home = fresh_home("newabi")
out, _ = run(api("newabi"), OLD, home)
check(f"{V} is installed. Restart your DAW to use it" in out
      and not (engines(home) / "current.json").exists()
      and not (home / ".vst3" / VST3 / "OLD").exists(),
      "newabi: incompatible shim ABI falls back to full package install + restart")

# The same installs inside REAPER name it.
for system, says in [("linux", f"{V} is installed. Restart REAPER to use it"), ("windows", "Close REAPER, finish the installer")]:
    home = fresh_home("in-reaper-" + system)
    out, _ = run(api("good"), OLD, home, 4000, system, "", "REAPER")
    check(says in out and "your DAW" not in out, f"in REAPER, {system}: {out.strip().splitlines()[-1]}")

# Bad engine checksum: nothing installed.
home = fresh_home("badengine")
before = tree(home)
out, _ = run(api("badengine"), OLD, home)
check("Checksum mismatch, nothing was installed" in out and tree(home) == before and not engines(home).exists(),
      "badengine: engine checksum mismatch, nothing installed")

# Windows live engine library update: installs DLL without downloading or opening setup.exe.
home = fresh_home("engine-windows")
out, _ = run(api("engine"), OLD, home, 4000, "windows")
check(f"Updated to {NEW_VER} live in every open instance" in out
      and (engines(home) / "current.json").exists()
      and not (home / f"Spectral-Temper-{NEW_VER}-setup.exe").exists(),
      "Windows live update: installs engine DLL in place without running installer or restarting")

server.shutdown()
shutil.rmtree(work)
print(f"{'FAILED ' + str(len(failed)) if failed else 'all'} update cases {'' if failed else 'passed'}")
sys.exit(1 if failed else 0)
