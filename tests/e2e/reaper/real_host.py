# SPDX-License-Identifier: GPL-3.0-or-later
"""The plug-in in a real REAPER: JSFX, VST3 and CLAP side by side in one project, live and rendered.

usage: real_host.py --work DIR --reaper BIN --xvfb BIN --vst3 BUNDLE --clap FILE EFFECT.jsfx [only,these,parts]
Prints "PASS name | detail" or "FAIL name | detail" per check. Pictures of a failure stay in DIR/pictures.
"""

import argparse
import base64
import concurrent.futures
import os
import random
import re
import shutil
import signal
import struct
import subprocess
import sys
import time
import wave
from pathlib import Path

import numpy as np
from PIL import Image

from rig import Dead, Rig

FORMATS = ("JS", "VST3", "CLAP")
W, H = 1120, 680
failures = 0


def check(name, ok, detail):
    global failures
    failures += not ok
    print(f"{'PASS' if ok else 'FAIL'} {name} | {detail}", flush=True)
    return ok


# ------------------------------------------------------------------ test material: synthetic only
SOUND, LENGTH = 2.5, 12.0


def material(path, rate=48000):
    """2.5 s of a voice-like comb, bursts and wide hiss, then silence, so a moving display comes to rest."""
    n, t = int(LENGTH * rate), np.arange(int(LENGTH * rate)) / rate
    g = np.random.default_rng(17)
    mid = sum(np.sin(2 * np.pi * 150 * k * t + k) / k for k in range(1, 30)) * 0.07
    burst = np.exp(-12 * (t % 0.25))
    mid += (0.12 * np.sin(2 * np.pi * 3100 * t) + 0.1 * g.standard_normal(n)) * burst
    side = 0.05 * g.standard_normal(n) + 0.06 * np.sin(2 * np.pi * 7400 * t) * burst
    x = np.stack([mid + side, mid - side], 1) * (t < SOUND)[:, None]
    v = np.clip(x * 8388607, -8388608, 8388607).astype("<i4")
    with wave.open(str(path), "wb") as f:
        f.setnchannels(2), f.setsampwidth(3), f.setframerate(rate)
        f.writeframes(v.view(np.uint8).reshape(n, 2, 4)[:, :, :3].tobytes())


def read_wav(path):
    """A 64-bit float WAV as REAPER writes it."""
    b = Path(path).read_bytes()
    at, channels = 12, 0
    while at < len(b):
        tag, size = b[at : at + 4], struct.unpack("<I", b[at + 4 : at + 8])[0]
        if tag == b"fmt ":
            kind, channels, rate, _, _, bits = struct.unpack("<HHIIHH", b[at + 8 : at + 24])
        if tag == b"data":
            return np.frombuffer(b[at + 8 : at + 8 + size], "<f8" if bits == 64 else "<f4").reshape(-1, channels), rate
        at += 8 + size + (size & 1)
    raise ValueError(f"no audio in {path}")


def db(x):
    return 20 * np.log10(x) if x > 0 else -999.0


# ------------------------------------------------------------------ pictures
def box(x, h, w):
    """The mean of every h x w window."""
    c = np.pad(x, ((1, 0), (1, 0))).cumsum(0).cumsum(1)
    return (c[h:, w:] - c[:-h, w:] - c[h:, :-w] + c[:-h, :-w]) / (h * w)


def least_detail(a, b):
    """How much of any text, button or handle outside the plot the other picture has too: (share, x, y).

    The fonts differ a little in width, so the detail may sit up to 16 pixels aside and 2 up or down."""
    maps = []
    for x in (a, b):
        x = x.mean(2).copy()
        x[78:600, 40:1060] = x[50:80, 990:] = x[:48, 30:228] = 0   # the plot, the reduction readout, the title
        maps.append(box(np.abs(np.diff(x, axis=1, prepend=x[:, :1])), 16, 48))
    found = []
    for p, q in (maps, maps[::-1]):
        near = p.copy()
        for d in range(1, 17):
            near[:, d:] = np.maximum(near[:, d:], p[:, :-d])
            near[:, :-d] = np.maximum(near[:, :-d], p[:, d:])
        near = np.max([np.roll(near, d, 0) for d in range(-2, 3)], 0)
        share = np.where(q > 5, near / np.maximum(q, 1e-9), 1)
        y, x = np.unravel_index(share.argmin(), share.shape)
        found.append((float(share.min()), int(x), int(y)))
    return min(found)


def gold_line(a):
    """The height of the trigger line in every column of the plot, NaN where it is hidden."""
    gold = np.clip(a[92:574, 47:1059, 1] - a[92:574, 47:1059, 2], 0, None)
    gold[gold < 40] = 0
    weight = gold.sum(0)
    return np.where(weight > 60, (gold * np.arange(92, 574)[:, None]).sum(0) / np.maximum(weight, 1), np.nan)


# ------------------------------------------------------------------ the project
LIB = """
local names = {"JS:Spectral Temper","VST3:Spectral Temper (Babinci)","CLAP:Spectral Temper (Babinci)"}
local function track(k) return reaper.GetTrack(0, k) end   -- 0 is the raw reference, 1-3 carry the plug-in
local function range(i) local _, lo, hi = reaper.TrackFX_GetParam(track(1), 0, i) return lo, hi end
-- REAPER bends a JSFX slider's normalized scale around its default, so the JSFX gets and gives plain values.
local function put(k, i, v) local lo, hi = range(i)
  if k == 1 then reaper.TrackFX_SetParam(track(k), 0, i, v) else reaper.TrackFX_SetParamNormalized(track(k), 0, i, (v - lo) / (hi - lo)) end end
local function all(i, v) for k = 1, 3 do put(k, i, v) end end
local function read(i) local o = {(reaper.TrackFX_GetParam(track(1), 0, i))} local lo, hi = range(i) for k = 2, 3 do o[k] = lo + (hi - lo) * reaper.TrackFX_GetParamNormalized(track(k), 0, i) end return o end
"""

# 0-based parameters: a busy but ordinary project with every kind of point.
BUSY = {0: 80, 1: -3, 2: 20, 6: 70, 13: 24, 16: 0, 17: 1, 151: 1, 185: 0, 152: 0,
        23: 1, 24: 180, 25: -18, 26: 2, 186: 1, 27: 1, 28: 3000, 29: -24, 30: 8, 187: 3,
        31: 1, 32: 7400, 33: -24, 34: 1, 188: 6, 219: 1.5}


class Gate:
    def __init__(self, rig, effect):
        self.r, self.effect = rig, Path(effect).read_text()
        self.pictures = rig.work / "pictures"
        self.pictures.mkdir()
        self.project = rig.work / "gate.rpp"
        material(rig.work / "material.wav")

    def lua(self, code, timeout=60):
        return self.r.lua(LIB + code, timeout)

    def put(self, values):
        self.lua("".join(f"all({i},{v}) " for i, v in values.items()))
        time.sleep(0.15)

    def values(self):
        return np.array(self.lua("local o={} for i=0,249 do o[i+1]=read(i) end return o"))

    def build(self):
        loaded = self.lua(f"""reaper.Main_OnCommand(40023, 0)
        reaper.GetSetProjectInfo(0, "PROJECT_SRATE", 48000, true) reaper.GetSetProjectInfo(0, "PROJECT_SRATE_USE", 1, true)
        local o = {{}}
        for k = 0, 3 do reaper.InsertTrackAtIndex(k, true) local t = reaper.GetTrack(0, k)
          reaper.GetSetMediaTrackInfo_String(t, "P_NAME", k == 0 and "raw" or names[k]:match("^%w+"), true)
          reaper.SetOnlyTrackSelected(t) reaper.SetEditCurPos(0, false, false) reaper.InsertMedia("{self.r.work}/material.wav", 0)
          if k > 0 then o[k] = {{reaper.TrackFX_AddByName(t, names[k], false, -1), reaper.TrackFX_GetNumParams(t, 0)}} end end
        reaper.SetEditCurPos(0, false, false) return o""", 90)
        ok = all(fx == 0 and n >= 250 for fx, n in loaded)
        check("all three formats load", ok, f"parameters {[n for _, n in loaded]}")
        if not ok:
            raise Dead("a format did not load")
        self.save()

    def save(self):
        self.lua(f'reaper.Main_SaveProjectEx(0, "{self.project}", 0)')

    def reopen(self):
        self.lua(f'reaper.Main_openProject("noprompt:{self.project}")', 90)
        time.sleep(0.5)

    def play(self, at=0.0):
        self.lua(f"reaper.SetEditCurPos({at}, false, true) reaper.OnPlayButton()")

    def until(self, position, timeout=30):
        t = time.monotonic()
        while (p := self.lua("return reaper.GetPlayPosition()")) < position:
            if time.monotonic() - t > timeout:
                raise Dead(f"playback stuck at {p}")
            time.sleep(0.03)

    def stop(self):
        self.lua("reaper.OnStopButton()")
        time.sleep(0.15)

    # -------------------------------------------------------------- windows
    def editors(self, on=True):
        self.lua(f"for k = 1, 3 do reaper.TrackFX_Show(track(k), 0, {3 if on else 2}) end")
        if not on:
            time.sleep(0.3)
            return
        self.ids = [self.r.window(f"^{f}: Spectral Temper") for f in FORMATS]
        for i, at in zip(self.ids, ((0, 0), (1140, 0), (0, 745))):
            self.r.xdo("windowmove", i, *at)
        self.r.xdo("mousemove", 2500, 1450)
        time.sleep(0.5)

    def shots(self):
        pictures = [self.r.shot(i)[-H:, :W].astype(int) for i in self.ids]
        for a in pictures:
            a[574:576, 47:1060] = 0   # the resting analyzer line may round to either pixel row
        return pictures

    def moving(self):
        """While sound plays: one picture of each editor, the average of twelve, and how much each plot moves.

        Every editor draws at its own moment, so single pictures show different sound. The averages agree, and all
        that stands still counts in full. The sound loops, so a slow computer never photographs the silence after it."""
        self.lua("reaper.GetSet_LoopTimeRange(true, true, 0.5, 2.0, false) reaper.GetSetRepeat(1)")
        pictures = [self.shots() for _ in range(12)]
        self.lua("reaper.GetSetRepeat(0) reaper.GetSet_LoopTimeRange(true, true, 0, 0, false)")
        motion = [float(np.std([p[k][92:574, 47:1059].mean(2) for p in pictures], 0).mean()) for k in range(3)]
        return pictures[0], [np.mean([p[k] for p in pictures], 0) for k in range(3)], motion

    def keep(self, name, **pictures):
        for k, a in pictures.items():
            Image.fromarray(a.astype(np.uint8)).save(self.pictures / f"{name}-{k}.png")

    # -------------------------------------------------------------- checks
    def names(self):
        """Every parameter and every choice reads the same in all formats and as written in the JSFX."""
        declared = {int(n) - 1: (choices.split(",") if choices else None, title.lstrip("-")) for n, choices, title in
                    re.findall(r"^slider(\d+):[^<\n]*<[^>{]*(?:\{([^}]*)\})?>(.*)$", self.effect, re.M)}
        shown = self.lua("local o={} for k=1,3 do o[k]={} for i=0,249 do local _,n=reaper.TrackFX_GetParamName(track(k),0,i) o[k][i+1]=n end end return o")
        wrong = [f"{FORMATS[k]} {i + 1} \"{shown[k][i]}\" instead of \"{declared[i][1]}\"" for k in range(3) for i in range(250) if shown[k][i] != declared[i][1]]
        extra = self.lua("local o={} for k=2,3 do o[k-1]={} for i=250,346 do local _,n=reaper.TrackFX_GetParamName(track(k),0,i) o[k-1][i-249]=n end end return o")
        for idx, k in enumerate((1, 2)):
            for at, want_n in [(p, f"P{p + 1:02d} Max cut dB") for p in range(32)] + [(p + 33, f"P{p + 1:02d} Edge %") for p in range(32)] + [(p + 65, f"P{p + 1:02d} Threshold below -36 dB") for p in range(32)]:
                if extra[idx][at] != want_n:
                    wrong.append(f"{FORMATS[k]} {251 + at} \"{extra[idx][at]}\" instead of \"{want_n}\"")
        ft_names = self.lua("local o={} local idx={250,282,282} for k=1,3 do local _,n=reaper.TrackFX_GetParamName(track(k),0,idx[k]) o[k]=n end return o")
        for k in range(3):
            if ft_names[k] != declared[250][1]:
                wrong.append(f"{FORMATS[k]} filter type \"{ft_names[k]}\" instead of \"{declared[250][1]}\"")
        check("parameter names", not wrong and len(declared) == 251, f"{len(declared)} JSFX + 32 native point Max cut + 32 Edge + 32 lower Threshold; wrong: {wrong[:3] or 'none'}")
        shared_declared = {i: v for i, v in declared.items() if i < 250}
        wrong, seen, most = [], 0, max(len(c) for c, _ in declared.values() if c)
        before = self.values()
        for step in range(most):
            want = {i: step % len(c) for i, (c, _) in shared_declared.items() if c}
            self.put(want)
            text = self.lua("local o={} for _,i in ipairs({" + ",".join(map(str, want)) + "}) do local e={} for k=1,3 do local _,s=reaper.TrackFX_GetFormattedParamValue(track(k),0,i,'') e[k]=s end o[#o+1]=e end return o")
            for (i, v), row in zip(want.items(), text):
                for k in range(3):
                    seen += 1
                    if row[k] != shared_declared[i][0][v]:
                        wrong.append(f"{FORMATS[k]} {shared_declared[i][1]} shows \"{row[k]}\" instead of \"{shared_declared[i][0][v]}\"")
        ft_choices = declared[250][0]
        ft_before = self.lua("local o={} local idx={250,282,282} for k=1,3 do o[k]=reaper.TrackFX_GetParamNormalized(track(k),0,idx[k]) end return o")
        for v, label in enumerate(ft_choices):
            norm = v / (len(ft_choices) - 1)
            self.lua(f"local idx={{250,282,282}} for k=1,3 do reaper.TrackFX_SetParamNormalized(track(k),0,idx[k],{norm}) end")
            time.sleep(0.15)
            row = self.lua("local o={} local idx={250,282,282} for k=1,3 do local _,s=reaper.TrackFX_GetFormattedParamValue(track(k),0,idx[k],'') o[k]=s end return o")
            for k in range(3):
                seen += 1
                if row[k] != label:
                    wrong.append(f"{FORMATS[k]} {declared[250][1]} shows \"{row[k]}\" instead of \"{label}\"")
        self.lua(f"local idx={{250,282,282}} local b={{{ft_before[0]},{ft_before[1]},{ft_before[2]}}} for k=1,3 do reaper.TrackFX_SetParamNormalized(track(k),0,idx[k],b[k]) end")
        self.put({i: float(before[i][0]) for i, (c, _) in shared_declared.items() if c})
        check("choice names in lanes", not wrong, f"{seen} texts read; wrong: {wrong[:3] or 'none'}")

    def display(self):
        """After any life, each editor looks like the editor of a project opened a moment ago."""
        self.put(BUSY)
        self.save()
        self.editors()
        idle = self.shots()
        blank = [len(np.unique(a.reshape(-1, 3), axis=0)) for a in idle]
        check("editors draw", min(blank) > 200, f"distinct colours {blank}")
        lives = (("after playing", self.plain_life), ("after a full session", self.full_life))
        for title, life in lives:
            life()
            self.play()
            self.until(1.5)
            moving, average, motion = self.moving()
            self.until(9.5)
            old = self.shots()
            self.stop()
            self.editors(False)
            self.reopen()
            self.play()
            self.until(1.0)
            self.editors()
            self.until(1.5)
            moving_new = self.shots()
            self.until(9.5)
            new = self.shots()
            self.stop()
            for k, f in enumerate(FORMATS):
                bad = int((old[k] != new[k]).any(2).sum())
                if not check(f"{f} picture {title}", bad == 0, f"{bad} of {W * H} pixels differ from a project opened a moment ago"):
                    self.keep(f"{f}-{title}", old=old[k], new=new[k])
                # While sound plays only the plot and the reduction readout may move.
                still = np.ones((H, W), bool)
                still[78:600, 40:] = False
                still[50:80, 990:] = False
                bad = int(((moving[k] != moving_new[k]).any(2) & still).sum())
                if not check(f"{f} controls during playback {title}", bad == 0, f"{bad} pixels differ outside the plot"):
                    self.keep(f"{f}-{title}-playing", old=moving[k], new=moving_new[k])
            check(f"the editors show moving sound {title}", min(motion) > 1, "brightness moves by " + ", ".join(f"{f} {m:.2f}" for f, m in zip(FORMATS, motion)) + " of 255")
            for k in (1, 2):
                self.alike(f"{FORMATS[k]} looks like the JSFX {title}", new[k], new[0])
                self.alike(f"{FORMATS[k]} looks like the JSFX during playback {title}", average[k], average[0])
                share, x, y = least_detail(average[k], average[0])
                off = np.abs(gold_line(average[k]) - gold_line(average[0]))
                seen = int((~np.isnan(off)).sum())
                wrong = int((off > 1).sum())
                if not (check(f"{FORMATS[k]} has every label and control during playback {title}", share > .4, f"at least {share:.2f} of the detail of the other format, at {x},{y}")
                        & check(f"{FORMATS[k]} draws the trigger line where the JSFX does {title}", seen > 900 and wrong <= 20, f"{wrong} of {seen} columns are more than 1 pixel off, at most {np.nanmax(off, initial=0):.1f}")):
                    self.keep(f"{FORMATS[k]}-average-{title}".replace(" ", "-"), native=average[k], jsfx=average[0])

    def alike(self, name, a, b):
        """Two renderers draw the same layout. Their fonts differ a little: measured 45 at most and 0.9 on average."""
        mask = np.ones(a.shape[:2], bool)
        mask[:48, 30:228] = False       # the title, see known.txt
        d = np.abs(box((a * mask[:, :, None]).mean(2), 16, 16) - box((b * mask[:, :, None]).mean(2), 16, 16))
        y, x = np.unravel_index(d.argmax(), d.shape)
        if not check(name, d.max() < 60 and d.mean() < 1.5, f"largest local difference {d.max():.1f} of 255 at {x},{y}, mean {d.mean():.2f}"):
            self.keep(name.replace(" ", "-"), native=a, jsfx=b)

    def plain_life(self):
        for _ in range(2):
            self.play()
            self.until(0.8)
            self.stop()

    def full_life(self):
        """An evening of work, squeezed: transport, looping, settings, windows, bypass, sample rate, undo, freeze."""
        self.play()
        self.until(0.4)
        for v in ({17: 0}, {17: 2}, {151: 0}, {151: 1, 17: 1}, {185: 20}, {185: 0}, {24: 400}, {24: 180}):
            self.put(v)
            time.sleep(0.15)
        self.lua("reaper.SetEditCurPos(1.1, false, true)")
        time.sleep(0.2)
        self.lua("reaper.GetSet_LoopTimeRange(true, true, 0.5, 0.9, false) reaper.GetSetRepeat(1)")
        time.sleep(1.2)
        self.lua("reaper.GetSetRepeat(0) reaper.GetSet_LoopTimeRange(true, true, 0, 0, false)")
        self.editors(False)
        time.sleep(0.2)
        self.editors()
        for on in ("false", "true"):
            self.lua(f"for k = 1, 3 do reaper.TrackFX_SetEnabled(track(k), 0, {on}) end")
            time.sleep(0.2)
        self.stop()
        for rate in (96000, 44100, 48000):
            self.lua(f'reaper.GetSetProjectInfo(0, "PROJECT_SRATE", {rate}, true) reaper.UpdateArrange()')
            self.play()
            time.sleep(0.4)
            self.stop()
        self.lua("for k = 1, 3 do reaper.TrackFX_SetOffline(track(k), 0, true) end")
        time.sleep(0.2)
        self.lua("for k = 1, 3 do reaper.TrackFX_SetOffline(track(k), 0, false) end")
        time.sleep(0.5)
        self.editors()

    def mouse(self):
        """The same drag, wheel and click change the same parameter by the same amount in every editor."""
        self.reopen()
        self.editors()
        before = self.values()
        steps = []
        for i in self.ids:
            geometry = self.r.xdo("getwindowgeometry", "--shell", i)
            g = dict(p.split("=") for p in geometry)
            ox, oy = int(g["X"]), int(g["Y"]) + int(g["HEIGHT"]) - H
            x, y = ox + 70, oy + H - 45   # the Depth card
            self.r.xdo("mousemove", x, y)
            time.sleep(0.15)
            self.r.xdo("mousedown", 1)
            time.sleep(0.15)
            for k in range(1, 7):
                self.r.xdo("mousemove", x - 5 * k, y)
                time.sleep(0.07)
            self.r.xdo("mouseup", 1)
            time.sleep(0.2)
            self.r.xdo("mousemove", ox + 600, y)   # the Sharpness card
            time.sleep(0.15)
            for _ in range(3):
                self.r.xdo("click", 4)
                time.sleep(0.12)
            time.sleep(0.5)
            steps.append(1)
        self.r.xdo("mousemove", 2500, 1450)
        time.sleep(0.3)
        after = self.values()
        moved = [sorted(np.flatnonzero(np.abs(after[:, k] - before[:, k]) > 1e-3).tolist()) for k in range(3)]
        same = all(np.allclose(after[m, 0], after[m, k], atol=2e-3) for k, m in enumerate(moved) if m)
        check("mouse does the same in every format", moved[0] == moved[1] == moved[2] == [0, 7] and same,
              f"parameters moved {moved}, Depth {after[0].round(2).tolist()}, Sharpness {after[7].round(2).tolist()}")

    def clicks(self):
        """Every click counts once, with a hand that keeps still. Up to 1.6.4 the plug-ins on Linux could keep a click until the mouse moved."""
        self.reopen()
        self.editors()
        for k, wid in enumerate(self.ids):
            g = dict(p.split("=") for p in self.r.xdo("getwindowgeometry", "--shell", wid))
            ox, oy = int(g["X"]), int(g["Y"]) + int(g["HEIGHT"]) - H

            def value(i):
                return float(self.lua(f"return read({i})")[k])

            def press(hold=0.05):
                self.r.xdo("mousedown", 1)
                time.sleep(hold)
                self.r.xdo("mouseup", 1)

            def count(name, x, y, state, clicks):
                """Click this many times in one place without moving the mouse: each must change the state exactly once."""
                self.r.xdo("mousemove", ox + x, oy + y)
                time.sleep(0.4)
                was, late = state(), []
                for n in range(1, clicks + 1):
                    press()
                    start = time.monotonic()
                    while state() != (was + n) % 2 and time.monotonic() - start < 0.8:
                        time.sleep(0.02)
                    time.sleep(0.07)
                    if state() != (was + n) % 2:
                        late.append(n)
                        self.r.xdo("mousemove_relative", 1, 0, "mousemove_relative", "--", -1, 0)
                        time.sleep(0.3)
                        if state() != (was + n) % 2:
                            late.append("lost or counted twice")
                            break
                check(f"{FORMATS[k]} takes every click on {name}", not late, f"{clicks} clicks without moving the mouse, waited for a move or wrong: {late or 'none'}")

            self.r.xdo("windowraise", wid)
            self.put({0: 80, 152: 0})
            count("Delta", 858, 20, lambda: round(value(152)), 20)
            if k:   # the Updates window is drawn by JUCE, and its switch waits for the button to come up
                settings = self.r.home / ".config/Spectral Temper/updates.json"
                self.r.xdo("mousemove", ox + 1067, oy + 20)
                time.sleep(0.2)
                press()
                time.sleep(0.8)
                count("Check when the plugin opens", 648, 224, lambda: int(settings.exists() and '"checkOnOpen": true' in settings.read_text()), 120)
                self.r.xdo("mousemove", ox + 1082, oy + 72)   # its x
                time.sleep(0.2)
                press()
                time.sleep(0.4)

            self.r.xdo("mousemove", ox + 60, oy + 612)   # the Depth card
            time.sleep(0.6)
            press(0.08)   # as long as a finger, the script window looks at the mouse about 30 times a second
            time.sleep(0.09)
            press(0.08)
            time.sleep(0.6)
            depth = value(0)
            self.r.xdo("key", "Escape")
            check(f"{FORMATS[k]} double-click", abs(depth - 50) < 0.1, f"Depth 80 back to {depth:.1f}, wanted 50")

        # Mouse events still wait when the windows close.
        for n in range(8):
            for wid in self.ids[1:]:
                g = dict(p.split("=") for p in self.r.xdo("getwindowgeometry", "--shell", wid))
                x, y = int(g["X"]) + 858, int(g["Y"]) + int(g["HEIGHT"]) - H + 20
                self.r.xdo("mousemove", x, y, "click", 1, "mousemove", x + 3, y, "mousedown", 1, "mousemove", x + 9, y + 2, "mouseup", 1)
            self.lua("for k = 1, 3 do reaper.TrackFX_Show(track(k), 0, 2) end")
            self.editors()
        check("closing the windows with mouse events waiting", len(self.values()) == 250, "8 times, REAPER goes on")

    def menus(self):
        """Opening a native popup menu closes any open help card and draws 100% opaque with zero white corners."""
        self.reopen()
        self.editors()
        for k in (1, 2):
            wid = self.ids[k]
            geometry = self.r.xdo("getwindowgeometry", "--shell", wid)
            g = dict(p.split("=") for p in geometry)
            ox, oy = int(g["X"]), int(g["Y"]) + int(g["HEIGHT"]) - H
            # Open ? help and hover Efficient|Live so the help card opens directly below the View menu
            self.r.xdo("mousemove", ox + 1098, oy + 22)
            time.sleep(0.1)
            self.r.xdo("click", 1)
            time.sleep(0.15)
            self.r.xdo("mousemove", ox + 290, oy + 22)
            # The help card is c_raised (32,38,48) around x=100..480, y=100..220. Look right of the menu that will open.
            # A busy computer can draw it late, so wait for it. A card that never opens still fails below.
            start = time.monotonic()
            while True:
                time.sleep(0.25)
                before = self.r.shot(wid)[-H:, :W].astype(int)
                help_roi = before[105:205, 290:425]
                help_pixels = int((np.abs(help_roi - np.array([32, 38, 48])).max(2) <= 2).sum())
                seen = time.monotonic() - start
                if help_pixels > 4000 or seen > 3:
                    break
            # Click View (first button in the header) to open its menu
            self.r.xdo("mousemove", ox + 188, oy + 22)
            time.sleep(0.1)
            self.r.xdo("click", 1)
            # The menu and the closing card can also be drawn late. Both have the same limit.
            start = time.monotonic()
            while True:
                time.sleep(0.25)
                with_menu = self.r.shot(wid)[-H:, :W].astype(int)
                # 1) Help card must be gone beside the menu
                left_after = with_menu[105:205, 290:425]
                help_left = int((np.abs(left_after - np.array([32, 38, 48])).max(2) <= 2).sum())
                # 2) Menu surface must be 100% opaque kSurface (23,27,34) inside x=165..273, y=45..275
                menu_roi = with_menu[45:275, 165:273]
                opaque_count = int((np.abs(menu_roi - np.array([23, 27, 34])).max(2) <= 1).sum())
                changed = time.monotonic() - start
                if (help_left == 0 and opaque_count > 10000) or changed > 3:
                    break
            # 3) Zero white corner artefacts (MenuWindow::paint fillAll(white)) around the menu
            white_corners = int((menu_roi.min(2) > 240).sum())
            # Dismiss menu
            self.r.xdo("key", "Escape")
            time.sleep(0.2)
            ok = help_pixels > 4000 and help_left == 0 and opaque_count > 10000 and white_corners == 0
            if not check(f"{FORMATS[k]} opaque menu closes help card", ok,
                         f"help card seen after {seen:.2f} s, before={help_pixels} after={help_left}, menu seen after {changed:.2f} s, opaque menu px={opaque_count}, white corners={white_corners}"):
                self.keep(f"{FORMATS[k]}-menu-overlap", before=before, with_menu=with_menu)

    def listed(self, mark, since, limit=5.0):
        """Seconds from the release until REAPER lists the edit after MARK, or None when it never does.
        An undo before that goes one step too far, in all three formats and on a quiet computer too."""
        while self.lua("return tostring(reaper.Undo_CanUndo2(0))") == mark:
            if time.monotonic() - since > limit:
                return None
            time.sleep(0.03)
        return time.monotonic() - since

    def listen_drag(self):
        """Quasi-mode headphones E2E: click->on/off, hold->momentary, press-drag-release->off+freq moved, latched+drag->stays on, 1 undo."""
        self.reopen()
        self.editors()

        def mint_border(img):
            # Active Listen draws c_listen (108, 217, 190) around the plot frame (top edge y=92 at 1120x680)
            edge = img[91:95, 100:900]
            return int(((edge[:, :, 1] > 140) & (edge[:, :, 2] > 130) & ((edge[:, :, 1] - edge[:, :, 0]) > 60)).sum())

        def short_click(cx, cy):
            # 80 ms hold reliably spans 2-3 frames of 30 Hz @gfx while staying well under the 400 ms long-hold threshold.
            self.r.xdo("mousemove", cx, cy)
            time.sleep(0.08)
            self.r.xdo("mousedown", 1)
            time.sleep(0.08)
            self.r.xdo("mouseup", 1)
            time.sleep(0.22)

        # Exact 1120x680 plot geometry: left=47, width=1011, top=92, height=483
        px = round(47 + 1011 * np.log(1000.0 / 20.0) / np.log(1000.0))
        py = round(92 + 10 + (483 - 20) * (32.0 - 12.0) / 62.0)
        lcx, lcy = px, py + 24  # headphones pill center directly under selected point disc
        dx_oct = round(1011 * np.log(2.0) / np.log(1000.0))  # 101 px == 1 octave

        for k, wid in enumerate(self.ids):
            # Clean single-point state at 1000 Hz, -10 dB over +22 dB (+12 dB total) with a clean REAPER undo baseline
            self.put({1: 22, 22: 0, 152: 0, 23: 1, 24: 1000.0, 25: -10.0, 26: 1.5, 186: 0, 27: 0, 31: 0})
            # Undo must stop at this state. REAPER can leave a marker out of its list, so ask before going on.
            for n in range(5):
                mark = f"{FORMATS[k]} listen_drag_base {n}"
                self.lua(f"reaper.GetSetMediaTrackInfo_String(track(0),'P_NAME','{mark}',true) reaper.Undo_OnStateChangeEx2(0,'{mark}',-1,-1)")
                time.sleep(0.6)
                if self.lua("return tostring(reaper.Undo_CanUndo2(0))") == mark:
                    break
            else:
                raise RuntimeError("REAPER did not list the undo marker")
            geometry = self.r.xdo("getwindowgeometry", "--shell", wid)
            g = dict(p.split("=") for p in geometry)
            ox, oy = int(g["X"]), int(g["Y"]) + int(g["HEIGHT"]) - H
            # Select point 1 so headphones icon appears below it
            short_click(ox + px, oy + py)
            before_img = self.r.shot(wid)[-H:, :W].astype(int)
            mint_before = mint_border(before_img)
            # 1. Short click -> latches Listen ON; second short click -> unlatches Listen OFF
            short_click(ox + lcx, oy + lcy)
            mint_click_on = mint_border(self.r.shot(wid)[-H:, :W].astype(int))
            short_click(ox + lcx, oy + lcy)
            mint_click_off = mint_border(self.r.shot(wid)[-H:, :W].astype(int))
            # 1b. Long hold (>400 ms) without moving -> momentary Listen (ON while held, OFF on release)
            self.r.xdo("mousemove", ox + lcx, oy + lcy)
            time.sleep(0.08)
            self.r.xdo("mousedown", 1)
            time.sleep(0.50)
            mint_hold_mid = mint_border(self.r.shot(wid)[-H:, :W].astype(int))
            self.r.xdo("mouseup", 1)
            time.sleep(0.22)
            mint_hold_rel = mint_border(self.r.shot(wid)[-H:, :W].astype(int))
            # 2. Press on unlatched headphones, drag 1 octave right (+12 px vertical), release:
            #    momentary Listen turns OFF automatically on release, freq moved ~2000 Hz, thresh steady, 1 undo restores
            time.sleep(0.4)
            self.r.xdo("mousemove", ox + lcx, oy + lcy)
            time.sleep(0.10)
            self.r.xdo("mousedown", 1)
            time.sleep(0.15)
            for s in range(1, 11):
                self.r.xdo("mousemove", ox + lcx + round(dx_oct * s / 10), oy + lcy + round(12 * s / 10))
                time.sleep(0.04)
            mint_mid_drag = mint_border(self.r.shot(wid)[-H:, :W].astype(int))
            self.r.xdo("mouseup", 1)
            released = time.monotonic()
            time.sleep(0.6)
            self.r.xdo("mousemove", 2500, 1450)
            time.sleep(0.15)
            f_mom = float(self.lua("return read(24)")[k])
            g_mom = float(self.lua("return read(25)")[k])
            mom_img = self.r.shot(wid)[-H:, :W].astype(int)
            mint_mom_rel = mint_border(mom_img)
            listed = [self.listed(mark, released)]
            self.lua("reaper.Undo_DoUndo2(0)")
            time.sleep(0.5)
            f_mom_undo = float(self.lua("return read(24)")[k])
            # 3. Latch Listen ON with short click, then drag 1 octave -> freq moved, Listen STAYS ON, 1 undo restores
            short_click(ox + lcx, oy + lcy)
            time.sleep(0.4)
            self.r.xdo("mousedown", 1)
            time.sleep(0.15)
            for s in range(1, 11):
                self.r.xdo("mousemove", ox + lcx + round(dx_oct * s / 10), oy + lcy)
                time.sleep(0.04)
            self.r.xdo("mouseup", 1)
            released = time.monotonic()
            time.sleep(0.6)
            f_lat = float(self.lua("return read(24)")[k])
            lat_img = self.r.shot(wid)[-H:, :W].astype(int)
            mint_lat_rel = mint_border(lat_img)
            listed.append(self.listed(mark, released))
            self.lua("reaper.Undo_DoUndo2(0)")
            time.sleep(0.5)
            f_lat_undo = float(self.lua("return read(24)")[k])
            # 4. Drag point body while latched keeps Listen ON, then clicking empty graph clears Listen
            self.r.xdo("mousemove", ox + px, oy + py)
            time.sleep(0.10)
            self.r.xdo("mousedown", 1)
            time.sleep(0.12)
            for s in range(1, 5):
                self.r.xdo("mousemove", ox + px + 10 * s, oy + py)
                time.sleep(0.04)
            self.r.xdo("mouseup", 1)
            time.sleep(0.25)
            mint_body = mint_border(self.r.shot(wid)[-H:, :W].astype(int))
            short_click(ox + 80, oy + 540)
            mint_empty = mint_border(self.r.shot(wid)[-H:, :W].astype(int))
            ok = (None not in listed and mint_before == 0 and mint_click_on > 500 and mint_click_off == 0
                  and mint_hold_mid > 500 and mint_hold_rel == 0
                  and mint_mid_drag > 500 and mint_mom_rel == 0
                  and 1880.0 <= f_mom <= 2120.0 and abs(g_mom - (-10.0)) < 0.05 and abs(f_mom_undo - 1000.0) < 1.0
                  and 1880.0 <= f_lat <= 2120.0 and mint_lat_rel > 500 and abs(f_lat_undo - 1000.0) < 1.0
                  and mint_body > 500 and mint_empty == 0)
            if not check(f"{FORMATS[k]} headphones quasi-mode click/hold/momentary/latched/undo", ok,
                         f"click={mint_click_on}/{mint_click_off} hold={mint_hold_mid}/{mint_hold_rel} "
                         f"mom={f_mom:.0f}Hz(mid={mint_mid_drag},rel={mint_mom_rel},undo={f_mom_undo:.0f}) "
                         f"lat={f_lat:.0f}Hz(rel={mint_lat_rel},undo={f_lat_undo:.0f}) body={mint_body} empty={mint_empty} "
                         f"undo step listed after {' and '.join('more than 5' if s is None else f'{s:.2f}' for s in listed)} s"):
                self.keep(f"{FORMATS[k]}-listen-drag", before=before_img, mom=mom_img, lat=lat_img)

    def one_undo(self):
        """A slow turn of the wheel and a drag with a rest in it are one step each in REAPER's undo list."""
        self.reopen()
        self.editors()
        px = round(47 + 1011 * np.log(1000.0 / 20.0) / np.log(1000.0))
        py = round(92 + 10 + (483 - 20) * (32.0 - 12.0) / 62.0)
        for k, wid in enumerate(self.ids):
            for playing in (False, True):
                self.put({1: 22, 22: 0, 152: 0, 23: 1, 24: 1000.0, 25: -10.0, 26: 1.5, 186: 0, 27: 0, 31: 0})
                if playing:
                    self.play()
                g = dict(p.split("=") for p in self.r.xdo("getwindowgeometry", "--shell", wid))
                x, y = int(g["X"]) + px, int(g["Y"]) + int(g["HEIGHT"]) - H + py
                self.r.xdo("mousemove", x, y)
                time.sleep(0.2)
                self.r.xdo("click", 1)
                time.sleep(1.2)

                def steps(name, action, slider):
                    before = float(self.lua(f"return read({slider})")[k])
                    mark = f"{FORMATS[k]} {name} {playing}"
                    # REAPER lists a marker only when something changed with it.
                    self.lua(f"reaper.GetSetMediaTrackInfo_String(track(0),'P_NAME','{mark}',true) reaper.Undo_OnStateChangeEx2(0,'{mark}',-1,-1)")
                    action()
                    released = time.monotonic()
                    time.sleep(1.5)
                    self.listed(mark, released)   # a step that never comes gives 0 steps below
                    moved = float(self.lua(f"return read({slider})")[k])
                    n = 0
                    while n < 9 and self.lua("return tostring(reaper.Undo_CanUndo2(0))") != mark:
                        self.lua("reaper.Undo_DoUndo2(0)")
                        n += 1
                        time.sleep(0.15)
                    after = float(self.lua(f"return read({slider})")[k])
                    check(f"{FORMATS[k]} undo {name} {'playing' if playing else 'stopped'}", n == 1 and moved != before and abs(after - before) < 1e-3 * abs(before),
                          f"{n} steps, {before:.3f} to {moved:.3f}, back to {after:.3f}")

                def wheel():
                    for gap in (0.05, 0.12, 0.28, 0.08, 0.25, 0.05, 0.28, 0.15, 0.28, 0.05):   # the uneven pace of a finger
                        self.r.xdo("click", 4)
                        time.sleep(gap)

                def drag():
                    self.r.xdo("mousedown", 1)
                    for s in range(1, 13):
                        self.r.xdo("mousemove", x + 6 * s, y)
                        time.sleep(0.9 if s in (4, 8) else 0.04)
                    self.r.xdo("mouseup", 1)

                steps("slow wheel", wheel, 26)
                steps("drag with rests", drag, 24)
                if playing:
                    self.stop()

    def early_undo(self):
        """An undo 150 ms after a drag, before REAPER's own listing, takes back that drag and nothing else."""
        self.reopen()
        self.editors()
        px = round(47 + 1011 * np.log(500.0 / 20.0) / np.log(1000.0))
        py = round(92 + 10 + (483 - 20) * (32.0 - 12.0) / 62.0)
        octave = round(1011 * np.log(2.0) / np.log(1000.0))
        for k, wid in enumerate(self.ids):
            g = dict(p.split("=") for p in self.r.xdo("getwindowgeometry", "--shell", wid))
            x, y = int(g["X"]) + px, int(g["Y"]) + int(g["HEIGHT"]) - H + py
            # The script has no way to list a step, so it can only repair an undo that also took its own step before.
            for playing, elsewhere in ((False, False), (True, False)) + (() if k == 0 else ((False, True),)):
                self.put({1: 22, 22: 0, 152: 0, 23: 1, 24: 500.0, 25: -10.0, 26: 1.5, 186: 0, 27: 0, 31: 0})
                time.sleep(0.8)
                if playing:
                    self.play()
                seen = [float(self.lua("return read(24)")[k])]
                for n in range(2):
                    mark = f"{FORMATS[k]} early {playing} {elsewhere} {n}"
                    if n == 0 or elsewhere:
                        self.lua(f"reaper.GetSetMediaTrackInfo_String(track(0),'P_NAME','{mark}',true) reaper.Undo_OnStateChangeEx2(0,'{mark}',-1,-1)")
                    self.r.xdo("mousemove", x + n * octave, y)
                    time.sleep(0.2)
                    self.r.xdo("mousedown", 1)
                    time.sleep(0.06)
                    for s in range(1, 9):
                        self.r.xdo("mousemove", x + n * octave + round(octave * s / 8), y)
                        time.sleep(0.03)
                    self.r.xdo("mouseup", 1)
                    if n == 0:
                        self.listed(mark, time.monotonic())
                        time.sleep(1.0)
                    else:
                        time.sleep(0.15)
                    seen.append(float(self.lua("return read(24)")[k]))
                back = []
                for wait in (1.5, 0.8):
                    self.lua("reaper.Main_OnCommand(40029,0)")
                    time.sleep(wait)
                    back.append(float(self.lua("return read(24)")[k]))
                if playing:
                    self.stop()
                ok = seen[0] < 510 < 900 < seen[1] < 1100 < 1800 < seen[2] and abs(back[0] - seen[1]) < 1 and abs(back[1] - seen[elsewhere]) < 1
                check(f"{FORMATS[k]} early undo {'playing' if playing else 'stopped'}{' after a step elsewhere' if elsewhere else ''}", ok,
                      f"dragged {seen[0]:.0f} to {seen[1]:.0f} to {seen[2]:.0f} Hz, one undo {back[0]:.0f}, the next {back[1]:.0f}")

    def undo_places(self):
        """An early undo right after a wheel turn, with the plug-in on a take, and with it in a background project tab."""
        start = {1: 22, 22: 0, 152: 0, 23: 1, 24: 1000.0, 25: -10.0, 26: 1.5, 186: 0, 27: 0, 31: 0}

        def point(wid):
            g = dict(p.split("=") for p in self.r.xdo("getwindowgeometry", "--shell", wid))
            return (int(g["X"]) + round(47 + 1011 * np.log(1000.0 / 20.0) / np.log(1000.0)),
                    int(g["Y"]) + int(g["HEIGHT"]) - H + round(92 + 10 + (483 - 20) * (32.0 - 12.0) / 62.0))

        def drag(wid):
            x, y = point(wid)
            self.r.xdo("mousemove", x, y)
            time.sleep(0.2)
            self.r.xdo("mousedown", 1)
            time.sleep(0.06)
            for s in range(1, 9):
                self.r.xdo("mousemove", x + round(101 * s / 8), y)
                time.sleep(0.03)
            self.r.xdo("mouseup", 1)

        def wheel(wid=None):
            if wid:
                self.r.xdo("mousemove", *point(wid))
                time.sleep(0.2)
            for gap in (0.05, 0.12, 0.28, 0.08, 0):
                self.r.xdo("click", 4)
                time.sleep(gap)

        def mark(name, project="0"):
            self.lua(f"reaper.GetSetMediaTrackInfo_String(reaper.GetTrack({project},0),'P_NAME','{name}',true) reaper.Undo_OnStateChangeEx2({project},'{name}',-1,-1)")
            time.sleep(0.5)

        def trial(title, action, wait, read, name, project="0"):
            """One edit, one undo WAIT seconds later. Frequency and Q must be back, and the marker before the edit must still be there."""
            mark(name, project)
            f0, q0 = read()
            action()
            time.sleep(wait)
            f1, q1 = read()
            self.lua(f"reaper.Undo_DoUndo2({project})")
            time.sleep(1.2)
            f2, q2 = read()
            kept = self.lua(f"local _, s = reaper.GetTrackName(reaper.GetTrack({project},0)) return s") == name
            check(title, (f1 > 1.8 * f0 or q1 > 1.2 * q0) and abs(f2 - f0) < 1 and abs(q2 - q0) < 0.01 and kept,
                  f"{f0:.0f} Hz Q {q0:.2f} to {f1:.0f} Hz Q {q1:.2f}, one undo {f2:.0f} Hz Q {q2:.2f}, the step before {'kept' if kept else 'LOST'}")

        self.reopen()
        self.editors()
        for k, wid in enumerate(self.ids):
            for wait in (0.02, 0.2):
                mark(f"{FORMATS[k]} wheel {wait}")
                self.put(start)
                time.sleep(0.8)
                drag(wid)
                time.sleep(1.3)
                a, _, b, _, c = [([v[k] for v in self.lua("return {read(24), read(26)}")] if step is None else step())
                                 for step in (None, lambda: (wheel(), time.sleep(wait)), None,
                                              lambda: (self.lua("reaper.Undo_DoUndo2(0)"), time.sleep(1.2)), None)]
                check(f"{FORMATS[k]} undo {wait} s after a wheel turn", b[1] > 1.2 * a[1] and abs(c[0] - a[0]) < 1 and abs(c[1] - a[1]) < 0.01,
                      f"a drag to {a[0]:.0f} Hz, then Q {a[1]:.2f} to {b[1]:.2f}, one undo {c[0]:.0f} Hz Q {c[1]:.2f}")

        # A fresh project for each edit: an undo makes the item new, and the open window of a VST3 or CLAP stays with the old one.
        for k, edit in ((k, edit) for k in range(3) for edit in (drag, wheel)):
            self.reopen()
            self.put(start)
            time.sleep(0.5)
            take = f"local tk = reaper.GetActiveTake(reaper.GetTrackMediaItem(track({k + 1}), 0)) "
            self.lua(take + f"reaper.TrackFX_CopyToTake(track({k + 1}), 0, tk, 0, true) reaper.TakeFX_Show(tk, 0, 3)")
            wid = self.r.window(f"^{FORMATS[k]}: Spectral Temper")
            self.r.xdo("windowmove", wid, 0, 0)
            time.sleep(1.0)

            def read():
                return self.lua(take + "local o = {} for _, i in ipairs({24, 26}) do local _, s = reaper.TakeFX_GetFormattedParamValue(tk, 0, i, '') "
                                "o[#o + 1] = tonumber((s:gsub('[^%d.]', ''))) end return o")
            # The script has no way to list a step, and REAPER takes half a second. A wheel turn ends 0.8 s after its last notch.
            trial(f"{FORMATS[k]} on a take, undo after a {'drag' if edit is drag else 'wheel turn'}", lambda: edit(wid),
                  1.5 if edit is wheel else 0.15 if k else 1.2, read, f"{FORMATS[k]} take {edit.__name__}")

        self.reopen()
        self.put(start)
        self.editors()
        hides = self.lua("PA = reaper.EnumProjects(-1) local on = reaper.GetToggleCommandState(40909) if on == 1 then reaper.Main_OnCommand(40909, 0) end reaper.Main_OnCommand(40859, 0) return on")
        time.sleep(1.0)
        for k, wid in enumerate(self.ids):
            self.r.xdo("windowraise", wid)

            def read():
                return self.lua(f"local o = {{}} for _, i in ipairs({{24, 26}}) do local _, s = reaper.TrackFX_GetFormattedParamValue(reaper.GetTrack(PA, {k + 1}), 0, i, '') "
                                "o[#o + 1] = tonumber((s:gsub('[^%d.]', ''))) end return o")
            trial(f"{FORMATS[k]} in a background project, undo after a drag", lambda: drag(wid), 0.15 if k else 1.2, read, f"{FORMATS[k]} tab", "PA")
        front = self.lua("return {tostring(reaper.Undo_CanUndo2(0)), reaper.CountTracks(0)}")
        check("the project in front got no step from the one behind", front == ["nil", 0], str(front))
        self.lua(f"reaper.Main_OnCommand(40860, 0) if {hides} == 1 then reaper.Main_OnCommand(40909, 0) end")

    def filter_undo(self):
        """The plug-in's own Undo, Redo and A/B bring the Filter type back, all by mouse and keyboard in REAPER."""
        self.reopen()
        self.editors()
        menu, bank_a, bank_b, undo, redo = (468, 20), (693, 20), (720, 20), (795, 20), (826, 20)
        for k, wid in enumerate(self.ids):
            g = dict(p.split("=") for p in self.r.xdo("getwindowgeometry", "--shell", wid))
            ox, oy = int(g["X"]), int(g["Y"]) + int(g["HEIGHT"]) - H

            def click(at, keys=()):
                self.r.xdo("mousemove", ox + at[0], oy + at[1])
                time.sleep(0.12)
                self.r.xdo("click", 1)
                time.sleep(0.5)
                for key in keys:
                    self.r.xdo("key", key)
                    time.sleep(0.15)
                time.sleep(0.4)
                return self.lua(f"local v,_ = reaper.TrackFX_GetFormattedParamValue(track({k + 1}), 0, {250 if k == 0 else 282}, '') return _")

            self.r.xdo("windowraise", wid)
            self.r.xdo("windowfocus", wid)
            click(bank_a)   # the first click only gives the window the keyboard
            pick = [click(menu, ("Down",) * 3 + ("Return",)), click(undo), click(redo), click(bank_b), click(menu, ("Down",) * 2 + ("Return",)), click(bank_a), click(bank_b)]
            want = ["Swallow", "Heron", "Swallow", "Swallow", "Canopy", "Swallow", "Canopy"]
            check(f"{FORMATS[k]} Filter type in Undo, Redo and A/B", pick == want, " ".join(map(str, pick)))

    def point_max_cut(self):
        """Per-point Max cut caps its band across JSFX, VST3, CLAP and survives save/reopen/restart."""
        self.reopen()
        # Clear extra points, put P01 at 3100 Hz with -24 dB offset, global Depth 100%, Thresh 0 dB, Max cut 24 dB, Tilt 0%
        self.put({i: 0 for i in range(250) if 23 <= i < 151 and (i - 23) % 4 == 0})
        self.put({0: 100, 1: 0, 2: 20, 3: 0, 4: 100, 5: 0, 7: 50, 13: 24, 151: 1, 152: 0, 185: 0,
                  23: 1, 24: 3100.0, 25: -24.0, 26: 1.5, 153: 100, 186: 0})

        def band_db(sig, ref, fs=48000):
            # Measure RMS level difference around 2.2-4.2 kHz during active burst window (0.4-2.2 s)
            s = sig[int(0.4 * fs):int(2.2 * fs), 0]
            r = ref[int(0.4 * fs):int(2.2 * fs), 0]
            f = np.fft.rfftfreq(len(s), 1.0 / fs)
            mask = (f >= 2200) & (f <= 4200)
            ps = np.abs(np.fft.rfft(s)[mask]) ** 2
            pr = np.abs(np.fft.rfft(r)[mask]) ** 2
            return 10.0 * np.log10((ps.sum() + 1e-24) / (pr.sum() + 1e-24))

        uncapped = self.render(48000)
        uncap_nulls = [db(np.abs(uncapped["JS"] - uncapped[f]).max()) for f in FORMATS[1:]]
        uncap_red = {f: band_db(uncapped[f], uncapped["raw"]) for f in FORMATS}

        # Open editors AFTER uncapped render so the render dialog does not steal focus from the JSFX window at (0,0).
        self.editors()

        # Select P01 on the graph and drag its top-strip MAX CUT slider (cell 6 of a bell: x=673..803, fader x=681..795, y=65)
        # right by 27 px from Off, to about 3 dB.
        # REAPER's script window measures text a little wider, so its slider is a few pixels shorter and the drag ends
        # near, not on, the same value. Then type 3 dB, so all three formats can be compared exactly.
        px = round(47 + 1011 * np.log(3100.0 / 20.0) / np.log(1000.0))
        py = round(92 + 10 + (483 - 20) * (32.0 - (-24.0)) / 62.0)
        mc_x, mc_y = 682, 65
        for wid in self.ids:
            geometry = self.r.xdo("getwindowgeometry", "--shell", wid)
            g = dict(p.split("=") for p in geometry)
            ox, oy = int(g["X"]), int(g["Y"]) + int(g["HEIGHT"]) - H
            self.r.xdo("mousemove", ox + px, oy + py)
            time.sleep(0.08)
            self.r.xdo("mousedown", 1)
            time.sleep(0.08)
            self.r.xdo("mouseup", 1)
            time.sleep(0.22)
            self.r.xdo("mousemove", ox + mc_x, oy + mc_y)
            time.sleep(0.08)
            self.r.xdo("mousedown", 1)
            time.sleep(0.12)
            for s in range(1, 11):
                self.r.xdo("mousemove", ox + mc_x + round(27 * s / 10), oy + mc_y)
                time.sleep(0.04)
            self.r.xdo("mouseup", 1)
            time.sleep(0.25)
        dragged_mc = self.lua("return {25*reaper.TrackFX_GetParamNormalized(track(2),0,250), 25*reaper.TrackFX_GetParamNormalized(track(3),0,250)}")
        dragged = self.render(48000)
        drag_red = {f: band_db(dragged[f], dragged["raw"]) for f in FORMATS}
        self.editors()
        for k in (1, 2, 0):
            wid = self.ids[k]
            if k == 0:
                self.r.xdo("windowfocus", wid)  # no window manager here to give REAPER's script window the keyboard
                time.sleep(0.08)
            g = dict(p.split("=") for p in self.r.xdo("getwindowgeometry", "--shell", wid))
            ox, oy = int(g["X"]), int(g["Y"]) + int(g["HEIGHT"]) - H
            for x, y in ((px, py), (mc_x + 50, mc_y)):
                self.r.xdo("mousemove", ox + x, oy + y)
                time.sleep(0.12)
                self.r.xdo("mousedown", 1)
                time.sleep(0.08)
                self.r.xdo("mouseup", 1)
                time.sleep(0.6)
            self.r.xdo("type", "--delay", "25", "--", "3")
            time.sleep(0.12)
            self.r.xdo("key", "Return")
            time.sleep(0.25)
        self.r.xdo("mousemove", 2500, 1450)
        time.sleep(0.25)
        native_mc = self.lua("return {25*reaper.TrackFX_GetParamNormalized(track(2),0,250), 25*reaper.TrackFX_GetParamNormalized(track(3),0,250)}")
        capped = self.render(48000)
        cap_nulls = [db(np.abs(capped["JS"] - capped[f]).max()) for f in FORMATS[1:]]
        cap_red = {f: band_db(capped[f], capped["raw"]) for f in FORMATS}

        # Save to a separate project file (never polluting gate.rpp), restart REAPER, reopen -> capped render must still match identically
        mc_proj = self.r.work / "maxcut.rpp"
        self.lua(f'reaper.Main_SaveProjectEx(0, "{mc_proj}", 0)')
        self.editors(False)
        self.r.restart()
        self.lua(f'reaper.Main_openProject("noprompt:{mc_proj}")', 90)
        time.sleep(0.5)
        after_restart_mc = self.lua("return {25*reaper.TrackFX_GetParamNormalized(track(2),0,250), 25*reaper.TrackFX_GetParamNormalized(track(3),0,250)}")
        reopened = self.render(48000)
        persist_nulls = [db(np.abs(reopened[f] - capped[f]).max()) for f in FORMATS]
        ok = (max(uncap_nulls) < -110 and max(cap_nulls) < -110 and max(persist_nulls) < -110
              and all(2.5 <= v <= 3.3 for v in dragged_mc)
              and all(abs(v - 3) < .01 for v in native_mc + after_restart_mc)
              and all(-3.3 <= drag_red[f] <= -1.0 for f in FORMATS)
              and all(uncap_red[f] < -5.5 for f in FORMATS)
              and all(-3.3 <= cap_red[f] <= -1.0 for f in FORMATS)
              and all(cap_red[f] > uncap_red[f] + 2.5 for f in FORMATS))
        check("per-point Max cut audio cap and persistence", ok,
              f"uncapped={[round(float(uncap_red[f]),1) for f in FORMATS]} dB, capped={[round(float(cap_red[f]),1) for f in FORMATS]} dB, "
              f"dragged={np.round(dragged_mc,2).tolist()}, nulls={round(float(max(cap_nulls)))} dBFS, persist={round(float(max(persist_nulls)))} dBFS, sfs251={np.round(after_restart_mc,2).tolist()}")
        self.reopen()

    def shelf(self):
        """Two shelf points at once. Edge moves with the mouse and by typing, cuts the same in all formats and is still there after a restart."""
        self.reopen()
        code = .463 + 1e-6 * (181 * 140 + 12)      # Sharp 70%, 12 dB/oct
        self.put({i: 0 for i in range(250) if 23 <= i < 151 and (i - 23) % 4 == 0})
        self.put({0: 10, 1: 0, 2: 20, 3: 0, 5: 0, 7: 50, 13: 18, 151: 1, 152: 0, 185: 0,   # Depth 10%: room for Edge below Max cut
                  23: 1, 24: 400.0, 25: -24.0, 26: .8, 153: 100, 186: 1 + code,
                  27: 1, 28: 5000.0, 29: -24.0, 30: .8, 154: 100, 187: 2 + code})
        edge = lambda: self.lua("return {100*reaper.TrackFX_GetParamNormalized(track(2),0,284), 100*reaper.TrackFX_GetParamNormalized(track(3),0,284)}")
        start, renders = edge(), [self.render(48000)]
        px = round(47 + 1011 * np.log(5000.0 / 20.0) / np.log(1000.0))
        py = round(92 + 10 + (483 - 20) * (32.0 + 24.0) / 62.0)
        shown = []
        for act in ("drag", "type"):
            self.editors()
            for k in (1, 2, 0):
                wid = self.ids[k]
                self.r.xdo("windowraise", wid)
                if k == 0:
                    self.r.xdo("windowfocus", wid)
                    time.sleep(0.08)
                g = dict(p.split("=") for p in self.r.xdo("getwindowgeometry", "--shell", wid))
                ox, oy = int(g["X"]), int(g["Y"]) + int(g["HEIGHT"]) - H
                self.r.xdo("mousemove", ox + px, oy + py)
                time.sleep(0.12)
                self.r.xdo("mousedown", 1), time.sleep(0.08), self.r.xdo("mouseup", 1)
                time.sleep(0.6)
                self.r.xdo("mousemove", ox + 461, oy + 65)     # the Edge slider, at its middle
                time.sleep(0.12)
                self.r.xdo("mousedown", 1)
                time.sleep(0.1)
                for s in range(1, 9) if act == "drag" else ():
                    self.r.xdo("mousemove", ox + 461 - 10 * s, oy + 65)
                    time.sleep(0.04)
                self.r.xdo("mouseup", 1)
                time.sleep(0.6)
                if act == "type":
                    self.r.xdo("type", "--delay", "25", "--", "100")
                    time.sleep(0.12)
                    self.r.xdo("key", "Return")
                    time.sleep(0.25)
            shown.append(edge())
            self.r.xdo("mousemove", 2500, 1450)
            self.editors(False)
            renders.append(self.render(48000))

        def top(r, f):
            """How much of the top octave is left, in dB."""
            a, b = (np.abs(np.fft.rfft(x[int(.4 * 48000):int(2.2 * 48000), 0])) for x in (r[f], r["raw"]))
            lo, hi = (int(v * 1.8) for v in (15000, 19500))
            return 10 * np.log10((a[lo:hi] ** 2).sum() / (b[lo:hi] ** 2).sum())
        path = self.r.work / "shelf.rpp"
        self.lua(f'reaper.Main_SaveProjectEx(0, "{path}", 0)')
        self.r.restart()
        self.lua(f'reaper.Main_openProject("noprompt:{path}")', 90)
        time.sleep(0.5)
        back = self.render(48000)
        nulls = [db(np.abs(r["JS"] - r[f]).max()) for r in renders for f in FORMATS[1:]]
        kept = [db(np.abs(back[f] - renders[2][f]).max()) for f in FORMATS]
        cuts = {f: [round(float(top(r, f)), 1) for r in renders] for f in FORMATS}
        ok = (np.allclose(start, 50, atol=.01) and np.allclose(shown[0], 0, atol=.01) and np.allclose(shown[1] + edge(), 100, atol=.01)
              and max(nulls) < -110 and max(kept) < -110 and all(c[1] > c[0] + 1.5 and c[2] < c[0] - 1.5 for c in cuts.values()))
        check("two shelves: Edge by mouse and by typing, in every format and after a restart", ok,
              f"Edge {np.round(start + shown[0] + shown[1] + edge(), 1).tolist()}%, 15 to 19.5 kHz at Edge 50, 0, 100%: {cuts} dB, "
              f"nulls {max(nulls):.0f} dBFS, after restart {max(kept):.0f} dBFS")
        self.reopen()

    def click_to_type(self):
        """Click-to-type works in JSFX, VST3 and CLAP: 51% Sharpness, units, clamping, invalid keeps old, Esc/outside cancels."""
        self.reopen()
        self.put({0: 50, 1: 22, 7: 50, 22: 0, 23: 1, 24: 1000.0, 25: -10.0, 26: 1.5, 153: 100, 186: 0, 27: 0, 31: 0})
        self.editors()

        def short_click(cx, cy):
            self.r.xdo("mousemove", cx, cy)
            time.sleep(0.08)
            self.r.xdo("mousedown", 1)
            time.sleep(0.08)
            self.r.xdo("mouseup", 1)
            time.sleep(0.18)

        def type_and_end(text, end_key="Return"):
            self.r.xdo("type", "--delay", "25", "--", text)
            time.sleep(0.12)
            if end_key:
                self.r.xdo("key", end_key)
                time.sleep(0.22)

        px = round(47 + 1011 * np.log(1000.0 / 20.0) / np.log(1000.0))
        py = round(92 + 10 + (483 - 20) * (32.0 - 12.0) / 62.0)

        # Test VST3 and CLAP before JSFX so pressing Esc on REAPER's floating JSFX window at the end
        # (which closes the JSFX window and raises REAPER's main window) never overlaps VST3 or CLAP.
        for k in (1, 2, 0):
            wid = self.ids[k]
            if k == 0:
                # Bare Xvfb has no window manager to return X11 focus from JUCE's child window to REAPER's JSFX window.
                self.r.xdo("windowfocus", wid)
                time.sleep(0.08)
            geometry = self.r.xdo("getwindowgeometry", "--shell", wid)
            g = dict(p.split("=") for p in geometry)
            ox, oy = int(g["X"]), int(g["Y"]) + int(g["HEIGHT"]) - H
            # 1. Bottom bar Sharpness card (x=671, y=634): first click -> type "51%" + Return -> slider8 = 76.5 (51% display)
            short_click(ox + 671, oy + 634)
            type_and_end("51%")
            s_51 = float(self.lua("return read(7)")[k])
            # 2. Invalid input "abc" keeps old value (76.5)
            short_click(ox + 671, oy + 634)
            type_and_end("abc")
            s_inv = float(self.lua("return read(7)")[k])
            # 3. Cancel keeps old value: Esc on VST3/CLAP; click outside on JSFX (Esc closes REAPER's JSFX window, tested last)
            short_click(ox + 671, oy + 634)
            if k > 0:
                type_and_end("99", "Escape")
            else:
                type_and_end("99", None)
                short_click(ox + 80, oy + 540)
            s_cancel = float(self.lua("return read(7)")[k])
            # 4. Out-of-range "500%" clamps cleanly to 100% (150.0)
            short_click(ox + 671, oy + 634)
            type_and_end("500%")
            s_hi = float(self.lua("return read(7)")[k])
            # 5. Select P01 and test strip fields: FREQ ("3k", plus "3.2 kHz" on VST3/CLAP), THRESH ("-20"), SHARP ("51%"), MAX CUT ("3.5 dB", "off")
            short_click(ox + px, oy + py)
            short_click(ox + 140, oy + 65)
            type_and_end("3k")
            f_3k = float(self.lua("return read(24)")[k])
            f_khz = f_3k
            if k > 0:
                short_click(ox + 140, oy + 65)
                type_and_end("3.2 kHz")
                f_khz = float(self.lua("return read(24)")[k])
            short_click(ox + (235 if k else 200), oy + 65)     # the script window has no dials, so THRESH sits further left
            type_and_end("-20")
            g_m20 = float(self.lua("return read(25)")[k])
            short_click(ox + 475, oy + 65)
            type_and_end("51%")
            ps_51 = float(self.lua("return read(186)")[k])
            mc_35 = mc_off = -1.0
            if k > 0:
                short_click(ox + 715, oy + 65)
                type_and_end("3.5 dB")
                mc_35 = float(self.lua(f"return 25*reaper.TrackFX_GetParamNormalized(track({k + 1}),0,250)"))
                short_click(ox + 715, oy + 65)
                type_and_end("off")
                mc_off = float(self.lua(f"return 25*reaper.TrackFX_GetParamNormalized(track({k + 1}),0,250)"))
            else:
                # Esc on REAPER's JSFX window closes the floating window without committing typed text
                short_click(ox + 671, oy + 634)
                type_and_end("12", "Escape")
                s_hi = float(self.lua("return read(7)")[k])
            ok = (abs(s_51 - 76.5) < 0.05 and abs(s_inv - 76.5) < 0.05 and abs(s_cancel - 76.5) < 0.05
                  and abs(s_hi - 150.0) < 0.05 and abs(f_3k - 3000.0) < 1.0
                  and (k == 0 or abs(f_khz - 3200.0) < 1.0)
                  and abs(g_m20 - (-20.0)) < 0.05 and abs(ps_51 - 0.122) < 0.002
                  and (k == 0 or (abs(mc_35 - 3.5) < 0.05 and mc_off > 24.05)))
            check(f"{FORMATS[k]} click-to-type (51%, units, clamp, invalid, cancel)", ok,
                  f"sharp={s_51:.1f}/{s_inv:.1f}/{s_cancel:.1f}/{s_hi:.1f} f={f_3k:.0f}/{f_khz:.0f}Hz g={g_m20:.1f} psharp={ps_51:.3f} mc={mc_35:.1f}/{mc_off:.1f}")
        self.r.xdo("mousemove", 2500, 1450)
        self.reopen()

    def saving(self):
        """Random settings survive save, reopen and a restart of REAPER, and undo brings them back."""
        g = random.Random(5)
        ranges = self.lua("local o={} for i=0,249 do local a,b=range(i) o[i+1]={a,b} end return o")
        values = {}
        ft_rand = None
        for n, lo, hi, step in re.findall(r"^slider(\d+):[^<\n]*<([-\d.]+),([-\d.]+),([\d.]+)", self.effect, re.M):   # on the JSFX's own steps
            lo, hi, step = float(lo), float(hi), float(step)
            idx = int(n) - 1
            val = lo + step * g.randint(0, round((hi - lo) / step))
            if idx == 250:
                ft_rand = val
            else:
                values[idx] = val
        self.put(values)
        if ft_rand is not None:
            norm = ft_rand / 2.0
            self.lua(f"local idx={{250,282,282}} for k=1,3 do reaper.TrackFX_SetParamNormalized(track(k),0,idx[k],{norm}) end")
            time.sleep(0.15)
        want, span = self.values(), np.array([hi - lo for lo, hi in ranges])[:, None]
        close = lambda got: int((np.abs(got - want) > 2e-6 * span).sum())
        check("all formats take the same settings", int((np.abs(want - want[:, :1]) > 1e-5 * span).sum()) == 0, "250 random values set in each")
        self.save()
        self.reopen()
        lost = close(self.values())
        self.r.restart()
        self.reopen()
        check("settings survive save, reopen and restart", lost == 0 and close(self.values()) == 0, f"{lost} and {close(self.values())} of 750 changed")
        self.lua("reaper.Undo_OnStateChangeEx2(0, 'before', -1, -1)")
        time.sleep(0.4)
        self.put({0: 12})
        time.sleep(0.4)
        self.lua("reaper.Undo_OnStateChangeEx2(0, 'Depth', -1, -1)")
        changed = self.lua("return read(0)")
        self.lua("reaper.Undo_DoUndo2(0)")
        time.sleep(0.5)
        check("undo brings the project back", np.allclose(changed, 12, atol=1e-3) and close(self.values()) == 0, f"Depth went to {np.round(changed, 3).tolist()}, then {close(self.values())} of 750 differ")
        self.lua("reaper.Main_OnCommand(40297, 0) for k=1,3 do reaper.SetTrackSelected(track(k), true) end reaper.Main_OnCommand(41223, 0)", 120)
        frozen = self.lua("local o={} for k=1,3 do o[k]=reaper.TrackFX_GetCount(track(k)) end return o")
        self.lua("for k=1,3 do reaper.SetTrackSelected(track(k), true) end reaper.Main_OnCommand(41644, 0)", 60)
        time.sleep(0.5)
        back = self.lua("local o={} for k=1,3 do o[k]=reaper.TrackFX_GetCount(track(k)) end return o")
        check("freeze and unfreeze", frozen == [0, 0, 0] and back == [1, 1, 1] and close(self.values()) == 0, f"plug-ins while frozen {frozen}, after {back}")

    def render(self, rate):
        out = self.r.work / "render"
        out.mkdir(exist_ok=True)
        for f in out.iterdir():
            f.unlink()
        fmt = base64.b64encode(b"evaw" + struct.pack("<I", 64)).decode()
        self.lua(f"""local function n(k, v) reaper.GetSetProjectInfo(0, k, v, true) end
        local function s(k, v) reaper.GetSetProjectInfo_String(0, k, v, true) end
        -- Clicking a JUCE editor under bare Xvfb moves X11 focus off REAPER, taking media items offline; bring them back online.
        reaper.Main_OnCommand(40101, 0)
        for k = 0, 3 do reaper.SetTrackSelected(track(k), true) end
        n("PROJECT_SRATE", {rate}) n("RENDER_SETTINGS", 3) n("RENDER_BOUNDSFLAG", 0) n("RENDER_STARTPOS", 0) n("RENDER_ENDPOS", 4)
        n("RENDER_SRATE", {rate}) n("RENDER_CHANNELS", 2) n("RENDER_TAILFLAG", 0) n("RENDER_DITHER", 0) n("RENDER_ADDTOPROJ", 0) n("RENDER_NORMALIZE", 0)
        s("RENDER_FILE", "{out}") s("RENDER_PATTERN", "$track") s("RENDER_FORMAT", "{fmt}")
        reaper.Main_OnCommand(42230, 0)""", 180)
        a = {p.stem: read_wav(p) for p in out.glob("*.wav")}
        if sorted(a) != sorted(["raw", *FORMATS]):
            raise RuntimeError(f"rendered only {sorted(a)}")
        return {k: v for k, (v, _) in a.items()}

    def audio(self):
        """Offline renders: the same sound in every format, and exactly the delay the plug-in reports."""
        self.reopen()
        # Ensure all 3 formats start on Filter type = Heron (250 on JSFX, 282 on VST3/CLAP)
        self.lua("local idx={250,282,282} for k=1,3 do reaper.TrackFX_SetParamNormalized(track(k),0,idx[k],0) end")
        time.sleep(0.15)
        # The delay changes with the engine. The very next render must already use the new one.
        self.put({1: 28, 5: 0, 4: 100, 151: 1, 152: 0, 185: 0})
        self.render(48000)
        for engine, name in ((0, "Efficient to Live"), (1, "Live to Efficient")):
            self.put({151: engine})
            time.sleep(0.5)
            a = self.render(48000)
            off = [db(np.abs(a[f] - a["raw"]).max()) for f in FORMATS]
            check(f"first render after {name}", max(off) < -130, f"differs from the plain track by {[round(x) for x in off]} dBFS (JSFX, VST3, CLAP)")
        for rate in (48000, 44100, 96000):
            for engine in (1, 0):
                for resolution in (0, 1, 2):
                    name = f"{rate} Hz {'Efficient' if engine else 'Live'} {('Low', 'Balanced', 'High')[resolution]}"
                    self.put({i: 0 for i in range(250) if 23 <= i < 151 and (i - 23) % 4 == 0})
                    self.put({**BUSY, 3: 50, 4: 100, 5: 0, 7: 50, 10: 60, 11: 60, 12: 3, 14: 100, 15: 0, 18: 800, 19: 250, 20: 20, 21: 20000, 22: 0, 17: resolution, 151: engine})
                    if resolution == 0:
                        time.sleep(0.45)  # allow CLAP 120 ms latency debounce + host reactivation
                    a = self.render(rate)
                    nulls = [db(np.abs(a["JS"] - a[f]).max()) for f in FORMATS[1:]]
                    work = db(np.abs(a["JS"] - a["raw"]).max())
                    finite = all(np.isfinite(v).all() for v in a.values())
                    self.put({1: 28})
                    t = self.render(rate)
                    through = [db(np.abs(t[f] - t["raw"]).max()) for f in FORMATS]
                    check(f"render {name}", finite and max(nulls) < -110 and work > -60 and max(through) < -130,
                          f"VST3 and CLAP differ from the JSFX by {nulls[0]:.0f} and {nulls[1]:.0f} dBFS (it changes the sound by {work:.0f}); transparent at the reported delay within {max(through):.0f} dBFS")
        self.lua('reaper.GetSetProjectInfo(0, "PROJECT_SRATE", 48000, true)')

    def automation(self):
        """Envelopes on a fader and on a choice reach every format, live and rendered."""
        self.reopen()
        self.put({**BUSY, 22: 0})
        # The saved project can have Lookahead enabled. BUSY sets it to zero.
        # CLAP applies the new delay at reactivation. Rendering before that
        # compared a 322-sample detector lead with zero in the other formats.
        # Require the correct delay, then run the same single render and limits.
        expected = 1024 if self.lua("return reaper.TrackFX_GetParamNormalized(track(3), 0, 282)") < 0.25 else 0
        deadline = time.monotonic() + 1.0
        while True:
            pdc = self.lua('local ok, v = reaper.TrackFX_GetNamedConfigParm(track(3), 0, "pdc") return ok and tonumber(v) or -1')
            if pdc == expected:
                break
            if time.monotonic() >= deadline:
                raise RuntimeError(f"CLAP delay stayed at {pdc} samples after Lookahead reset, expected {expected}")
            time.sleep(0.02)
        self.lua("""for k = 1, 3 do for _, e in ipairs({{0, {{0, 10}, {0.8, 90}}, 0}, {186, {{0, 0}, {1, 1}, {2, 5}, {3, 6}}, 1}, {24, {{0, 200}, {0.8, 6000}}, 0}}) do
          local env, lo, hi = reaper.GetFXEnvelope(track(k), 0, e[1], true), range(e[1])
          for _, p in ipairs(e[2]) do reaper.InsertEnvelopePoint(env, p[1], k == 1 and p[2] or (p[2] - lo) / (hi - lo), e[3], 0, false, true) end
          reaper.Envelope_SortPoints(env) end end""")
        a = self.render(48000)
        # A JSFX reads an envelope once per block and a native plug-in at its points, so they part while a value
        # moves and must meet again once it rests.
        moving = [db(np.abs(a["JS"][:60000] - a[f][:60000]).max()) for f in FORMATS[1:]]
        rest = [db(np.abs(a["JS"][80000:95000] - a[f][80000:95000]).max()) for f in FORMATS[1:]]
        check("automation rendered", max(moving) < -15 and max(rest) < -60, f"VST3 and CLAP differ from the JSFX by {moving[0]:.0f} and {moving[1]:.0f} dBFS during the moves, {rest[0]:.0f} and {rest[1]:.0f} at rest")
        self.play()
        seen = []
        for at in (0.15, 1.15, 2.15, 3.15):   # REAPER may run the plug-ins up to 0.7 s ahead of the play position
            self.until(at)
            seen.append(self.lua("return read(186)"))
        self.stop()
        check("automation live", np.allclose(seen, [[v] * 3 for v in (0, 1, 5, 6)], atol=1e-3), f"Shape read {np.round(seen, 2).tolist()}")

    def log(self):
        """Nothing complained along the way."""
        text = (self.r.work / "reaper.log").read_text(errors="replace")
        bad = [x for x in text.splitlines() if re.search(r"error|assert|fault|terminate|Spectral Temper:", x, re.I)]
        check("REAPER log", not bad, f"{bad[:3] or 'clean'}")


PART_WEIGHTS = {
    "one_undo": 64, "early_undo": 52, "undo_places": 85, "filter_undo": 22, "display": 58, "audio": 38, "listen_drag": 28,
    "click_to_type": 26, "shelf": 20, "point_max_cut": 17, "mouse": 9, "clicks": 60,
    "saving": 7, "automation": 6, "names": 5, "menus": 4,
}


def pack_parts(parts, jobs):
    bins = [[] for _ in range(min(max(1, jobs), len(parts)))]
    loads = [0] * len(bins)
    for part in sorted(parts, key=lambda p: PART_WEIGHTS.get(p, 15), reverse=True):
        idx = loads.index(min(loads))
        bins[idx].append(part)
        loads[idx] += PART_WEIGHTS.get(part, 15)
    return [b for b in bins if b]


def run_group_child(cmd, group_work):
    proc = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, start_new_session=True)
    timed_out = False
    try:
        out, _ = proc.communicate(timeout=600)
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
    return out or "", rc, timed_out, group_work


def main():
    global failures
    a = argparse.ArgumentParser()
    for name in ("work", "reaper", "xvfb", "vst3", "clap"):
        a.add_argument("--" + name, required=True)
    a.add_argument("--jobs", type=int, default=1)
    a.add_argument("effect")
    a.add_argument("parts", nargs="?", default="names,display,mouse,clicks,menus,listen_drag,one_undo,early_undo,undo_places,filter_undo,point_max_cut,shelf,click_to_type,saving,audio,automation")
    o = a.parse_args()
    parts = [p for p in o.parts.split(",") if p]
    if o.jobs <= 1 or len(parts) <= 1:
        with Rig(o.work, o.reaper, o.xvfb, o.effect, o.vst3, o.clap) as rig:
            g = Gate(rig, o.effect)
            for part in ["build", *parts, "log"]:
                t = time.monotonic()
                try:
                    if part not in ("build", "log"):
                        g.reopen()   # what an earlier part left behind, such as an automation lane, must not reach this one
                    getattr(g, part)()
                except (Dead, RuntimeError, ValueError, OSError) as e:
                    check(part, False, f"stopped: {e}")
                    if isinstance(e, Dead):
                        if part == "build":
                            break
                        rig.restart()
                print(f"INFO {part} took {time.monotonic() - t:.0f} s", flush=True)
        sys.exit(failures > 0)

    work = Path(o.work).resolve()
    shutil.rmtree(work, ignore_errors=True)
    pics = work / "pictures"
    pics.mkdir(parents=True, exist_ok=True)
    groups = pack_parts(parts, o.jobs)
    script = str(Path(__file__).resolve())
    with concurrent.futures.ThreadPoolExecutor(max_workers=len(groups)) as pool:
        futs = []
        for idx, grp in enumerate(groups):
            gwork = work / f"g{idx}"
            cmd = [sys.executable, script, "--work", str(gwork), "--reaper", o.reaper, "--xvfb", o.xvfb,
                   "--vst3", o.vst3, "--clap", o.clap, "--jobs", "1", o.effect, ",".join(grp)]
            futs.append((idx, grp, pool.submit(run_group_child, cmd, gwork)))
        build_ok, build_details, log_ok, log_details = True, [], True, []
        for idx, grp, fut in futs:
            out, rc, timed_out, gwork = fut.result()
            gpics = gwork / "pictures"
            if gpics.is_dir():
                for p in gpics.iterdir():
                    shutil.move(p, pics / p.name)
            shutil.rmtree(gwork, ignore_errors=True)
            saw_build = saw_log = saw_fail = False
            for line in out.splitlines():
                saw_fail |= line.startswith("FAIL ")
                if line.startswith(("PASS all three formats load | ", "FAIL all three formats load | ")):
                    saw_build = True
                    detail = line.split(" | ", 1)[1]
                    if line.startswith("FAIL "):
                        build_ok = False
                    if not build_details or line.startswith("FAIL "):
                        build_details.append(detail)
                elif line.startswith(("PASS REAPER log | ", "FAIL REAPER log | ")):
                    saw_log = True
                    detail = line.split(" | ", 1)[1]
                    if line.startswith("FAIL "):
                        log_ok = False
                        log_details.append(f"group {idx} ({','.join(grp)}): {detail}")
                elif line.startswith(("PASS ", "FAIL ")):
                    if line.startswith("FAIL "):
                        failures += 1
                    print(line, flush=True)
                elif line.startswith("INFO "):
                    print(f"INFO group {idx}: {line[5:]}", flush=True)
            if timed_out:
                check(f"group {idx} ({','.join(grp)})", False, "timeout after 600 s")
            elif not saw_build:
                build_ok = False
                build_details.append(f"group {idx} ({','.join(grp)}) exited {rc} before build check")
            elif not saw_log:
                log_ok = False
                log_details.append(f"group {idx} ({','.join(grp)}) exited {rc} before log check")
            elif rc and not saw_fail:
                check(f"group {idx} ({','.join(grp)})", False, f"exited {rc} without a failed check: {' '.join(out.split())[-300:]}")
        check("all three formats load", build_ok, build_details[-1] if build_details else "no build result")
        check("REAPER log", log_ok, "; ".join(log_details[:3]) if log_details else "clean")
    sys.exit(failures > 0)


if __name__ == "__main__":
    main()
