# SPDX-License-Identifier: GPL-3.0-or-later
"""A throwaway REAPER on a private display. It never touches the user's REAPER.

It has its own Xvfb display, its own profile (-cfgfile) and HOME inside the work folder, a dummy audio
device, only the plug-ins under test, and -newinst so a running REAPER is never asked to do the job.
"""

import json
import os
import shutil
import signal
import subprocess
import threading
import time
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
DROP = ("XAUTHORITY", "WAYLAND_DISPLAY", "DBUS_SESSION_BUS_ADDRESS", "PIPEWIRE_REMOTE", "PULSE_SERVER", "JACK_DEFAULT_SERVER")
MIN_FREE_MB = 8192
_LAUNCH_LOCK = threading.Lock()


def available_mb():
    for line in Path("/proc/meminfo").read_text().splitlines():
        if line.startswith("MemAvailable:"):
            return int(line.split()[1]) // 1024
    return 0


def wait_for_memory(min_mb=MIN_FREE_MB, timeout=120):
    deadline = time.monotonic() + timeout
    while True:
        avail = available_mb()
        if avail >= min_mb:
            return avail
        if time.monotonic() >= deadline:
            raise Dead(f"only {avail} MB memory available, need at least {min_mb} MB to start REAPER")
        time.sleep(0.5)


class Dead(RuntimeError):
    pass


def stop(p):
    if p is None or p.poll() is not None:
        return
    for sig, wait in ((signal.SIGTERM, 6), (signal.SIGKILL, 5)):
        try:
            os.killpg(p.pid, sig)
            p.wait(timeout=wait)
            return
        except ProcessLookupError:
            return
        except subprocess.TimeoutExpired:
            pass


class Rig:
    def __init__(self, work, reaper, xvfb, effect, vst3, clap):
        self.work, self.reaper, self.xvfb = Path(work).resolve(), str(reaper), str(xvfb)
        shutil.rmtree(self.work, ignore_errors=True)
        self.profile, self.home, self.cmd = self.work / "profile", self.work / "home", self.work / "cmd"
        for d in (self.profile / "Effects", self.home / ".config", self.work / "vst3", self.work / "clap", self.work / "peaks", self.work / "none"):
            d.mkdir(parents=True)
        shutil.copy2(effect, self.profile / "Effects")
        shutil.copytree(vst3, self.work / "vst3" / Path(vst3).name)
        shutil.copy2(clap, self.work / "clap")
        (self.profile / "reaper.ini").write_text(
            "[reaper]\nlinux_audio_mode=2\nloadlastproj=0\nsplashscreen=0\nrenderclosewhendone=4\nundomask=127\n"
            f"vstpath={self.work}/vst3\nclap_path_linux-x86_64={self.work}/clap\naltpeaks=1\naltpeakspath={self.work}/peaks\n"
            "\n[audioconfig]\naudiodev=dummy\nmode=0\n")
        self.display = self.p = self.x = None

    def __enter__(self):
        r, w = os.pipe()
        with open(self.work / "xvfb.log", "ab") as log:
            self.x = subprocess.Popen([self.xvfb, "-displayfd", str(w), "-screen", "0", "2560x1500x24", "-nolisten", "tcp", "-noreset"],
                                      pass_fds=(w,), stdout=log, stderr=log, start_new_session=True)
        os.close(w)
        with os.fdopen(r) as f:
            number = f.readline().strip()
        if not number.isdigit():
            raise Dead(f"Xvfb did not start, see {self.work}/xvfb.log")
        self.display = ":" + number
        try:
            self.launch()
        except BaseException:   # "with" does not clean up after a failed start
            self.__exit__()
            raise
        return self

    def __exit__(self, *_):
        stop(self.p)
        stop(self.x)

    def env(self):
        e = {k: v for k, v in os.environ.items() if k not in DROP}
        return dict(e, DISPLAY=self.display, HOME=str(self.home), XDG_CONFIG_HOME=str(self.home / ".config"),
                    XDG_DATA_HOME=str(self.home / ".local/share"), XDG_CACHE_HOME=str(self.home / ".cache"),
                    GATE_DIR=str(self.cmd), LC_ALL="C.UTF-8")

    def launch(self):
        with _LAUNCH_LOCK:
            wait_for_memory()
            shutil.rmtree(self.cmd, ignore_errors=True)
            self.cmd.mkdir()
            self.n = 1
            with open(self.work / "reaper.log", "a") as log:
                self.p = subprocess.Popen([self.reaper, "-newinst", "-nosplash", "-cfgfile", str(self.profile / "reaper.ini"), str(HERE / "server.lua")],
                                          cwd=self.work, env=self.env(), stdout=log, stderr=log, start_new_session=True)
        self.lua("return 1", timeout=60)

    def restart(self):
        stop(self.p)
        self.launch()

    def lua(self, code, timeout=60):
        """Run Lua inside REAPER and return its result."""
        (self.cmd / "new").write_text(code)
        os.rename(self.cmd / "new", self.cmd / f"{self.n}.lua")
        answer, t = self.cmd / f"{self.n}.json", time.monotonic()
        self.n += 1
        while not answer.exists():
            if self.p.poll() is not None:
                raise Dead(f"REAPER crashed (exit {self.p.returncode}) while running: {code.strip()[:160]}")
            if time.monotonic() - t > timeout:
                raise Dead(f"REAPER stopped answering; windows: {self.windows()}")
            time.sleep(0.02)
        r = json.loads(answer.read_text())
        if not r["ok"]:
            raise RuntimeError(r.get("res"))
        return r.get("res")

    def xdo(self, *args):
        return subprocess.run(["xdotool", *map(str, args)], env=self.env(), capture_output=True, text=True, timeout=20).stdout.split()

    def windows(self):
        return [" ".join(self.xdo("getwindowname", i)) for i in self.xdo("search", "--onlyvisible", "--name", ".")[:20]]

    def window(self, name, timeout=10):
        t = time.monotonic()
        while True:
            ids = self.xdo("search", "--onlyvisible", "--name", name)
            if ids:
                return ids[0]
            if time.monotonic() - t > timeout:
                raise RuntimeError(f"no window called {name}; there are: {self.windows()}")
            time.sleep(0.1)

    def shot(self, window):
        """The window's pixels as a height x width x 3 array."""
        raw = subprocess.run(["xwd", "-silent", "-id", window], env=self.env(), capture_output=True, check=True, timeout=20).stdout
        head = np.frombuffer(raw[:100], ">u4")
        size, width, height, bits, line, colours = (int(head[i]) for i in (0, 4, 5, 11, 12, 19))
        pixels = np.frombuffer(raw[size + colours * 12:], np.uint8)[: line * height].reshape(height, line)
        return pixels[:, : width * bits // 8].reshape(height, width, bits // 8)[:, :, 2::-1].copy()
