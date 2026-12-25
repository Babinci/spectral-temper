# SPDX-License-Identifier: GPL-3.0-or-later
"""Test the native Update button in a private REAPER against a local release server.

usage:
  update_button.py --work DIR --reaper BIN --xvfb BIN --releases DIR --to PKGDIR --to-version V --pictures DIR [--jobs 3] [--case NAME]
"""

import argparse
import concurrent.futures
import fnmatch
import hashlib
import http.server
import json
import os
import re
import shutil
import signal
import subprocess
import sys
import tarfile
import threading
import time
from pathlib import Path

import numpy as np
from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parent))
import real_host as rh
from real_host import BUSY, FORMATS, LIB, Gate, db
from rig import Dead, Rig, stop

V3 = "Spectral Temper.vst3"
CL = "Spectral Temper.clap"
ENG_ASSET = "Spectral-Temper-engine-Linux-x86_64.so"
PKG_ASSET = "Spectral-Temper-Linux-x86_64.tar.gz"
JSFX_ASSET = "Spectral-Temper.jsfx"
ASSETS = ("SHA256SUMS", ENG_ASSET, PKG_ASSET, JSFX_ASSET)
CHIP, CHECK, UPDATE = (1067, 20), (718, 187), (950, 187)
W, H = 1120, 680

START_LIST = Path(__file__).resolve().parents[1] / "update_from.txt"
FAR = "99.0.0"   # a public version above everything, only listed, never downloaded
TEST = "99.0.0-beta.1"   # a test version above everything: no version may offer it from here on
# Up to 1.6.1 the window had a Channel list. The places of the list and of its lines when it is open:
CHANNEL, ROWS = (793, 224), {"stable": 253, "beta": 278}
CHANNELS = (("Stable releases", "stable"), ("Beta releases", "beta"))
# What such a version can have left in the settings file, and nothing at all.
SAVED = ("no settings", None), ("saved Stable", "stable"), ("saved Beta", "beta"), ("saved Latest", "latest")


def sha(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def slug(text):
    return re.sub(r"[^A-Za-z0-9.+-]+", "-", text).strip("-")


def parse_version(text):
    s = text.strip().lstrip("v")
    build = 0
    if "+" in s:
        s, meta = s.split("+", 1)
        if not meta.startswith("main.") or not meta[5:].isdigit():
            raise ValueError(f"invalid version {text}")
        build = int(meta[5:])
    if "-beta." in s:
        base, beta = s.split("-beta.", 1)
        nums = base.split(".")
        if len(nums) != 3 or not all(p.isdigit() for p in nums) or not beta.isdigit():
            raise ValueError(f"invalid version {text}")
        return (int(nums[0]), int(nums[1]), int(nums[2]), int(beta), build)
    nums = s.split(".")
    if len(nums) != 3 or not all(p.isdigit() for p in nums):
        raise ValueError(f"invalid version {text}")
    return (int(nums[0]), int(nums[1]), int(nums[2]), 10**9, build)


def next_version(version):
    """A higher version with as many letters, so it can be written into a finished engine file."""
    at = max(i for i, c in enumerate(version) if c.isdigit() and c != "9")
    return version[:at] + str(int(version[at]) + 1) + version[at + 1:]


def next_package(pkg, dest, to):
    """The files under test, with an engine that calls itself version TO."""
    version = probe_engine(pkg / ENG_ASSET)[2]
    dest.mkdir(parents=True, exist_ok=True)
    for name in (PKG_ASSET, JSFX_ASSET):
        shutil.copy2(pkg / name, dest / name)
    (dest / ENG_ASSET).write_bytes((pkg / ENG_ASSET).read_bytes().replace(version.encode(), to.encode()))
    (dest / "SHA256SUMS").write_text("".join(f"{sha(dest / n)}  {n}\n" for n in ASSETS[1:]))


def read_starts():
    """The starts of tests/e2e/update_from.txt and the versions that are on the release page."""
    rows = [[x.strip() for x in line.split("|")] for line in START_LIST.read_text().splitlines() if line and line[0] != "#"]
    versions = [r for r in rows if r[0] in ("from", "test")]
    starts = [{"label": r[1], "version": r[1], "base": r[1], "click_k": 1 + i % 2, "through": False} for i, r in enumerate(versions)]
    starts += [{"label": f"{r[1]} from {r[2]}", "version": r[1], "base": r[2], "click_k": 1, "through": True} for r in rows if r[0] == "through"]
    return starts, sorted((r[1] for r in versions if r[0] == "from"), key=parse_version, reverse=True)


def build_cases(to_version):
    target = parse_version(to_version)
    after = next_version(to_version)
    # The version under test must find the one after it, or its users are stuck.
    cases = [{"label": "this version", "version": to_version, "base": to_version, "click_k": 1 + i % 2, "through": False,
              "to_version": after, "channel": key, "name": f"this version to the next, {label}"} for i, (label, key) in enumerate(SAVED)]
    for start in read_starts()[0]:
        if parse_version(start["version"]) >= target:
            continue
        for ch_label, ch_key in CHANNELS if parse_version(start["version"]) < parse_version("1.6.2") else (("no Channel list", None),):
            cases.append({
                **start,
                "to_version": to_version,
                "channel_label": ch_label,
                "channel": ch_key,
                "name": f"{start['label']} to {to_version}, {ch_label}",
            })
    return cases


def probe_engine(so_path):
    code = (
        "import ctypes, json, sys\n"
        "class Api(ctypes.Structure):\n"
        "    _fields_ = [('size', ctypes.c_uint32), ('abi', ctypes.c_uint32), ('params', ctypes.c_uint32), ('version', ctypes.c_char_p)]\n"
        "lib = ctypes.CDLL(sys.argv[1])\n"
        "fn = ctypes.CFUNCTYPE(ctypes.POINTER(Api))(('sfs_engine_v2_entry', lib))\n"
        "a = fn().contents\n"
        "print(json.dumps([a.abi, a.params, a.version.decode()]))\n"
    )
    out = subprocess.run([sys.executable, "-c", code, str(so_path)], capture_output=True, text=True, check=True, timeout=15).stdout
    abi, params, ver = json.loads(out)
    return int(abi), int(params), ver


def unpack(tar_path, dest):
    shutil.rmtree(dest, ignore_errors=True)
    dest.mkdir(parents=True)
    with tarfile.open(tar_path, "r:gz") as tf:
        for member in tf.getmembers():
            name = member.name.replace("\\", "/")
            while name.startswith("./"):
                name = name[2:]
            if not (name == V3 or name.startswith(V3 + "/") or name == CL):
                continue
            parts = name.split("/")
            if name.startswith("/") or ".." in parts or ":" in name or member.issym() or member.islnk():
                raise ValueError(f"unsafe archive member {member.name}")
            target = (dest / name).resolve()
            if not target.is_relative_to(dest.resolve()):
                raise ValueError(f"archive member escapes destination: {member.name}")
            if member.isdir():
                target.mkdir(parents=True, exist_ok=True)
            elif member.isfile():
                target.parent.mkdir(parents=True, exist_ok=True)
                src = tf.extractfile(member)
                with open(target, "wb") as out:
                    shutil.copyfileobj(src, out)
                if member.mode & 0o111:
                    os.chmod(target, 0o755)


def tree_hashes(root):
    root = Path(root)
    if not root.exists():
        return {}
    return {p.relative_to(root).as_posix(): sha(p) for p in sorted(root.rglob("*")) if p.is_file()}


def plugin_files(vst, clap):
    out = {}
    for prefix, root in ((".vst3", vst), (".clap", clap)):
        if root.exists():
            for p in sorted(root.rglob("*")):
                if p.is_file():
                    out[f"{prefix}/{p.relative_to(root).as_posix()}"] = sha(p)
    return out


def pkg_files(pkg_dir):
    out = {}
    for p in sorted((pkg_dir / V3).rglob("*")):
        if p.is_file():
            out[f".vst3/{p.relative_to(pkg_dir).as_posix()}"] = sha(p)
    out[f".clap/{CL}"] = sha(pkg_dir / CL)
    return out


def read_settings(path):
    if not Path(path).exists():
        return {}
    return json.loads(Path(path).read_text())


def corrupt_sums(data):
    out = []
    for line in data.splitlines(True):
        if ENG_ASSET.encode() in line or PKG_ASSET.encode() in line:
            line = (b"1" if line.startswith(b"0") else b"0") + line[1:]
        out.append(line)
    return b"".join(out)


def wait_until(pred, timeout, step=0.05):
    deadline = time.monotonic() + timeout
    while True:
        val = pred()
        if val:
            return val
        if time.monotonic() >= deadline:
            return False
        time.sleep(step)


def engines_loaded(pid):
    try:
        maps = Path(f"/proc/{pid}/maps").read_text()
    except OSError:
        return []
    found = set()
    for line in maps.splitlines():
        if "engine-" not in line:
            continue
        parts = line.split(None, 5)
        if len(parts) >= 6:
            found.add(re.sub(r".*/(\.config|\.vst3|\.clap)/", r"\1/", parts[5].strip()))
    return sorted(found)


def start_server(pkg_dirs):
    state = {"offer": [], "bad": False, "down": False}
    seen = []
    finished = []
    lock = threading.Lock()
    port_box = [0]

    class Handler(http.server.BaseHTTPRequestHandler):
        def log_message(self, *args):
            pass

        def do_GET(self):
            path = self.path.split("?")[0]
            with lock:
                seen.append(path)
                offer = list(state["offer"])
                bad, down = state["bad"], state["down"]
            parts = path.strip("/").split("/")
            base = f"http://127.0.0.1:{port_box[0]}"
            if parts[0] == "api" and down:
                self.send_response(503)
                self.send_header("Content-Length", "0")
                self.end_headers()
                with lock:
                    finished.append(path)
                return
            if parts[0] == "api":
                body = []
                for ver in offer:
                    body.append({
                        "tag_name": "v" + ver,
                        "name": f"Spectral Temper v{ver}",
                        "draft": False,
                        "prerelease": "-" in ver,
                        "html_url": base,
                        "assets": [{"name": n, "browser_download_url": f"{base}/dl/{ver}/{n}"} for n in ASSETS],
                    })
                data = json.dumps(body).encode()
            elif len(parts) == 3 and parts[0] == "dl" and parts[1] in pkg_dirs and parts[2] in ASSETS:
                data = (pkg_dirs[parts[1]] / parts[2]).read_bytes()
                if parts[2] == "SHA256SUMS" and bad:
                    data = corrupt_sums(data)
            else:
                self.send_response(404)
                self.end_headers()
                return
            self.send_response(200)
            self.send_header("Content-Length", str(len(data)))
            self.end_headers()
            self.wfile.write(data)
            with lock:
                finished.append(path)

    server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler)
    server.daemon_threads = True
    port_box[0] = server.server_address[1]
    threading.Thread(target=server.serve_forever, daemon=True).start()
    return server, f"http://127.0.0.1:{port_box[0]}/api", state, seen, finished, lock


def build_project(rig, project):
    loaded = rig.lua(LIB + f"""reaper.Main_OnCommand(40023, 0)
    reaper.GetSetProjectInfo(0, "PROJECT_SRATE", 48000, true) reaper.GetSetProjectInfo(0, "PROJECT_SRATE_USE", 1, true)
    local o = {{}}
    for k = 0, 3 do reaper.InsertTrackAtIndex(k, true) local t = reaper.GetTrack(0, k)
      reaper.GetSetMediaTrackInfo_String(t, "P_NAME", k == 0 and "raw" or names[k]:match("^%w+"), true)
      reaper.SetOnlyTrackSelected(t) reaper.SetEditCurPos(0, false, false) reaper.InsertMedia("{rig.work}/material.wav", 0)
      if k > 0 then o[k] = {{reaper.TrackFX_AddByName(t, names[k], false, -1), reaper.TrackFX_GetNumParams(t, 0)}} end end
    reaper.SetEditCurPos(0, false, false) return o""", 90)
    rig.lua(f'reaper.Main_SaveProjectEx(0, "{project}", 0)')
    return loaded


def values_250(rig):
    return np.array(rig.lua(LIB + "local o={} for i=0,249 do o[i+1]=read(i) end return o"))


def param_counts(rig):
    return rig.lua(LIB + "return {reaper.TrackFX_GetNumParams(track(2),0), reaper.TrackFX_GetNumParams(track(3),0)}")


def run_case(args, case):
    case_name = case["name"]
    to_ver = case["to_version"]
    releases_dir = Path(args.releases).resolve()
    to_dir = Path(args.to).resolve()
    case_work = Path(args.work).resolve() / slug(case_name)
    pic_dir = Path(args.pictures).resolve() / slug(case_name)
    shutil.rmtree(pic_dir, ignore_errors=True)
    pic_dir.mkdir(parents=True, exist_ok=True)
    case_work.mkdir(parents=True, exist_ok=True)

    def emit(label, ok, detail):
        return rh.check(f"{case_name}: {label}", ok, detail)

    def info(text):
        print(f"INFO {case_name}: {text}", flush=True)

    base_ver = case["base"]
    base_pkg_dir = releases_dir / base_ver
    if case["label"] == "this version":
        base_pkg_dir, to_dir = to_dir, case_work / "next"
        next_package(base_pkg_dir, to_dir, to_ver)
    public = read_starts()[1]
    pkg_dirs = {v: releases_dir / v for v in public} | {to_ver: to_dir}
    page = [v for v in public if parse_version(v) <= parse_version(case["version"])]   # as it was when this start was the newest
    unpacked_base = case_work / "pkg-base"
    unpacked_to = case_work / "pkg-to"
    unpack(base_pkg_dir / PKG_ASSET, unpacked_base)
    unpack(to_dir / PKG_ASSET, unpacked_to)
    missing = [n for n in (V3, CL) if not (unpacked_to / n).exists()]
    if not emit("the package holds both plug-ins", not missing, f"missing {missing}" if missing else f"{V3}, {CL}"):
        return

    base_abi, base_params, _ = probe_engine(base_pkg_dir / ENG_ASSET)
    to_abi, to_params, to_eng_ver = probe_engine(to_dir / ENG_ASSET)
    is_live = (base_abi == to_abi and base_params == to_params)
    want_pkg = pkg_files(unpacked_to)
    to_eng_sha = sha(to_dir / ENG_ASSET)
    base_jsfx = base_pkg_dir / JSFX_ASSET
    base_jsfx_sha = sha(base_jsfx)

    info(f"start {case['label']} ({base_abi}/{base_params}) -> {to_ver} ({to_abi}/{to_params}, engine {to_eng_ver}) mode={'LIVE' if is_live else 'RESTART'}")

    server, api_url, state, seen, finished, lock = start_server(pkg_dirs)
    os.environ["SFS_UPDATE_API"] = api_url
    os.environ.pop("XDG_CONFIG_HOME", None)

    def clear_seen():
        with lock:
            seen.clear()
            finished.clear()

    def get_seen():
        with lock:
            return list(seen)

    def has_seen(pred):
        with lock:
            return any(pred(p) for p in seen)

    def has_finished(pred):
        with lock:
            return any(pred(p) for p in finished)

    def on_term(*_):
        raise SystemExit(143)

    signal.signal(signal.SIGTERM, on_term)

    rig_work = case_work / "rig"
    rig = Rig(rig_work, args.reaper, args.xvfb, base_jsfx, unpacked_base / V3, unpacked_base / CL)
    vst, clap = rig.home / ".vst3", rig.home / ".clap"
    (rig.work / "vst3").rename(vst)
    (rig.work / "clap").rename(clap)
    ini = rig.profile / "reaper.ini"
    ini.write_text(ini.read_text().replace(f"{rig.work}/vst3", str(vst)).replace(f"{rig.work}/clap", str(clap)))
    engines = rig.home / ".config/Spectral Temper/engines"
    settings = rig.home / ".config/Spectral Temper/updates.json"
    profile_jsfx = rig.profile / "Effects" / JSFX_ASSET
    log_path = rig.work / "reaper.log"

    pic_num = [0]
    window, moved = [base_ver], {True: 0, False: 0}   # the version of the open windows, and the clicks that needed a mouse move
    k = case["click_k"]
    fmt = FORMATS[k]

    try:
        with rig:
            g = Gate(rig, base_jsfx)

            def snap(label, which):
                pic_num[0] += 1
                rig.xdo("mousemove", 2500, 1450)
                time.sleep(0.25)
                for idx in which:
                    img = rig.shot(g.ids[idx])[-H:, :W]
                    Image.fromarray(img).save(pic_dir / f"{pic_num[0]:02d}-{label}-{FORMATS[idx]}.png")

            def click(idx, x, y, wait=0.3):
                geo = dict(p.split("=") for p in rig.xdo("getwindowgeometry", "--shell", g.ids[idx]))
                ox, oy = int(geo["X"]), int(geo["Y"]) + int(geo["HEIGHT"]) - H
                rig.xdo("mousemove", ox + x, oy + y)
                time.sleep(0.1)
                rig.xdo("mousedown", 1)
                time.sleep(0.08)
                rig.xdo("mouseup", 1)
                if wait:
                    time.sleep(wait)

            def pushed(idx, x, y, wait, taken):
                """A click. Windows before 1.6.5 could keep it until the mouse moved (JUCE on Linux), so only there a hand
                that moves on by a few pixels may follow. One event can get stuck like the click. It never clicks again."""
                click(idx, x, y, 0)
                if idx and parse_version(window[0]) < parse_version("1.6.5") and not wait_until(taken, 1):
                    for _ in range(6):
                        rig.xdo("mousemove_relative", 1, 0)
                        time.sleep(0.05)
                    moved[bool(wait_until(taken, 3))] += 1
                if wait:
                    time.sleep(wait)

            def click_opens(idx, x, y, place, wait):
                """Click and wait until something opens at this place. A busy computer can draw it late, and the next
                click would then hit what is under it. What never opens is not waited for longer: the next check fails."""
                def look():
                    return rig.shot(g.ids[idx])[-H:, :W][place].astype(int)
                rest = look()
                opened = lambda: (np.abs(look() - rest).max(2) > 2).sum() > 200
                pushed(idx, x, y, wait, opened)
                wait_until(opened, 3)

            def download():
                return has_seen(lambda p: p.startswith("/dl/"))

            def panel(idx):
                """What the window shows: is there a gold Update button, is the line about the restart gold?"""
                img = rig.shot(g.ids[idx])[-H:, :W].astype(int)
                gold = np.abs(img - (240, 196, 92)).max(2) < 45
                return bool(gold[176:198, 700:1090].mean() > 0.5), bool(gold[136:164, 640:1060].sum() > 60)

            def answer(idx, offer, down=False):
                """Check against this release list. Returns (asked, gold button, picture of the lines with the answer)."""
                state["offer"], state["down"] = offer, down
                asked = check_now(idx)
                state["down"] = False
                rig.xdo("mousemove", 2500, 1450)
                time.sleep(0.25)
                return asked, panel(idx)[0], rig.shot(g.ids[idx])[-H:, :W][90:166, 640:1060].astype(int)

            def nothing_offered(idx, offer):
                """No button and nothing happens where it would be. A check that failed looks different, so it cannot pass for this."""
                down = answer(idx, offer, down=True)
                asked, offers, lines = answer(idx, offer)
                restart = panel(idx)[1]
                click(idx, *UPDATE, 1.0)
                worked = bool(np.abs(lines - down[2]).max() > 60)
                return asked and down[0] and worked and not offers and not down[1] and not restart, lines, f"answered={worked} button={offers}"

            def reopen_panel(idx):
                g.editors(False)
                g.editors(True)
                rig.xdo("windowraise", g.ids[idx])
                time.sleep(0.15)
                click_opens(idx, *CHIP, np.s_[90:166, 640:1060], 0.45)

            def check_now(idx):
                clear_seen()
                pushed(idx, *CHECK, 0, lambda: has_seen(lambda p: p == "/api"))
                ok = wait_until(lambda: has_finished(lambda p: p == "/api"), 10)
                if ok:
                    time.sleep(0.45)
                return ok

            def select(idx, key, tries=30):
                """Choose a channel with the mouse in an older version. Up to 1.6.0 the window could put the old one back before the choice was stored."""
                for i in range(1, tries + 1):
                    time.sleep(0.007 * (i % 5))
                    click_opens(idx, *CHANNEL, np.s_[242:290, 700:886], 0.25)
                    click(idx, CHANNEL[0], ROWS[key], 0.1)
                    if wait_until(lambda: read_settings(settings).get("channel") == key, 0.4):
                        return i
                return 0

            def no_temp_files():
                return (
                    not list(vst.glob("*.incoming"))
                    and not list(clap.glob("*.incoming"))
                    and not (engines.exists() and (list(engines.glob("probe-*")) or list(engines.glob("*.tmp"))))
                )

            def log_since(pos):
                if not log_path.exists():
                    return ""
                with open(log_path, "rb") as f:
                    f.seek(pos)
                    return f.read().decode(errors="replace")

            loaded = build_project(rig, g.project)
            ok = all(fx == 0 and n >= 250 for fx, n in loaded)
            if not emit("all three formats load", ok, f"slots/params {loaded}"):
                return

            if case["through"]:
                mid = case["version"]
                state["offer"] = [v for v in public if parse_version(v) <= parse_version(mid)]
                state["bad"] = False
                reopen_panel(k)
                asked = check_now(k)
                pushed(k, *UPDATE, 0, download)
                live_ok = wait_until(lambda: read_settings(engines / "current.json").get("version") == mid and no_temp_files(), 30)
                eng_ok = wait_until(lambda: any(mid in e for e in engines_loaded(rig.p.pid)), 15)
                m = read_settings(engines / "current.json")
                ok = asked and live_ok and eng_ok and plugin_files(vst, clap) == pkg_files(unpacked_base)
                emit(f"{base_ver} took {mid} live", ok, f"current={m.get('version')} engines={engines_loaded(rig.p.pid)}")
                if not ok:
                    return

            own = case["label"] == "this version"
            if own:
                # The settings file is read at every check, so what an older version left there counts from now on.
                if case["channel"]:
                    settings.parent.mkdir(parents=True, exist_ok=True)
                    settings.write_text(json.dumps({"checkOnOpen": False, "channel": case["channel"], "channelSchema": 3}))
                reopen_panel(k)
                snap("before-check", (k,))
                was_files, was_engines, was_settings = plugin_files(vst, clap), tree_hashes(engines), read_settings(settings)
                quiet, lines, detail = nothing_offered(k, [TEST, *page])
                dl = [p for p in get_seen() if p.startswith("/dl/")]
                snap("test-version-not-offered", (k,))
                same = plugin_files(vst, clap) == was_files and tree_hashes(engines) == was_engines
                emit("a test version is not offered", quiet and not dl and same, f"{detail} dl={dl} files_same={same}")
                without = answer(k, page)
                emit("says the same as without the test version", without[0] and not np.abs(without[2] - lines).max(), "the lines of the answer, pixel by pixel")
                click(k, *CHANNEL, 0.25)
                click(k, CHANNEL[0], ROWS["beta"], 0.25)
                # The switch for checking on open is there now, so only that one may change.
                now, was = ({a: b for a, b in (x or {}).items() if a != "checkOnOpen"} for x in (read_settings(settings), was_settings))
                emit("no Channel list where it was", now == was, f"settings {now}, before {was}")
            elif case["channel"] == "beta":
                reopen_panel(k)
                tries = select(k, "beta")
                if not emit(f"{case['channel_label']} chosen", tries, f"stored after {tries} tries"):
                    return

            state["offer"] = [to_ver, *page]
            state["bad"] = False

            # Found case step 1: save project and keep baseline values and render.
            # Max cut stays as the old version opened it: a new start value must not reach this project.
            g.put({i: v for i, v in BUSY.items() if i != 13})
            # Heron sounds different since 1.6.2 on purpose. Canopy must not change with an update.
            rig.lua("local idx={250,282,282} for k=1,3 do reaper.TrackFX_SetParamNormalized(reaper.GetTrack(0,k),0,idx[k],0.5) end")
            time.sleep(0.5)   # CLAP takes a new filter only while REAPER processes it
            g.save()
            old_values = values_250(rig)
            old_params = param_counts(rig)
            old_sound = g.render(48000)
            was_files = plugin_files(vst, clap)
            was_engines = tree_hashes(engines)

            # Step 2: damaged download (both engine and package hashes corrupted).
            state["bad"] = True
            reopen_panel(k)
            asked = check_now(k)
            pushed(k, *UPDATE, 0, download)
            got_dl = wait_until(lambda: has_finished(lambda p: p.endswith("SHA256SUMS")) and has_finished(lambda p: p.endswith((ENG_ASSET, PKG_ASSET))), 20)
            wait_until(no_temp_files, 15)
            time.sleep(0.5)
            got = get_seen()
            snap("damaged", (k,))
            bad_ok = (
                asked
                and got_dl
                and plugin_files(vst, clap) == was_files
                and tree_hashes(engines) == was_engines
                and "pending" not in read_settings(settings)
            )
            emit("damaged download: nothing installed", bad_ok, f"asked={[Path(p).name for p in got]}")

            # Step 3: good download.
            state["bad"] = False
            reopen_panel(k)
            asked = check_now(k)
            offers = panel(k)[0]
            snap("found", (k,))
            log_pos = log_path.stat().st_size if log_path.exists() else 0
            pushed(k, *UPDATE, 0, download)
            wait_until(lambda: has_seen(lambda p: p.endswith("SHA256SUMS")) and has_seen(lambda p: p.endswith((ENG_ASSET, PKG_ASSET))), 20)
            if is_live:
                done = wait_until(lambda: read_settings(engines / "current.json").get("version") == to_ver and no_temp_files(), 30)
                wait_until(lambda: any(to_ver in e for e in engines_loaded(rig.p.pid)) and len(re.findall(rf"engine {re.escape(to_ver)} (?:running|loaded)", log_since(log_pos))) >= 2, 15)
            else:
                done = wait_until(
                    lambda: (vst / (V3 + ".previous")).exists()
                    and (clap / (CL + ".previous")).exists()
                    and read_settings(settings).get("pending", {}).get("version") == to_ver
                    and no_temp_files(),
                    30,
                )
            time.sleep(0.4)
            got = get_seen()
            snap("after-update", (k,))
            restart_line = panel(k)[1]
            emit("the window asks for a restart" if not is_live else "the window asks for no restart", restart_line != is_live, f"gold line {restart_line}")
            found_ok = (
                asked
                and offers
                and any(p == "/api" for p in got)
                and any(p == f"/dl/{to_ver}/SHA256SUMS" for p in got)
                and any(p in (f"/dl/{to_ver}/{ENG_ASSET}", f"/dl/{to_ver}/{PKG_ASSET}") for p in got)
            )
            emit("found", found_ok, f"asked={got}")

            # Step 4: verify live swap or staged restart install.
            cur_files = plugin_files(vst, clap)
            pending = read_settings(settings).get("pending", {})
            if is_live:
                manifest = read_settings(engines / "current.json")
                eng_path = engines / manifest.get("file", "")
                eng_ok = manifest.get("version") == to_ver and eng_path.is_file() and sha(eng_path) == to_eng_sha
                emit(
                    "live install",
                    done and eng_ok and cur_files == was_files and not pending,
                    f"current={manifest.get('version')} files_same={cur_files == was_files} pending={pending.get('version')}",
                )
                chunk = log_since(log_pos)
                hits = re.findall(rf"engine {re.escape(to_ver)} (?:running|loaded)[^\n]*", chunk)
                used = engines_loaded(rig.p.pid)
                emit(
                    f"both open formats run {to_ver} live",
                    len(hits) >= 2 and any(to_ver in e for e in used),
                    f"log_hits={len(hits)} engines={used}",
                )
            else:
                no_prev = {a: b for a, b in cur_files.items() if ".previous" not in a}
                has_prev = (vst / (V3 + ".previous")).exists() and (clap / (CL + ".previous")).exists()
                emit(
                    "staged for restart",
                    done and no_prev == want_pkg and has_prev and pending.get("version") == to_ver,
                    f"files_match={no_prev == want_pkg} prev={has_prev} pending={pending.get('version')}",
                )

            # Step 6: before any restart, add one more VST3 and one more CLAP copy, VST3 first.
            alive = True
            try:
                g.play()
                g.until(0.5)
                g.stop()
            except Dead as e:
                alive = False
                emit("plays on after the update", False, str(e).splitlines()[0][:120])

            if alive:
                for label, track_idx, old_count in (
                    ("a VST3 copy added before the restart", 2, old_params[0]),
                    ("a CLAP copy added before the restart", 3, old_params[1]),
                ):
                    try:
                        res = rig.lua(
                            LIB + f"local t = track({track_idx}) local i = reaper.TrackFX_AddByName(t, names[{track_idx}], false, -1) "
                            "return {i, i >= 0 and reaper.TrackFX_GetNumParams(t, i) or -1}",
                            90,
                        )
                        emit(label, res[0] == 1 and res[1] == old_count, f"slot/params {res} engines={engines_loaded(rig.p.pid)}")
                    except Dead as e:
                        alive = False
                        emit(f"{label} closes REAPER", False, str(e).splitlines()[0][:120])
                        break

            if alive:
                try:
                    rig.lua(LIB + "for k = 2, 3 do if reaper.TrackFX_GetCount(track(k)) > 1 then reaper.TrackFX_Delete(track(k), 1) end end")
                except Dead as e:
                    alive = False
                    emit("extra copies removed", False, str(e).splitlines()[0][:120])

            # Step 7: RESTART only, press Update in the other format too when still offered.
            if alive and not is_live:
                other = 3 - k
                reopen_panel(other)
                check_now(other)
                prev_mtime = settings.stat().st_mtime_ns if settings.exists() else 0
                pushed(other, *UPDATE, 0, download)
                if wait_until(lambda: has_seen(lambda p: p.endswith("SHA256SUMS")), 2.0):
                    wait_until(lambda: has_finished(lambda p: p.endswith(PKG_ASSET)), 20)
                    wait_until(lambda: (settings.stat().st_mtime_ns if settings.exists() else 0) != prev_mtime and no_temp_files(), 90)   # a busy disk took 39 s to unpack
                    time.sleep(0.4)
                other_files = plugin_files(vst, clap)
                no_prev = {a: b for a, b in other_files.items() if ".previous" not in a}
                has_prev = (vst / (V3 + ".previous")).exists() and (clap / (CL + ".previous")).exists()
                pending = read_settings(settings).get("pending", {})
                emit(
                    "other format update: still the package",
                    no_prev == want_pkg and has_prev and pending.get("version") == to_ver,
                    f"differ={sorted(a for a in {*no_prev, *want_pkg} if no_prev.get(a) != want_pkg.get(a))} prev={has_prev} pending={pending.get('version')}",
                )

            # Step 8: restart and reopen the old project.
            stop(rig.p)
            restart_log_pos = log_path.stat().st_size if log_path.exists() else 0
            rig.launch()
            if not is_live:
                window[0] = to_ver
            g.reopen()
            wait_until(lambda: any(to_ver in e for e in engines_loaded(rig.p.pid)), 10)
            used = engines_loaded(rig.p.pid)
            new_params = param_counts(rig)
            old_tag = base_ver
            want_delta = to_params - base_params
            param_ok = (
                [n - o for n, o in zip(new_params, old_params)] == [want_delta, want_delta]
                and all(n >= to_params for n in new_params)
            )
            # After a live update the plug-in files, and the engine they bring, are still the old ones.
            ver_ok = (any(to_ver in e for e in used) if is_live else bool(used) and all(to_ver in e and old_tag not in e for e in used)) and param_ok
            if case["through"] and not is_live:
                ver_ok = ver_ok and all(case["version"] not in e for e in used)
            if is_live:
                loaded_hits = re.findall(rf"engine {re.escape(to_ver)} loaded", log_since(restart_log_pos))
                ver_ok = ver_ok and len(loaded_hits) >= 2
                detail = f"engines={used} params={old_params}->{new_params} loaded_hits={len(loaded_hits)}"
            else:
                detail = f"engines={used} params={old_params}->{new_params}"
            emit(f"both formats run {to_ver} after restart", ver_ok, detail)

            diff_val = float(np.abs(values_250(rig) - old_values).max())
            emit("values kept", diff_val < 2e-3, f"max diff {diff_val:.2g}")

            max_cuts = rig.lua(LIB + "local out = {} for k = 2, 3 do local t = track(k) local i = reaper.TrackFX_AddByName(t, names[k], false, -1) "
                               "out[#out + 1] = reaper.TrackFX_GetParamNormalized(t, i, 13) * 24 reaper.TrackFX_Delete(t, i) end return out", 90)
            emit("a new copy starts at Max cut 24 dB", all(abs(x - 24) < 1e-3 for x in max_cuts), f"VST3, CLAP {max_cuts}")

            new_sound = g.render(48000)
            for f in ("VST3", "CLAP"):
                diff_db = db(np.abs(new_sound[f] - old_sound[f]).max())
                emit(f"{f} sound unchanged", diff_db < -120.0, f"difference {diff_db:.0f} dBFS")

            if not is_live:
                prev = [p.name for d in (vst, clap) for p in d.glob("*.previous")]
                pending = read_settings(settings).get("pending")
                emit("old copies and pending gone", not prev and not pending, f"prev={prev} pending={pending}")

            # Step 9: script file unchanged, ReaPack wording present, script card picture.
            jsfx_text = profile_jsfx.read_text(errors="replace")
            emit("script file unchanged", sha(profile_jsfx) == base_jsfx_sha, profile_jsfx.name)
            has_reapack = any("ReaPack" in line and "Synchronize" in line for line in jsfx_text.splitlines())
            emit("script names ReaPack and Synchronize", has_reapack, "found" if has_reapack else "missing")
            g.editors(True)
            rig.xdo("windowraise", g.ids[0])
            time.sleep(0.1)
            click(0, *CHIP, 0.35)
            snap("script-card", (0,))

            # Step 10: check again at the end; nothing newer offered.
            reopen_panel(k)
            quiet, _, detail = nothing_offered(k, [to_ver, *page])
            got = get_seen()
            dl = [p for p in got if p.startswith("/dl/")]
            emit("nothing newer offered at end", quiet and not dl, f"{detail} asked={got}")
            snap("final-check", (k,))
            # Whatever the old version had chosen, a test version is not offered, and the next public one is.
            left = read_settings(settings).get("channel")
            quiet, _, detail = nothing_offered(k, [TEST, to_ver, *page])
            emit("a test version is not offered after the update", quiet, f"channel left in the settings: {left}, {detail}")
            info(f"clicks that needed a mouse move: {moved[True]}, that did nothing after it either: {moved[False]}")
            emit("the next public version is offered after the update", answer(k, [FAR, TEST, to_ver, *page])[1], f"offered {FAR}")
    finally:
        server.shutdown()
        server.server_close()


def moves_needed(lines):
    """How many clicks in windows before 1.6.5 needed the mouse to move, and how many did nothing after that either."""
    found = [re.search(r"needed a mouse move: (\d+), .*either: (\d+)", line) for line in lines]
    return [sum(int(m[i]) for m in found if m) for i in (1, 2)]


def run_child(cmd, case_name):
    proc = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, start_new_session=True)
    timed_out = False
    try:
        out, _ = proc.communicate(timeout=300)
        rc = proc.returncode
    except subprocess.TimeoutExpired:
        timed_out = True
        for sig, wait in ((signal.SIGTERM, 5), (signal.SIGKILL, 5)):
            try:
                os.killpg(proc.pid, sig)
                out, _ = proc.communicate(timeout=wait)
                break
            except ProcessLookupError:
                out = ""
                break
            except subprocess.TimeoutExpired:
                out = ""
        rc = -1

    lines = []
    saw_pass = saw_fail = done = False
    for raw in (out or "").splitlines():
        if raw == f"DONE {case_name}":
            done = True
        elif raw.startswith(("PASS ", "FAIL ", "INFO ")):
            lines.append(raw)
            saw_pass |= raw.startswith("PASS ")
            saw_fail |= raw.startswith("FAIL ")
        elif raw.strip():
            lines.append(f"INFO {case_name}: {raw}")

    if timed_out:
        lines.append(f"FAIL {case_name}: timeout | exceeded 300 s")
        saw_fail = True
    elif not done:   # a known failure earlier in the case must not hide this
        lines.append(f"FAIL {case_name}: stopped before its end | exit code {rc}")
        saw_fail = True
    elif not saw_pass and not saw_fail:
        lines.append(f"FAIL {case_name}: no result | no PASS/FAIL line")
        saw_fail = True
    return lines, saw_fail


def main():
    p = argparse.ArgumentParser()
    for name in ("work", "reaper", "xvfb", "releases", "to", "to-version", "pictures"):
        p.add_argument("--" + name, required=True)
    p.add_argument("--child", action="store_true", help=argparse.SUPPRESS)
    p.add_argument("--jobs", type=int, default=3)
    p.add_argument("--case", action="append", help="a case, * stands for anything")
    args = p.parse_args()

    cases = build_cases(args.to_version)
    if args.case:
        match = [c for c in cases if any(fnmatch.fnmatchcase(c["name"], x) for x in args.case)]
        if not match:
            print(f"FAIL {args.case}: unknown case | available {[c['name'] for c in cases]}", flush=True)
            return 1
        cases = match
    if args.child:
        try:
            run_case(args, match[0])
        except Exception as e:
            print(f"FAIL {args.case[0]}: error | {type(e).__name__}: {e}", flush=True)
            return 1
        print(f"DONE {match[0]['name']}", flush=True)
        return 1 if rh.failures > 0 else 0

    if not cases:
        print(f"INFO no start versions lower than {args.to_version}", flush=True)
        return 0

    def case_weight(c):
        if c["through"]:
            return 4
        if c["label"] == "this version":
            return 1
        return 3

    cases = sorted(cases, key=case_weight, reverse=True)
    script = str(Path(__file__).resolve())
    jobs = max(1, args.jobs)
    failed, said = False, []
    with concurrent.futures.ThreadPoolExecutor(max_workers=jobs) as pool:
        futures = []
        for c in cases:
            cmd = [
                sys.executable, script,
                "--work", args.work,
                "--reaper", args.reaper,
                "--xvfb", args.xvfb,
                "--releases", args.releases,
                "--to", args.to,
                "--to-version", args.to_version,
                "--pictures", args.pictures,
                "--case", c["name"], "--child",
            ]
            futures.append((c["name"], pool.submit(run_child, cmd, c["name"])))
        for _, fut in futures:
            lines, bad = fut.result()
            failed |= bad
            said += lines
            for line in lines:
                print(line, flush=True)
    needed, dead = moves_needed(said)
    print(f"{'FAIL' if dead else 'PASS'} clicks in the windows of released versions | {needed} waited for the mouse to move, {dead} did nothing after that either", flush=True)
    failed |= bool(dead)
    print(f"PASS every case was run | {len(futures)}", flush=True)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
