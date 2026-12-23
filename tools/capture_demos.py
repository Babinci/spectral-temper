#!/usr/bin/env -S uv run --quiet --script
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright 2026 Wojtek and contributors
# /// script
# requires-python = ">=3.10"
# dependencies = ["numpy>=2.0", "pillow>=10.0"]
# ///
"""Capture silent real-plugin use-case animations (and optional opt-in audio clips) for Spectral Temper.

Runs the real released or locally built plug-in inside a completely isolated private REAPER
instance (dedicated Xvfb display, throwaway profile and HOME, dummy audio device, -newinst)
so any live studio REAPER session is never touched.

By default this script outputs silent animations only (MP4 and WebM encoded with -an, WebP
posters, optional animated WebP loops, optional hero GIF, and screenshots). Synthetic internal
signals drive the spectrum display offline so every release can regenerate identical visuals
with one command; separate MP3 audio export is disabled by default and only runs if
--with-audio is passed explicitly.

Examples:
  # Regenerate all silent use-case animations + README animated WebP loops + screenshots
  # from an extracted release archive or local build:
  tools/capture_demos.py \\
      --vst3 path/to/"Spectral Temper.vst3" \\
      --out ./demo-out \\
      --anim-webp-dir screenshots/demos \\
      --screenshots-dir screenshots

  # Capture only two scenes using machine paths from ~/.config/sfs-gate.env (SFS_REAPER, SFS_XVFB):
  tools/capture_demos.py --vst3 path/to/"Spectral Temper.vst3" --out ./demo-out --only drag-and-drop,de-essing

Dependencies:
  REAPER, Xvfb, xdotool, xwd, ffmpeg, ffprobe (and optionally xsetroot for a crisp X11 arrow cursor).
"""

import argparse
import base64
import json
import math
import os
import shutil
import signal
import struct
import subprocess
import sys
import tempfile
import time
import wave
from pathlib import Path

import numpy as np
from PIL import Image

W, H = 1120, 680
RATE = 48000
DROP_ENV = (
    "XAUTHORITY",
    "WAYLAND_DISPLAY",
    "DBUS_SESSION_BUS_ADDRESS",
    "PIPEWIRE_REMOTE",
    "PULSE_SERVER",
    "JACK_DEFAULT_SERVER",
)

# Exact plain parameter ranges (0-based parameter index -> (lo, hi)) matching Effects/Spectral Flex Shaper.jsfx
PARAM_RANGES: dict[int, tuple[float, float]] = {
    0: (0.0, 100.0),      # Depth
    1: (-12.0, 28.0),     # Threshold dB
    2: (0.0, 100.0),      # Speed
    3: (0.0, 100.0),      # Tilt
    4: (0.0, 100.0),      # Mix
    5: (-12.0, 12.0),     # Output dB
    6: (0.0, 100.0),      # Peaks vs broad
    7: (0.0, 150.0),      # Sharpness (internal 0..150 -> displayed 0..100%)
    8: (0.1, 1000.0),     # Attack ms
    9: (1.0, 5000.0),     # Release ms
    10: (0.0, 100.0),     # Lows slower
    11: (0.0, 100.0),     # Protect attacks
    12: (0.0, 24.0),      # Knee dB
    13: (0.0, 24.0),      # Max cut dB
    14: (0.0, 100.0),     # Link left/right
    15: (-100.0, 100.0),  # Mid or side
    16: (0.0, 2.0),       # Key input
    17: (0.0, 2.0),       # Resolution
    18: (100.0, 5000.0),  # Tilt centre Hz
    19: (20.0, 4000.0),   # Tilt speed ms
    20: (20.0, 20000.0),  # Low edge Hz
    21: (20.0, 20000.0),  # High edge Hz
    22: (0.0, 1.0),       # Points Enabled/Bypassed
    151: (0.0, 1.0),      # Engine (0=Live, 1=Efficient)
    152: (0.0, 1.0),      # Delta
    185: (0.0, 40.0),     # Lookahead ms
}
for _i in range(32):
    PARAM_RANGES[23 + 4 * _i] = (0.0, 2.0)       # Pxx On
    PARAM_RANGES[24 + 4 * _i] = (20.0, 20000.0)  # Pxx Freq
    PARAM_RANGES[25 + 4 * _i] = (-36.0, 36.0)    # Pxx Threshold
    PARAM_RANGES[26 + 4 * _i] = (0.3, 40.0)      # Pxx Q
    PARAM_RANGES[153 + _i] = (0.0, 200.0)        # Pxx Depth %
    PARAM_RANGES[186 + _i] = (0.0, 8.0)          # Pxx Shape & channel
    PARAM_RANGES[218 + _i] = (0.0, 6.0)          # Pxx Listens to oct
    PARAM_RANGES[283 + _i] = (0.0, 100.0)        # Pxx Edge % (VST3 and CLAP)
    PARAM_RANGES[315 + _i] = (0.0, 24.0)         # Pxx Threshold below -36 dB (VST3 and CLAP)
PARAM_RANGES[282] = (0.0, 2.0)                   # Filter type: Heron, Canopy, Swallow


def shape_code(shape: int, steep: float = 12.0, sharp: float = 50.0, channel: int = 0) -> float:
    """Shape (0 bell, 1 low, 2 high), Steepness in dB/oct, Sharp in % and channel (0 St, 1 M, 2 S) in one value."""
    return shape + 3 * channel + 0.463 + 1e-6 * (181 * round(2 * sharp) + round(2 * (steep - 6)))

SERVER_LUA = r"""
local dir, n = os.getenv("CAPTURE_CMD_DIR"), 1
local function esc(s) return (tostring(s):gsub('[%c\\"]', function(c) return string.format("\\u%04x", c:byte()) end)) end
local function enc(v)
  local t = type(v)
  if t == "table" then
    local o = {}
    if #v > 0 or next(v) == nil then for i = 1, #v do o[i] = enc(v[i]) end return "[" .. table.concat(o, ",") .. "]" end
    for k, x in pairs(v) do o[#o + 1] = '"' .. esc(k) .. '":' .. enc(x) end
    return "{" .. table.concat(o, ",") .. "}"
  elseif t == "string" then return '"' .. esc(v) .. '"'
  elseif t == "number" then return (v ~= v or v == math.huge or v == -math.huge) and "null" or string.format("%.17g", v)
  elseif t == "boolean" then return tostring(v) end
  return "null"
end
local function tick()
  local f = io.open(dir .. "/" .. n .. ".lua", "r")
  if f then
    local code = f:read("a") f:close()
    local fn, err = load(code, "step" .. n)
    local ok, res = false, err
    if fn then ok, res = pcall(fn) end
    local o = assert(io.open(dir .. "/" .. n .. ".tmp", "w")) o:write(enc({ok = ok, res = res})) o:close()
    os.rename(dir .. "/" .. n .. ".tmp", dir .. "/" .. n .. ".json")
    n = n + 1
  end
  reaper.defer(tick)
end
tick()
""".strip()

# Minimal self-contained saturation + vocal presence stage used ONLY inside the throwaway REAPER
# profile to demonstrate the real 3-stage "first and last in a vocal chain" workflow.
DEMO_SAT_JSFX = r"""desc:Demo Warm Sat Presence
// SPDX-License-Identifier: CC0-1.0
slider1:2.4<1,6,0.1>Drive
slider2:5.5<0,12,0.1>Presence dB

@init
cur_sr = 0;
lx1=lx2=ly1=ly2=0; rx1=rx2=ry1=ry2=0;
l2x1=l2x2=l2y1=l2y2=0; r2x1=r2x2=r2y1=r2y2=0;

function update_coeffs(sr_in) local(sr, f0, q, gain, amp1, w0, alpha, cw, norm0, f2, q2, g2, amp2, w2, al2, c2, norm2) (
  sr = sr_in > 1000 ? sr_in : 48000;
  cur_sr = sr;
  f0 = 3900; q = 1.35; gain = 5.5;
  amp1 = pow(10, gain / 40); w0 = 2*$pi*f0/sr; alpha = sin(w0)/(2*q); cw = cos(w0);
  norm0 = 1 + alpha/amp1;
  fb0 = (1 + alpha*amp1) / norm0;
  fb1 = (-2*cw) / norm0;
  fb2 = (1 - alpha*amp1) / norm0;
  fa1 = (-2*cw) / norm0;
  fa2 = (1 - alpha/amp1) / norm0;

  f2 = 4350; q2 = 4.2; g2 = 6.5;
  amp2 = pow(10, g2 / 40); w2 = 2*$pi*f2/sr; al2 = sin(w2)/(2*q2); c2 = cos(w2);
  norm2 = 1 + al2/amp2;
  gb0 = (1 + al2*amp2) / norm2;
  gb1 = (-2*c2) / norm2;
  gb2 = (1 - al2*amp2) / norm2;
  ga1 = (-2*c2) / norm2;
  ga2 = (1 - al2/amp2) / norm2;
);
update_coeffs(srate);

function softsat(x) local(d, e) (
  d = max(-4, min(4, x * 2.4));
  e = exp(2 * d);
  ((e - 1) / (e + 1)) * 0.50;
);

@block
srate > 1000 && srate != cur_sr ? update_coeffs(srate);

@sample
xl = softsat(spl0);
xr = softsat(spl1);
yl = fb0*xl + fb1*lx1 + fb2*lx2 - fa1*ly1 - fa2*ly2;
lx2=lx1; lx1=xl; ly2=ly1; ly1=yl;
yr = fb0*xr + fb1*rx1 + fb2*rx2 - fa1*ry1 - fa2*ry2;
rx2=rx1; rx1=xr; ry2=ry1; ry1=yr;
zl = gb0*yl + gb1*l2x1 + gb2*l2x2 - ga1*l2y1 - ga2*l2y2;
l2x2=l2x1; l2x1=yl; l2y2=l2y1; l2y1=zl;
zr = gb0*yr + gb1*r2x1 + gb2*r2x2 - ga1*r2y1 - ga2*r2y2;
r2x2=r2x1; r2x1=yr; r2y2=r2y1; r2y1=zr;
spl0 = zl * 0.85;
spl1 = zr * 0.85;
""".strip()


# ------------------------------------------------------------------ UI geometry at 1120x680 (k=1)
def x_at(hz: float) -> int:
    return int(round(47.0 + 1011.0 * math.log(max(20.0, hz) / 20.0) / math.log(1000.0)))


def guard_y(db: float) -> int:
    frac = max(0.0, min(1.0, (32.0 - db) / 62.0))
    return int(round(92.0 + 10.0 + (483.0 - 20.0) * frac))


def top_strip_cells(shelf: bool = False) -> dict[str, tuple[int, int, int, int]]:
    """Return (x, y, w, h) for the top-strip cells at 1120x680 when one bell or shelf is selected."""
    names = ["freq", "thresh", "q", "steep", "sharp", "depth", "max_cut", "shape", "chan", "listen", "bypass", "delete"]
    sliders = [(527, 92), (619, 92), (711, 92)] if shelf else [(435, 123), (558, 122), (680, 123)]
    cells = [(95, 91), (186, 89), (275, 73), (348, 87), *sliders, (809, 73), (885, 62), (950, 27), (980, 27), (1010, 27)]
    if shelf:
        names, cells = names + ["edge"], cells + [(435, 92)]
    return {name: (x, 40, w, 48) for name, (x, w) in zip(names, cells)}


def main_bar_cards() -> dict[str, tuple[int, int, int, int]]:
    """Return exact (x, y, w, h) for the 8 main-bar cards at 1120x680."""
    cards = {"depth": (60, 134), "threshold": (198, 134), "speed": (348, 136), "max_cut": (488, 89),
             "sharpness": (581, 222), "knee": (819, 97), "mix": (920, 89), "output": (1013, 99)}
    return {name: (x, 596, w, 76) for name, (x, w) in cards.items()}


def pt_listen_center(hz: float, total_db: float) -> tuple[int, int]:
    """Return center (x, y) of the on-point headphone Listen pill below a selected point."""
    hx = x_at(hz)
    hy = guard_y(total_db)
    pw, ph = 24, 20
    px = max(49, min(1058 - pw - 2, int(round(hx - pw * 0.5))))
    py = hy + 14
    if py + ph > 575 - 4:
        py = max(96, hy - 9 - 5 - ph)
    return px + pw // 2, py + ph // 2


# ------------------------------------------------------------------ deterministic CC0 synthetic audio
def write_wav24(path: Path, stereo: np.ndarray, rate: int = RATE) -> None:
    stereo = np.asarray(stereo, dtype=np.float64)
    peak = float(np.max(np.abs(stereo))) if stereo.size else 1.0
    if peak > 0.89:
        stereo = stereo * (0.85 / peak)
    n = stereo.shape[0]
    v = np.clip(np.round(stereo * 8388607.0), -8388608, 8388607).astype("<i4")
    with wave.open(str(path), "wb") as wf:
        wf.setnchannels(2)
        wf.setsampwidth(3)
        wf.setframerate(rate)
        wf.writeframes(v.view(np.uint8).reshape(n, 2, 4)[:, :, :3].tobytes())


def read_wav_float(path: Path) -> tuple[np.ndarray, int]:
    b = Path(path).read_bytes()
    at, channels, rate, bits = 12, 2, RATE, 64
    while at < len(b):
        tag, size = b[at : at + 4], struct.unpack("<I", b[at + 4 : at + 8])[0]
        if tag == b"fmt ":
            _, channels, rate, _, _, bits = struct.unpack("<HHIIHH", b[at + 8 : at + 24])
        if tag == b"data":
            dtype = "<f8" if bits == 64 else "<f4"
            return np.frombuffer(b[at + 8 : at + 8 + size], dtype).reshape(-1, channels).copy(), rate
        at += 8 + size + (size & 1)
    raise ValueError(f"no audio chunk in {path}")


def biquad_bandpass_fft(x: np.ndarray, f0: float, bw_oct: float, rate: int = RATE) -> np.ndarray:
    """Zero-artifact frequency-domain Gaussian log-frequency bandpass filter."""
    n = len(x)
    spec = np.fft.rfft(x)
    freqs = np.fft.rfftfreq(n, 1.0 / rate)
    freqs_safe = np.maximum(freqs, 1.0)
    oct_dist = np.log2(freqs_safe / f0)
    sigma = max(0.05, bw_oct / 2.355)
    resp = np.exp(-0.5 * (oct_dist / sigma) ** 2)
    resp[0] = 0.0
    return np.fft.irfft(spec * resp, n)


def formant_voice(t: np.ndarray, rng: np.random.Generator) -> np.ndarray:
    """Warm formant-synthesized vocal melody (CC0 synthetic) with organic vibrato."""
    n = len(t)
    # 8-note musical phrase repeating every 8 seconds (D3, F3, A3, G3, F3, E3, D3, C3)
    notes = [146.83, 174.61, 220.00, 196.00, 174.61, 164.81, 146.83, 130.81]
    note_dur = 1.0
    idx = np.floor((t % (len(notes) * note_dur)) / note_dur).astype(int)
    f0_target = np.array([notes[i] for i in idx], dtype=np.float64)
    # Smooth pitch glide between notes
    win = int(0.06 * RATE)
    kernel = np.hanning(win)
    kernel /= kernel.sum()
    f0 = np.convolve(f0_target, kernel, mode="same")
    f0 *= 1.0 + 0.008 * np.sin(2 * np.pi * 5.3 * t)
    phase = 2 * np.pi * np.cumsum(f0) / RATE

    # Band-limited glottal harmonic source (smooth 1/k^1.15 roll-off)
    raw = np.zeros(n, dtype=np.float64)
    for k in range(1, 28):
        raw += np.sin(k * phase + 0.17 * k) / (k ** 1.15)

    # Syllable amplitude contour with gentle breath dips
    syl_pos = (t % note_dur) / note_dur
    env = np.sin(np.pi * np.clip(syl_pos, 0.0, 1.0)) ** 0.55
    env = 0.22 + 0.78 * env

    # Three vocal formants sculpted via clean FFT filters + smooth chest warmth (continuous studio spectrum)
    f1 = biquad_bandpass_fft(raw, 540.0, 0.85) * 1.10
    f2 = biquad_bandpass_fft(raw, 1450.0, 0.78) * 0.72
    f3 = biquad_bandpass_fft(raw, 2750.0, 0.55) * 0.36
    # Continuous smooth pink-like breathy texture filling between harmonics so spectrum reads like a real vocal
    pink = biquad_bandpass_fft(rng.standard_normal(n), 900.0, 2.6) * 0.42
    body = (f1 + f2 + f3 + pink) * env

    # Subtle top-end breath air
    air = biquad_bandpass_fft(rng.standard_normal(n), 4800.0, 1.3) * 0.04 * env
    return body + air


def make_vocal_sibilance(path: Path, length: float = 16.0) -> None:
    """Synthetic vocal melody with distinct 2.85 kHz upper-mid resonance and 6.9 kHz sibilance bursts."""
    rng = np.random.default_rng(101)
    n = int(length * RATE)
    t = np.arange(n, dtype=np.float64) / RATE
    voice = formant_voice(t, rng)

    # Periodic sharp "s" sibilance bursts between syllables (every 1.0 s, 160 ms wide)
    s_env = np.zeros(n, dtype=np.float64)
    for onset in np.arange(0.35, length - 0.2, 1.0):
        dur = 0.17
        mask = (t >= onset) & (t < onset + dur)
        u = (t[mask] - onset) / dur
        s_env[mask] = np.sin(np.pi * u) ** 1.35
    sib_noise = biquad_bandpass_fft(rng.standard_normal(n), 6950.0, 0.42)
    sib = sib_noise * s_env * 1.45

    # Resonant upper-mid vocal flare at 2.85 kHz on stressed syllables
    ring_env = 0.30 + 0.70 * (0.5 + 0.5 * np.sin(2 * np.pi * 0.5 * t - 0.7)) ** 2
    wobble = 2850.0 + 35.0 * np.sin(2 * np.pi * 2.2 * t)
    ring_ph = 2 * np.pi * np.cumsum(wobble) / RATE
    ring = (0.11 * np.sin(ring_ph) + 0.045 * biquad_bandpass_fft(rng.standard_normal(n), 2850.0, 0.16)) * ring_env

    # Subtle room micro-width (centered vocal, slight ambient spread)
    mono = voice * 0.34 + sib * 0.36 + ring * 0.42
    delay = int(0.014 * RATE)
    amb = biquad_bandpass_fft(np.roll(mono, delay), 1800.0, 1.8) * 0.11
    stereo = np.stack([mono + amb, mono - amb * 0.85], axis=1)
    write_wav24(path, stereo)


def make_full_mix_boxy(path: Path, length: float = 16.0) -> None:
    """Synthetic full-mix chord & bass groove with boxy 360 Hz buildup and bright 3.1 kHz glare swells."""
    rng = np.random.default_rng(202)
    n = int(length * RATE)
    t = np.arange(n, dtype=np.float64) / RATE

    # 4-chord progression (Am7, Fmaj7, Cmaj7, G6), 2 s per bar, 2 full cycles = 16 s
    chords = [
        (55.0, [220.0, 261.63, 329.63, 392.00]),
        (43.65, [174.61, 220.00, 261.63, 329.63]),
        (65.41, [261.63, 329.63, 392.00, 493.88]),
        (49.00, [196.00, 246.94, 293.66, 329.63]),
    ]
    left = np.zeros(n, dtype=np.float64)
    right = np.zeros(n, dtype=np.float64)

    bar_len = 2.0
    for bar in range(int(length / bar_len)):
        t0, t1 = bar * bar_len, (bar + 1) * bar_len
        m = (t >= t0) & (t < t1)
        tb = t[m] - t0
        env = np.minimum(1.0, tb / 0.04) * np.minimum(1.0, (bar_len - tb) / 0.08)
        bass_f, notes = chords[bar % len(chords)]

        # Pulsing warm bass
        pulse = 0.55 + 0.45 * np.exp(-5.0 * (tb % 0.5))
        bass = (np.sin(2 * np.pi * bass_f * tb) + 0.45 * np.sin(4 * np.pi * bass_f * tb)
                + 0.20 * np.sin(6 * np.pi * bass_f * tb)) * pulse * env * 0.24
        left[m] += bass
        right[m] += bass

        # Warm stereo pad chords with slight L/R detune
        for j, f in enumerate(notes):
            det = 1.0 + 0.003 * (1 if j % 2 == 0 else -1)
            pad_l = (np.sin(2 * np.pi * f * tb) + 0.35 * np.sin(4 * np.pi * f * tb)
                     + 0.14 * np.sin(6 * np.pi * f * tb)) * 0.075 * env
            pad_r = (np.sin(2 * np.pi * f * det * tb + 0.4) + 0.35 * np.sin(4 * np.pi * f * det * tb + 0.4)
                     + 0.14 * np.sin(6 * np.pi * f * det * tb + 0.4)) * 0.075 * env
            left[m] += pad_l
            right[m] += pad_r

    # Soft rhythmic groove: kick on beats, gentle snare/hat pulse
    beat_t = t % 0.5
    kick = np.sin(2 * np.pi * (55.0 + 90.0 * np.exp(-32.0 * beat_t)) * beat_t) * np.exp(-14.0 * beat_t) * 0.22
    hat_t = (t + 0.25) % 0.5
    hat = biquad_bandpass_fft(rng.standard_normal(n), 9200.0, 0.7) * np.exp(-26.0 * hat_t) * 0.28
    left += kick + hat * 0.9
    right += kick + hat * 1.1

    # Boxy 360 Hz buildup swelling in low bars + harsh 3.1 kHz upper-mid glare swelling in bright bars
    box_sw = 0.45 + 0.55 * (0.5 + 0.5 * np.sin(2 * np.pi * 0.25 * t))
    glare_sw = 0.35 + 0.65 * (0.5 - 0.5 * np.sin(2 * np.pi * 0.25 * t))
    boxy = biquad_bandpass_fft(rng.standard_normal(n), 360.0, 0.65) * box_sw * 0.70
    glare = biquad_bandpass_fft(rng.standard_normal(n), 3100.0, 0.70) * glare_sw * 0.58
    left += boxy + glare * 0.95
    right += boxy + glare * 1.05

    write_wav24(path, np.stack([left, right], axis=1))


def make_wide_stereo_band(path: Path, length: float = 16.0) -> None:
    """Stereo mix with crowded Mid around 2.2 kHz and lush wide Side shimmer + bright wide hi-hats."""
    rng = np.random.default_rng(303)
    n = int(length * RATE)
    t = np.arange(n, dtype=np.float64) / RATE

    # Mid: warm centered bass + prominent centered 2.2 kHz vocal/lead presence
    bass = (np.sin(2 * np.pi * 73.42 * t) + 0.4 * np.sin(2 * np.pi * 146.83 * t)) * (0.6 + 0.4 * np.exp(-4.0 * (t % 0.5))) * 0.20
    lead_env = 0.55 + 0.45 * np.sin(2 * np.pi * 0.75 * t)
    lead_body = formant_voice(t, rng) * 0.28
    mid_crowd = biquad_bandpass_fft(rng.standard_normal(n), 2200.0, 0.55) * lead_env * 0.62
    mid_crowd += 0.08 * np.sin(2 * np.pi * 2180.0 * t) * lead_env
    mid = bass + lead_body + mid_crowd

    # Side: rich stereo synth shimmer across 600-4500 Hz + crisp bright wide hats at 7.6 kHz
    chord_freqs = [293.66, 440.0, 587.33, 880.0, 1318.5, 1760.0, 2637.0]
    side_pad = np.zeros(n, dtype=np.float64)
    for j, f in enumerate(chord_freqs):
        side_pad += np.sin(2 * np.pi * f * t + 0.9 * j) * (0.045 / (1.0 + 0.18 * j))
    side_pad *= 0.65 + 0.35 * np.sin(2 * np.pi * 0.35 * t + 1.1)
    side_shimmer = biquad_bandpass_fft(rng.standard_normal(n), 2400.0, 1.3) * 0.24
    hat_env = np.exp(-16.0 * (t % 0.25)) * (0.5 + 0.5 * ((np.floor(t / 0.25) % 2) == 0))
    wide_hats = biquad_bandpass_fft(rng.standard_normal(n), 7600.0, 0.48) * (0.30 + 0.95 * hat_env) * 0.72
    side = side_pad + side_shimmer + wide_hats

    stereo = np.stack([mid + side, mid - side], axis=1)
    write_wav24(path, stereo)


def make_sharpness_band(path: Path, length: float = 16.0) -> None:
    """Warm chord bed with a distinct shimmering 3.2 kHz resonance next to rich mid-range harmonics."""
    rng = np.random.default_rng(404)
    n = int(length * RATE)
    t = np.arange(n, dtype=np.float64) / RATE

    # Lush warm harmonic bed across 150 Hz - 6 kHz
    bed_freqs = [130.81, 196.0, 261.63, 329.63, 392.0, 523.25, 659.25, 987.77, 1567.98, 2217.46, 4434.92]
    bed_l = np.zeros(n, dtype=np.float64)
    bed_r = np.zeros(n, dtype=np.float64)
    swell = 0.65 + 0.35 * np.sin(2 * np.pi * 0.4 * t)
    for j, f in enumerate(bed_freqs):
        w = 0.085 / (1.0 + 0.22 * j)
        bed_l += np.sin(2 * np.pi * f * t + 0.3 * j) * w
        bed_r += np.sin(2 * np.pi * f * 1.0025 * t + 0.8 * j) * w
    bed_l *= swell
    bed_r *= swell
    warm_tex = biquad_bandpass_fft(rng.standard_normal(n), 2100.0, 1.7) * 0.28
    bed_l += warm_tex
    bed_r += np.roll(warm_tex, 180)

    # Distinct organic 3.2 kHz resonant ring (gentle vibrato + pulsing envelope)
    ring_f = 3200.0 + 28.0 * np.sin(2 * np.pi * 3.1 * t)
    ring_ph = 2 * np.pi * np.cumsum(ring_f) / RATE
    ring_env = 0.55 + 0.45 * np.sin(2 * np.pi * 0.65 * t + 0.4)
    ring = (0.20 * np.sin(ring_ph) + 0.06 * biquad_bandpass_fft(rng.standard_normal(n), 3200.0, 0.10)) * ring_env

    stereo = np.stack([bed_l + ring, bed_r + ring], axis=1)
    write_wav24(path, stereo)


def make_bright_top(path: Path, length: float = 16.0) -> None:
    """Chords and noise with a bright, breathing top end and two notes that ring in it at 4.7 and 8.2 kHz."""
    rng = np.random.default_rng(505)
    n = int(length * RATE)
    t = np.arange(n, dtype=np.float64) / RATE
    chord = sum(np.sin(2 * np.pi * f * t + f) / (1 + 0.3 * j) for j, f in enumerate((98.0, 196.0, 246.9, 293.7, 392.0, 587.3, 987.8))) * 0.05
    hit = 0.35 + 0.65 * np.exp(-5.0 * (t % 0.5))
    swell = 0.55 + 0.45 * np.sin(2 * np.pi * 0.4 * t)
    body = biquad_bandpass_fft(rng.standard_normal(n), 900.0, 3.6) * 0.30
    top = (biquad_bandpass_fft(rng.standard_normal(n), 6500.0, 2.2) * 0.16 * hit)
    ring = (0.10 * np.sin(2 * np.pi * 4700 * t) + 0.075 * np.sin(2 * np.pi * 9500 * t)) * swell
    mono = chord + body + top + ring
    write_wav24(path, np.stack([mono, mono], axis=1))


def make_deep_low(path: Path, length: float = 16.0) -> None:
    """A bass note that booms at 95 Hz, with rumble under it and quiet chords above."""
    rng = np.random.default_rng(606)
    n = int(length * RATE)
    t = np.arange(n, dtype=np.float64) / RATE
    boom = 0.30 * np.sin(2 * np.pi * 95 * t) * (0.6 + 0.4 * np.sin(2 * np.pi * 0.5 * t))
    rumble = biquad_bandpass_fft(rng.standard_normal(n), 40.0, 2.4) * 2.2
    body = biquad_bandpass_fft(rng.standard_normal(n), 700.0, 4.0) * 0.30
    chord = sum(np.sin(2 * np.pi * f * t + f) / (1 + 0.4 * j) for j, f in enumerate((196.0, 293.7, 392.0, 587.3, 880.0))) * 0.03
    mono = boom + rumble + body + chord
    write_wav24(path, np.stack([mono, mono], axis=1))


# ------------------------------------------------------------------ private REAPER rig
def stop_proc(p: subprocess.Popen | None) -> None:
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


class DemoRig:
    def __init__(self, work: Path, reaper: str, xvfb: str, fmt: str, vst3: Path | None, clap: Path | None, jsfx: Path | None):
        self.work = work.resolve()
        self.reaper, self.xvfb, self.fmt = reaper, xvfb, fmt
        shutil.rmtree(self.work, ignore_errors=True)
        self.profile = self.work / "profile"
        self.home = self.work / "home"
        self.cmd = self.work / "cmd"
        self.media = self.work / "media"
        for d in (self.profile / "Effects", self.home / ".config", self.work / "vst3", self.work / "clap", self.work / "peaks", self.media):
            d.mkdir(parents=True)
        (self.profile / "Effects" / "DemoWarmSatPresence.jsfx").write_text(DEMO_SAT_JSFX + "\n", encoding="utf-8")
        (self.work / "server.lua").write_text(SERVER_LUA + "\n", encoding="utf-8")
        if jsfx:
            shutil.copy2(jsfx, self.profile / "Effects" / "Spectral Flex Shaper.jsfx")
        if vst3:
            shutil.copytree(vst3, self.work / "vst3" / vst3.name)
        if clap:
            shutil.copy2(clap, self.work / "clap" / clap.name)
        (self.profile / "reaper.ini").write_text(
            "[reaper]\nlinux_audio_mode=2\nloadlastproj=0\nsplashscreen=0\nrenderclosewhendone=4\nundomask=127\n"
            f"vstpath={self.work}/vst3\nclap_path_linux-x86_64={self.work}/clap\naltpeaks=1\naltpeakspath={self.work}/peaks\n"
            "\n[audioconfig]\naudiodev=dummy\nmode=0\n",
            encoding="utf-8",
        )
        self.display = ""
        self.x: subprocess.Popen | None = None
        self.p: subprocess.Popen | None = None
        self.n = 1

    def __enter__(self):
        r, w = os.pipe()
        with open(self.work / "xvfb.log", "ab") as log:
            self.x = subprocess.Popen(
                [self.xvfb, "-displayfd", str(w), "-screen", "0", "2560x1500x24", "-nolisten", "tcp", "-noreset"],
                pass_fds=(w,), stdout=log, stderr=log, start_new_session=True,
            )
        os.close(w)
        with os.fdopen(r) as f:
            num = f.readline().strip()
        if not num.isdigit():
            raise RuntimeError(f"Xvfb failed to start; see {self.work / 'xvfb.log'}")
        self.display = ":" + num
        if shutil.which("xsetroot"):
            subprocess.run(["xsetroot", "-cursor_name", "left_ptr"], env=self.env(), check=False)
        self.launch()
        return self

    def __exit__(self, *_):
        stop_proc(self.p)
        stop_proc(self.x)

    def env(self) -> dict[str, str]:
        e = {k: v for k, v in os.environ.items() if k not in DROP_ENV}
        e.update(
            DISPLAY=self.display,
            HOME=str(self.home),
            XDG_CONFIG_HOME=str(self.home / ".config"),
            XDG_DATA_HOME=str(self.home / ".local/share"),
            XDG_CACHE_HOME=str(self.home / ".cache"),
            CAPTURE_CMD_DIR=str(self.cmd),
            LC_ALL="C.UTF-8",
            XCURSOR_THEME="Adwaita",
            XCURSOR_PATH="/usr/share/icons",
            XCURSOR_SIZE="28",
        )
        return e

    def launch(self) -> None:
        shutil.rmtree(self.cmd, ignore_errors=True)
        self.cmd.mkdir()
        self.n = 1
        with open(self.work / "reaper.log", "a", encoding="utf-8") as log:
            self.p = subprocess.Popen(
                [self.reaper, "-newinst", "-nosplash", "-cfgfile", str(self.profile / "reaper.ini"), str(self.work / "server.lua")],
                cwd=self.work, env=self.env(), stdout=log, stderr=log, start_new_session=True,
            )
        self.lua("return 1", timeout=60)

    def lua(self, code: str, timeout: float = 60.0):
        (self.cmd / "new").write_text(code, encoding="utf-8")
        os.rename(self.cmd / "new", self.cmd / f"{self.n}.lua")
        ans = self.cmd / f"{self.n}.json"
        self.n += 1
        t0 = time.monotonic()
        while not ans.exists():
            if self.p and self.p.poll() is not None:
                raise RuntimeError(f"REAPER exited early ({self.p.returncode}) running: {code[:140]}")
            if time.monotonic() - t0 > timeout:
                raise RuntimeError(f"REAPER Lua timed out; windows: {self.windows()}")
            time.sleep(0.02)
        res = json.loads(ans.read_text(encoding="utf-8"))
        if not res.get("ok"):
            raise RuntimeError(f"Lua error: {res.get('res')}")
        return res.get("res")

    def xdo(self, *args) -> list[str]:
        return subprocess.run(
            ["xdotool", *map(str, args)], env=self.env(), capture_output=True, text=True, timeout=20, check=False
        ).stdout.split()

    def windows(self) -> list[str]:
        return [" ".join(self.xdo("getwindowname", i)) for i in self.xdo("search", "--onlyvisible", "--name", ".")[:20]]

    def window(self, pattern: str, timeout: float = 15.0) -> str:
        t0 = time.monotonic()
        while True:
            ids = self.xdo("search", "--onlyvisible", "--name", pattern)
            if ids:
                return ids[0]
            if time.monotonic() - t0 > timeout:
                raise RuntimeError(f"window matching {pattern!r} not found; visible: {self.windows()}")
            time.sleep(0.1)

    def shot(self, wid: str) -> np.ndarray:
        raw = subprocess.run(["xwd", "-silent", "-id", wid], env=self.env(), capture_output=True, check=True, timeout=20).stdout
        head = np.frombuffer(raw[:100], ">u4")
        size, width, height, bits, line, colours = (int(head[i]) for i in (0, 4, 5, 11, 12, 19))
        pixels = np.frombuffer(raw[size + colours * 12 :], np.uint8)[: line * height].reshape(height, line)
        return pixels[:, : width * bits // 8].reshape(height, width, bits // 8)[:, :, 2::-1].copy()

    def fx_name(self) -> str:
        return {
            "vst3": "VST3:Spectral Temper (Babinci)",
            "clap": "CLAP:Spectral Temper (Babinci)",
            "jsfx": "JS:Spectral Temper",
        }[self.fmt]

    def fx_win_pattern(self) -> str:
        return {"vst3": "^VST3: Spectral Temper", "clap": "^CLAP: Spectral Temper", "jsfx": "^JS: Spectral Temper"}[self.fmt]

    def set_params(self, track_idx: int, fx_idx: int, params: dict[int, float]) -> None:
        lines = [f"local t = reaper.GetTrack(0, {track_idx})"]
        for idx, val in params.items():
            lo, hi = PARAM_RANGES[idx]
            if self.fmt == "jsfx":
                lines.append(f"reaper.TrackFX_SetParam(t, {fx_idx}, {idx}, {val:.6f})")
            else:
                norm = max(0.0, min(1.0, (val - lo) / (hi - lo)))
                lines.append(f"reaper.TrackFX_SetParamNormalized(t, {fx_idx}, {idx}, {norm:.12f})")
        self.lua("\n".join(lines))

    def get_param(self, track_idx: int, fx_idx: int, idx: int) -> float:
        lo, hi = PARAM_RANGES[idx]
        if self.fmt == "jsfx":
            return float(self.lua(f"return (reaper.TrackFX_GetParam(reaper.GetTrack(0,{track_idx}),{fx_idx},{idx}))"))
        norm = float(self.lua(f"return reaper.TrackFX_GetParamNormalized(reaper.GetTrack(0,{track_idx}),{fx_idx},{idx})"))
        return lo + norm * (hi - lo)

    def clear_all_points_dict(self) -> dict[int, float]:
        d: dict[int, float] = {
            0: 60.0, 1: 4.0, 2: 50.0, 3: 35.0, 4: 100.0, 5: 0.0, 6: 85.0, 7: 50.0,
            10: 60.0, 11: 60.0, 12: 6.0, 13: 18.0, 14: 100.0, 15: 0.0, 16: 0.0, 17: 1.0,
            18: 800.0, 19: 250.0, 20: 20.0, 21: 20000.0, 22: 0.0, 151: 1.0, 152: 0.0, 185: 0.0,
        }
        for i in range(32):
            d[23 + 4 * i] = 0.0
            d[153 + i] = 100.0
            d[186 + i] = shape_code(0)
            d[218 + i] = 0.0
        return d

    def load_scene_project(self, wav_path: Path, fx_chain: list[str], show_fx_idx: int = 0, length: float = 16.0, gain_db: float = 0.0) -> tuple[str, int, int]:
        """Build a clean single-track project with looping synthetic audio and open the target FX editor."""
        fx_adds = "\n".join(
            f'local fx{i} = reaper.TrackFX_AddByName(t, "{name}", false, -1)\n'
            f'if fx{i} < 0 then error("could not load {name}") end'
            for i, name in enumerate(fx_chain)
        )
        self.lua(
            f"""
            reaper.OnStopButton()
            for i = reaper.CountTracks(0) - 1, 0, -1 do
              local old = reaper.GetTrack(0, i)
              for fx = 0, reaper.TrackFX_GetCount(old) - 1 do
                reaper.TrackFX_Show(old, fx, 2)
              end
              reaper.DeleteTrack(old)
            end
            reaper.GetSetProjectInfo(0, "PROJECT_SRATE", {RATE}, true)
            reaper.GetSetProjectInfo(0, "PROJECT_SRATE_USE", 1, true)
            reaper.InsertTrackAtIndex(0, true)
            local t = reaper.GetTrack(0, 0)
            reaper.SetOnlyTrackSelected(t)
            reaper.SetEditCurPos(0, false, false)
            reaper.InsertMedia("{wav_path}", 0)
            reaper.SetMediaItemInfo_Value(reaper.GetTrackMediaItem(t, 0), "D_VOL", {10 ** (gain_db / 20):.6f})
            {fx_adds}
            reaper.GetSet_LoopTimeRange(true, true, 0.0, {length}, false)
            reaper.GetSetRepeat(1)
            reaper.SetEditCurPos(0, false, false)
            reaper.TrackFX_Show(t, {show_fx_idx}, 3)
            """,
            timeout=90.0,
        )
        wid = self.window(self.fx_win_pattern(), timeout=20.0)
        self.xdo("windowmove", wid, 0, 0)
        self.xdo("windowactivate", "--sync", wid)
        time.sleep(0.35)
        geo = dict(p.split("=") for p in self.xdo("getwindowgeometry", "--shell", wid))
        ox = int(geo["X"])
        oy = int(geo["Y"]) + int(geo["HEIGHT"]) - H
        return wid, ox, oy

    def detect_header_buttons(self, wid: str) -> dict[str, tuple[int, int]]:
        """Auto-detect exact center (x, y) of Delta and Bypass pills across beta.13 and beta.14+ layouts."""
        img = self.shot(wid)[-H:, :W]
        # Scan header pill row y=22 for non-ground pixels (#0F1217 ground is RGB 15,18,23)
        row = img[22, :, :]
        is_pill = (np.abs(row.astype(int) - np.array([15, 18, 23])).sum(axis=1)) > 12
        runs: list[tuple[int, int]] = []
        in_run, start = False, 0
        for x in range(W):
            if is_pill[x] and not in_run:
                in_run, start = True, x
            elif not is_pill[x] and in_run:
                in_run = False
                if x - start >= 18:
                    runs.append((start, x - 1))
        if in_run and W - start >= 18:
            runs.append((start, W - 1))
        # Rightmost pill is '?'; check if an 'Updates' pill sits between '?' and 'Advanced'
        right_pills = [r for r in runs if r[0] > 700]
        # Expected right-to-left:
        # beta.13: [..., Delta, Bypass, Advanced, ?]
        # beta.14+: [..., Delta, Bypass, Advanced, Updates, ?]
        if len(right_pills) >= 5:
            # Check gap/widths: if second-from-right is Updates (width 24..85), Advanced is -3, Bypass -4, Delta -5
            second_w = right_pills[-2][1] - right_pills[-2][0]
            if len(right_pills) >= 5 and second_w < 84 and right_pills[-3][1] - right_pills[-3][0] >= 70:
                byp = right_pills[-4]
                delta = right_pills[-5]
                return {
                    "bypass": ((byp[0] + byp[1]) // 2, 22),
                    "delta": ((delta[0] + delta[1]) // 2, 22),
                }
        if len(right_pills) >= 4:
            byp = right_pills[-3]
            delta = right_pills[-4]
            return {
                "bypass": ((byp[0] + byp[1]) // 2, 22),
                "delta": ((delta[0] + delta[1]) // 2, 22),
            }
        # Fallback to exact beta.13 coordinates
        return {"bypass": (937, 22), "delta": (865, 22)}

    def move_smooth(self, ox: int, oy: int, p0: tuple[float, float], p1: tuple[float, float], duration: float, steps: int = 24) -> None:
        dt = duration / max(1, steps)
        for i in range(1, steps + 1):
            u = i / steps
            # Smooth cubic ease-in-out
            e = 3 * u * u - 2 * u * u * u
            x = int(round(ox + p0[0] + (p1[0] - p0[0]) * e))
            y = int(round(oy + p0[1] + (p1[1] - p0[1]) * e))
            self.xdo("mousemove", x, y)
            time.sleep(dt)

    def drag_smooth(self, ox: int, oy: int, p0: tuple[float, float], p1: tuple[float, float], duration: float, steps: int = 28) -> None:
        self.xdo("mousemove", int(round(ox + p0[0])), int(round(oy + p0[1])))
        time.sleep(0.06)
        self.xdo("mousedown", 1)
        time.sleep(0.06)
        self.move_smooth(ox, oy, p0, p1, duration, steps)
        time.sleep(0.06)
        self.xdo("mouseup", 1)

    def click_at(self, ox: int, oy: int, pt: tuple[float, float]) -> None:
        self.xdo("mousemove", int(round(ox + pt[0])), int(round(oy + pt[1])))
        time.sleep(0.05)
        self.xdo("click", 1)

    def double_click_at(self, ox: int, oy: int, pt: tuple[float, float]) -> None:
        self.xdo("mousemove", int(round(ox + pt[0])), int(round(oy + pt[1])))
        time.sleep(0.05)
        self.xdo("click", 1)
        time.sleep(0.11)
        self.xdo("click", 1)

    def wheel_at(self, ox: int, oy: int, pt: tuple[float, float], clicks: int, up: bool = True) -> None:
        self.xdo("mousemove", int(round(ox + pt[0])), int(round(oy + pt[1])))
        time.sleep(0.05)
        btn = 4 if up else 5
        for _ in range(clicks):
            self.xdo("click", btn)
            time.sleep(0.09)

    def start_record(self, raw_mkv: Path, ox: int, oy: int, fps: int = 24) -> subprocess.Popen:
        cmd = [
            "ffmpeg", "-y", "-loglevel", "error",
            "-f", "x11grab", "-framerate", str(fps), "-draw_mouse", "1",
            "-video_size", f"{W}x{H}",
            "-i", f"{self.display}+{ox},{oy}",
            "-c:v", "libx264", "-preset", "ultrafast", "-crf", "12", "-pix_fmt", "yuv444p",
            str(raw_mkv),
        ]
        return subprocess.Popen(cmd, env=self.env(), stdin=subprocess.PIPE, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)

    def stop_record(self, proc: subprocess.Popen) -> None:
        if proc.poll() is None:
            try:
                if proc.stdin:
                    proc.stdin.write(b"q\n")
                    proc.stdin.flush()
                proc.wait(timeout=15)
            except Exception:
                proc.terminate()
                proc.wait(timeout=10)
        if proc.returncode not in (0, None):
            err = proc.stderr.read().decode("utf-8", errors="replace") if proc.stderr else ""
            raise RuntimeError(f"ffmpeg x11grab failed ({proc.returncode}): {err}")

    def render_track_wav(self, out_wav: Path, start_s: float = 0.0, end_s: float = 7.0) -> None:
        out_dir = out_wav.parent
        out_dir.mkdir(parents=True, exist_ok=True)
        fmt = base64.b64encode(b"evaw" + struct.pack("<I", 64)).decode()
        self.lua(
            f"""
            reaper.OnStopButton()
            local function n(k, v) reaper.GetSetProjectInfo(0, k, v, true) end
            local function s(k, v) reaper.GetSetProjectInfo_String(0, k, v, true) end
            reaper.Main_OnCommand(40297, 0)
            reaper.SetTrackSelected(reaper.GetTrack(0, 0), true)
            n("PROJECT_SRATE", {RATE})
            n("RENDER_SETTINGS", 3)
            n("RENDER_BOUNDSFLAG", 0)
            n("RENDER_STARTPOS", {start_s})
            n("RENDER_ENDPOS", {end_s})
            n("RENDER_SRATE", {RATE})
            n("RENDER_CHANNELS", 2)
            n("RENDER_TAILFLAG", 0)
            n("RENDER_DITHER", 0)
            n("RENDER_ADDTOPROJ", 0)
            n("RENDER_NORMALIZE", 0)
            s("RENDER_FILE", "{out_dir}")
            s("RENDER_PATTERN", "{out_wav.stem}")
            s("RENDER_FORMAT", "{fmt}")
            reaper.Main_OnCommand(42230, 0)
            """,
            timeout=120.0,
        )
        if not out_wav.exists():
            raise RuntimeError(f"expected rendered WAV at {out_wav}")


# ------------------------------------------------------------------ encoding & audio matching
def encode_deliverables(
    raw_mkv: Path,
    out_dir: Path,
    name: str,
    poster_time: float,
    hero_gif: Path | None = None,
    anim_webp_dir: Path | None = None,
) -> dict:
    mp4 = out_dir / f"{name}.mp4"
    webm = out_dir / f"{name}.webm"
    poster = out_dir / f"{name}.webp"

    subprocess.run(
        [
            "ffmpeg", "-y", "-loglevel", "error", "-i", str(raw_mkv),
            "-an", "-c:v", "libx264", "-profile:v", "high", "-level", "4.1",
            "-pix_fmt", "yuv420p", "-crf", "24", "-preset", "slow", "-movflags", "+faststart",
            str(mp4),
        ],
        check=True,
    )
    subprocess.run(
        [
            "ffmpeg", "-y", "-loglevel", "error", "-i", str(raw_mkv),
            "-an", "-c:v", "libvpx-vp9", "-crf", "34", "-b:v", "0",
            "-pix_fmt", "yuv420p", "-row-mt", "1", "-deadline", "good", "-cpu-used", "2",
            str(webm),
        ],
        check=True,
    )
    subprocess.run(
        [
            "ffmpeg", "-y", "-loglevel", "error", "-ss", f"{poster_time:.2f}", "-i", str(raw_mkv),
            "-frames:v", "1", "-c:v", "libwebp", "-quality", "86",
            str(poster),
        ],
        check=True,
    )

    dur_txt = subprocess.run(
        ["ffprobe", "-v", "error", "-show_entries", "format=duration", "-of", "default=nw=1:nk=1", str(mp4)],
        capture_output=True, text=True, check=True,
    ).stdout.strip()
    info = {
        "name": name,
        "duration_s": round(float(dur_txt), 2),
        "mp4_bytes": mp4.stat().st_size,
        "webm_bytes": webm.stat().st_size,
        "poster_bytes": poster.stat().st_size,
    }

    if anim_webp_dir is not None:
        anim_webp_dir.mkdir(parents=True, exist_ok=True)
        anim_webp = anim_webp_dir / f"{name}.webp"
        subprocess.run(
            [
                "ffmpeg", "-y", "-loglevel", "error", "-i", str(raw_mkv),
                "-an", "-vf", "fps=10,scale=800:-1:flags=lanczos",
                "-c:v", "libwebp_anim", "-lossless", "0", "-compression_level", "6",
                "-q:v", "72", "-loop", "0", "-preset", "drawing",
                str(anim_webp),
            ],
            check=True,
        )
        info["anim_webp_bytes"] = anim_webp.stat().st_size

    if hero_gif is not None:
        hero_gif.parent.mkdir(parents=True, exist_ok=True)
        pal = raw_mkv.with_suffix(".palette.png")
        vf_scale = "fps=8,scale=720:-1:flags=lanczos"
        subprocess.run(
            ["ffmpeg", "-y", "-loglevel", "error", "-i", str(raw_mkv), "-vf", f"{vf_scale},palettegen=max_colors=80:stats_mode=diff", str(pal)],
            check=True,
        )
        subprocess.run(
            [
                "ffmpeg", "-y", "-loglevel", "error", "-i", str(raw_mkv), "-i", str(pal),
                "-lavfi", f"{vf_scale} [x]; [x][1:v] paletteuse=dither=bayer:bayer_scale=4:diff_mode=rectangle",
                "-loop", "0", str(hero_gif),
            ],
            check=True,
        )
        pal.unlink(missing_ok=True)
        info["gif_bytes"] = hero_gif.stat().st_size
    return info


def export_matched_audio(before_wav: Path, after_wav: Path, out_dir: Path, name: str) -> dict:
    """Loudness-match (RMS) Before/After renders with short smooth fades and export compact MP3s."""
    b, rate = read_wav_float(before_wav)
    a, _ = read_wav_float(after_wav)
    # Trim 0.5 s pre-roll so envelopes are settled, keep 6.0 s phrase
    s0, s1 = int(0.5 * rate), min(len(b), len(a), int(6.5 * rate))
    b, a = b[s0:s1].copy(), a[s0:s1].copy()
    rms_b = float(np.sqrt(np.mean(b ** 2))) + 1e-12
    rms_a = float(np.sqrt(np.mean(a ** 2))) + 1e-12
    a *= rms_b / rms_a
    # Gentle shared peak headroom check (-1.5 dBFS ceiling)
    peak = max(float(np.max(np.abs(b))), float(np.max(np.abs(a))), 1e-12)
    scale = min(1.0, 0.84 / peak)
    b *= scale
    a *= scale
    # 25 ms fade-in / fade-out
    fade = int(0.025 * rate)
    ramp = np.linspace(0.0, 1.0, fade)[:, None]
    for arr in (b, a):
        arr[:fade] *= ramp
        arr[-fade:] *= ramp[::-1]

    diff_db = 20.0 * math.log10(float(np.sqrt(np.mean((a - b) ** 2))) / (rms_b * scale) + 1e-12)
    out = {}
    for label, arr in (("before", b), ("after", a)):
        tmp_wav = before_wav.parent / f"{name}-{label}-matched.wav"
        write_wav24(tmp_wav, arr, rate)
        mp3 = out_dir / f"{name}-{label}.mp3"
        subprocess.run(
            ["ffmpeg", "-y", "-loglevel", "error", "-i", str(tmp_wav), "-c:a", "libmp3lame", "-b:a", "192k", str(mp3)],
            check=True,
        )
        out[f"{label}_mp3_bytes"] = mp3.stat().st_size
    out["delta_vs_rms_db"] = round(diff_db, 2)
    return out


# ------------------------------------------------------------------ the use-case scenes
def capture_drag_and_drop(
    rig: DemoRig, out_dir: Path, raw_dir: Path, hero_gif: Path | None, anim_webp_dir: Path | None = None
) -> dict:
    """Scene 1 (Hero): click on what you see, drag down, solo-listen via headphone pill, hear it calm."""
    wav = rig.media / "vocal_sibilance.wav"
    wid, ox, oy = rig.load_scene_project(wav, [rig.fx_name()], 0)
    params = rig.clear_all_points_dict()
    params.update({0: 62.0, 1: 17.5, 2: 45.0, 3: 30.0, 7: 60.0, 13: 14.0})
    rig.set_params(0, 0, params)
    rig.lua("reaper.SetEditCurPos(0.0, false, true) reaper.OnPlayButton()")
    time.sleep(1.4)  # let spectrum & held peaks build cleanly

    raw = raw_dir / "drag-and-drop.mkv"
    p_start = (420, 220)
    rig.xdo("mousemove", ox + p_start[0], oy + p_start[1])
    rec = rig.start_record(raw, ox, oy)
    try:
        time.sleep(0.85)
        # Glide to 2.85 kHz on the gold trigger line (+17.5 dB) and double-click to drop a point
        p_peak = (x_at(2850), guard_y(17.5))
        rig.move_smooth(ox, oy, p_start, p_peak, 0.70, steps=20)
        rig.double_click_at(ox, oy, p_peak)
        time.sleep(0.25)
        # Drag the new point down smoothly to tame the 2.85 kHz resonance (-21 dB offset -> total -3.5 dB)
        p_tamed = (x_at(2850), guard_y(-3.5))
        rig.drag_smooth(ox, oy, p_peak, p_tamed, 1.15, steps=24)
        time.sleep(0.60)
        # Click the headphone Listen pill right below the selected point (mint highlight!)
        p_listen = pt_listen_center(2850, -3.5)
        rig.move_smooth(ox, oy, p_tamed, p_listen, 0.35, steps=14)
        rig.click_at(ox, oy, p_listen)
        time.sleep(0.45)
        # Sweep gently while listening so the user sees live audition while dragging
        p_sweep1 = (x_at(2500), guard_y(-4.0))
        p_sweep2 = (x_at(2860), guard_y(-4.5))
        rig.move_smooth(ox, oy, p_listen, p_tamed, 0.25, steps=10)
        rig.drag_smooth(ox, oy, p_tamed, p_sweep1, 0.55, steps=16)
        rig.drag_smooth(ox, oy, p_sweep1, p_sweep2, 0.65, steps=18)
        # Toggle Listen off via the updated headphone pill position
        p_listen2 = pt_listen_center(2860, -4.5)
        rig.move_smooth(ox, oy, p_sweep2, p_listen2, 0.30, steps=12)
        rig.click_at(ox, oy, p_listen2)
        # Park cursor calmly away so the shaped vocal and coral curtain breathe clearly
        rig.move_smooth(ox, oy, p_listen2, (185, 195), 0.45, steps=14)
        time.sleep(1.35)
    finally:
        rig.stop_record(rec)
        rig.lua("reaper.OnStopButton()")

    return encode_deliverables(raw, out_dir, "drag-and-drop", poster_time=7.8, hero_gif=hero_gif, anim_webp_dir=anim_webp_dir)


def capture_de_essing(
    rig: DemoRig, out_dir: Path, raw_dir: Path, with_audio: bool, shots_dir: Path | None, anim_webp_dir: Path | None = None
) -> dict:
    """Scene 2: vocal de-essing on 6.9 kHz sibilance bursts + brief Delta check."""
    wav = rig.media / "vocal_sibilance.wav"
    wid, ox, oy = rig.load_scene_project(wav, [rig.fx_name()], 0)
    params = rig.clear_all_points_dict()
    params.update({
        0: 68.0, 1: 18.0, 2: 22.0, 3: 20.0, 7: 72.0, 13: 14.0, 185: 5.0,
        23: 1.0, 24: 6950.0, 25: -2.0, 26: 1.5, 153: 115.0,
    })
    rig.set_params(0, 0, params)
    hdr = rig.detect_header_buttons(wid)
    rig.lua("reaper.SetEditCurPos(0.0, false, true) reaper.OnPlayButton()")
    time.sleep(1.2)

    raw = raw_dir / "de-essing.mkv"
    p_home = (520, 240)
    p_ess0 = (x_at(6950), guard_y(16.0))
    p_ess1 = (x_at(6950), guard_y(-5.5))
    rig.xdo("mousemove", ox + p_home[0], oy + p_home[1])
    rec = rig.start_record(raw, ox, oy)
    try:
        time.sleep(0.70)
        rig.move_smooth(ox, oy, p_home, p_ess0, 0.60, steps=18)
        rig.drag_smooth(ox, oy, p_ess0, p_ess1, 1.15, steps=24)
        # Tighten Q slightly with mouse wheel
        rig.wheel_at(ox, oy, p_ess1, 3, up=True)
        time.sleep(1.45)
        # Toggle Delta so the viewer sees ONLY the caught sibilance bursts
        rig.move_smooth(ox, oy, p_ess1, hdr["delta"], 0.55, steps=16)
        rig.click_at(ox, oy, hdr["delta"])
        time.sleep(1.95)
        rig.click_at(ox, oy, hdr["delta"])
        rig.move_smooth(ox, oy, hdr["delta"], (210, 210), 0.45, steps=14)
        time.sleep(1.15)
    finally:
        rig.stop_record(rec)
        rig.lua("reaper.OnStopButton()")

    info = encode_deliverables(raw, out_dir, "de-essing", poster_time=3.6, anim_webp_dir=anim_webp_dir)
    if with_audio:
        after_wav = raw_dir / "de-essing-after.wav"
        before_wav = raw_dir / "de-essing-before.wav"
        rig.render_track_wav(after_wav)
        rig.lua("reaper.TrackFX_SetEnabled(reaper.GetTrack(0, 0), 0, false)")
        rig.render_track_wav(before_wav)
        info["audio"] = export_matched_audio(before_wav, after_wav, out_dir, "de-essing")
    return info


def capture_mix_balance(rig: DemoRig, out_dir: Path, raw_dir: Path, shots_dir: Path | None, anim_webp_dir: Path | None) -> dict:
    """Balance of a full mix: two wide points and Canopy, a few dB, letting go in the quieter bars."""
    wid, ox, oy = rig.load_scene_project(rig.media / "mix.wav", [rig.fx_name()], 0, rig.mix_length)
    params = rig.clear_all_points_dict()
    params.update({0: 100.0, 1: 26.0, 2: 62.0, 3: 0.0, 7: 30.0, 13: 4.0, 282: 1.0,
                   23: 1.0, 24: 260.0, 25: 0.0, 26: 0.7, 27: 1.0, 28: 3200.0, 29: 0.0, 30: 0.7})
    rig.set_params(0, 0, params)
    play_from(rig, 0.0, 1.8)
    raw = raw_dir / "mix-balance.mkv"
    a0, a1, b0, b1 = ((x_at(f), guard_y(v)) for f, v in ((260, 26.0), (260, -5.0), (3200, 26.0), (3200, -6.0)))
    rig.xdo("mousemove", ox + 420, oy + 330)
    rec = rig.start_record(raw, ox, oy)
    try:
        time.sleep(0.5)
        rig.move_smooth(ox, oy, (420, 330), a0, 0.45, steps=14)
        rig.drag_smooth(ox, oy, a0, a1, 1.3, steps=30)
        time.sleep(0.7)
        rig.move_smooth(ox, oy, a1, b0, 0.6, steps=16)
        rig.drag_smooth(ox, oy, b0, b1, 1.3, steps=30)
        time.sleep(0.3)
        rig.move_smooth(ox, oy, b1, (560, 480), 0.4, steps=12)
        time.sleep(2.0)
    finally:
        rig.stop_record(rec)
        rig.lua("reaper.OnStopButton()")
    return encode_deliverables(raw, out_dir, "mix-balance", poster_time=7.0, anim_webp_dir=anim_webp_dir)


def capture_shelf_gentle(rig: DemoRig, out_dir: Path, raw_dir: Path, shots_dir: Path | None, anim_webp_dir: Path | None) -> dict:
    """One wide high shelf eases the top of a full mix by 3 dB on the loud hits. Sharp stays at 0%."""
    wid, ox, oy = rig.load_scene_project(rig.media / "mix.wav", [rig.fx_name()], 0, rig.mix_length)
    params = rig.clear_all_points_dict()
    params.update({0: 100.0, 1: 26.0, 2: 62.0, 3: 0.0, 7: 30.0, 13: 3.0, 282: 1.0, 23: 1.0, 24: 5000.0, 25: 0.0, 26: 0.8,
                   186: shape_code(2, steep=6.0, sharp=0.0), 283: 0.0})
    rig.set_params(0, 0, params)
    cut_curtain(rig, ox, oy)
    play_from(rig, 0.0, 1.8)
    raw = raw_dir / "shelf-gentle.mkv"
    p0, p1 = (x_at(5000), guard_y(26.0)), (x_at(5000), guard_y(-3.0))
    rig.xdo("mousemove", ox + 520, oy + 330)
    rec = rig.start_record(raw, ox, oy)
    try:
        time.sleep(0.6)
        rig.move_smooth(ox, oy, (520, 330), p0, 0.5, steps=14)
        rig.drag_smooth(ox, oy, p0, p1, 1.8, steps=40)
        time.sleep(0.3)
        rig.move_smooth(ox, oy, p1, (420, 480), 0.5, steps=12)
        time.sleep(3.4)
    finally:
        rig.stop_record(rec)
        rig.lua("reaper.OnStopButton()")
    return encode_deliverables(raw, out_dir, "shelf-gentle", poster_time=6.0, anim_webp_dir=anim_webp_dir)


def capture_mid_side_width(
    rig: DemoRig, out_dir: Path, raw_dir: Path, with_audio: bool, shots_dir: Path | None, anim_webp_dir: Path | None = None
) -> dict:
    """Scene 4: widening one band with per-point Mid/Side — Mid point eases center so sides open up, Side point tames bright edges."""
    wav = rig.media / "wide_stereo_band.wav"
    wid, ox, oy = rig.load_scene_project(wav, [rig.fx_name()], 0)
    params = rig.clear_all_points_dict()
    params.update({
        0: 66.0, 1: 16.0, 2: 40.0, 3: 30.0, 7: 55.0, 13: 12.0,
        23: 1.0, 24: 2200.0, 25: -4.0, 26: 0.85, 153: 120.0,
        27: 1.0, 28: 7600.0, 29: -4.0, 30: 1.1, 154: 115.0,
    })
    rig.set_params(0, 0, params)
    cells = top_strip_cells()
    ch_x, ch_y, ch_w, ch_h = cells["chan"]
    ch_mid = (ch_x + int(ch_w * 0.50), ch_y + ch_h // 2)
    ch_side = (ch_x + int(ch_w * 0.84), ch_y + ch_h // 2)

    rig.lua("reaper.SetEditCurPos(0.0, false, true) reaper.OnPlayButton()")
    time.sleep(1.2)

    raw = raw_dir / "mid-side-width.mkv"
    p_home = (320, 230)
    p1_start = (x_at(2200), guard_y(12.0))
    p1_end = (x_at(2200), guard_y(-6.0))
    p2_start = (x_at(7600), guard_y(12.0))
    p2_end = (x_at(7600), guard_y(-5.5))
    rig.xdo("mousemove", ox + p_home[0], oy + p_home[1])
    rec = rig.start_record(raw, ox, oy)
    try:
        time.sleep(0.65)
        # Select point 1 (2.2 kHz), switch CH to M (Mid only), pull down so sides open up wider in that band
        rig.move_smooth(ox, oy, p_home, p1_start, 0.50, steps=16)
        rig.click_at(ox, oy, p1_start)
        time.sleep(0.20)
        rig.move_smooth(ox, oy, p1_start, ch_mid, 0.50, steps=16)
        rig.click_at(ox, oy, ch_mid)
        time.sleep(0.25)
        rig.move_smooth(ox, oy, ch_mid, p1_start, 0.40, steps=14)
        rig.drag_smooth(ox, oy, p1_start, p1_end, 1.00, steps=22)
        time.sleep(0.75)
        # Select point 2 (7.6 kHz), switch CH to S (Side only), pull down to tame harsh wide hats
        rig.move_smooth(ox, oy, p1_end, p2_start, 0.50, steps=16)
        rig.click_at(ox, oy, p2_start)
        time.sleep(0.20)
        rig.move_smooth(ox, oy, p2_start, ch_side, 0.45, steps=14)
        rig.click_at(ox, oy, ch_side)
        time.sleep(0.25)
        rig.move_smooth(ox, oy, ch_side, p2_start, 0.40, steps=14)
        rig.drag_smooth(ox, oy, p2_start, p2_end, 0.95, steps=22)
        rig.move_smooth(ox, oy, p2_end, (180, 190), 0.40, steps=14)
        time.sleep(0.6)
        save_shot(rig, wid, shots_dir, "controls")
        time.sleep(0.6)
    finally:
        rig.stop_record(rec)
        rig.lua("reaper.OnStopButton()")

    info = encode_deliverables(raw, out_dir, "mid-side-width", poster_time=7.6, anim_webp_dir=anim_webp_dir)
    if with_audio:
        after_wav = raw_dir / "mid-side-width-after.wav"
        before_wav = raw_dir / "mid-side-width-before.wav"
        rig.render_track_wav(after_wav)
        rig.lua("reaper.TrackFX_SetEnabled(reaper.GetTrack(0, 0), 0, false)")
        rig.render_track_wav(before_wav)
        info["audio"] = export_matched_audio(before_wav, after_wav, out_dir, "mid-side-width")
    return info


def capture_band_sharpness(
    rig: DemoRig, out_dir: Path, raw_dir: Path, with_audio: bool, anim_webp_dir: Path | None = None
) -> dict:
    """Scene 5: dragging per-point SHARP slider in top strip from wide/smooth (5%) to surgical (95%) on one band."""
    wav = rig.media / "sharpness_band.wav"
    wid, ox, oy = rig.load_scene_project(wav, [rig.fx_name()], 0)
    params = rig.clear_all_points_dict()
    params.update({
        0: 68.0, 1: 16.5, 2: 38.0, 3: 25.0, 7: 50.0, 13: 14.0, 282: 1.0,  # Canopy: Sharp hardly changes a bell with Heron or Swallow
        23: 1.0, 24: 3200.0, 25: -22.5, 26: 0.85, 153: 125.0,
    })
    rig.set_params(0, 0, params)
    cut_curtain(rig, ox, oy)
    cells = top_strip_cells()
    sh_x, sh_y, sh_w, sh_h = cells["sharp"]
    # Select point 1 before recording so top strip SHARP slider is immediately visible
    p1 = (x_at(3200), guard_y(-6.0))
    rig.click_at(ox, oy, p1)
    rig.lua("reaper.SetEditCurPos(0.0, false, true) reaper.OnPlayButton()")
    time.sleep(1.3)

    raw = raw_dir / "band-sharpness.mkv"
    p_mid = (sh_x + int(sh_w * 0.50), sh_y + sh_h - 11)
    p_wide = (sh_x + 12, sh_y + sh_h - 11)
    p_surg = (sh_x + sh_w - 12, sh_y + sh_h - 11)
    p_settle = (sh_x + int(sh_w * 0.84), sh_y + sh_h - 11)
    rig.xdo("mousemove", ox + p_mid[0], oy + p_mid[1])
    rec = rig.start_record(raw, ox, oy)
    try:
        time.sleep(0.80)
        # Drag per-point SHARP down to ~5% (wide, smooth pillow across the band)
        rig.drag_smooth(ox, oy, p_mid, p_wide, 1.40, steps=24)
        time.sleep(1.30)
        # Drag per-point SHARP all the way up to ~95% (razor-tight surgical grip on the 3.2 kHz ring alone)
        rig.drag_smooth(ox, oy, p_wide, p_surg, 1.85, steps=28)
        time.sleep(1.65)
        # Ease back slightly to ~84% and let it hold cleanly
        rig.drag_smooth(ox, oy, p_surg, p_settle, 0.60, steps=16)
        time.sleep(1.00)
    finally:
        rig.stop_record(rec)
        rig.lua("reaper.OnStopButton()")

    info = encode_deliverables(raw, out_dir, "band-sharpness", poster_time=6.0, anim_webp_dir=anim_webp_dir)
    if with_audio:
        after_wav = raw_dir / "band-sharpness-after.wav"
        before_wav = raw_dir / "band-sharpness-before.wav"
        rig.render_track_wav(after_wav)
        rig.lua("reaper.TrackFX_SetEnabled(reaper.GetTrack(0, 0), 0, false)")
        rig.render_track_wav(before_wav)
        info["audio"] = export_matched_audio(before_wav, after_wav, out_dir, "band-sharpness")
    return info


def capture_chain_first_last(
    rig: DemoRig, out_dir: Path, raw_dir: Path, with_audio: bool, shots_dir: Path | None, anim_webp_dir: Path | None = None
) -> dict:
    """Scene 6: First-and-last-in-chain vocal workflow (SFS -> Saturation/Presence EQ -> SFS), capturing the final SFS."""
    wav = rig.media / "vocal_sibilance.wav"
    fx_chain = [rig.fx_name(), "JS:Demo Warm Sat Presence", rig.fx_name()]
    wid, ox, oy = rig.load_scene_project(wav, fx_chain, show_fx_idx=2)

    # Stage 1 (first in chain): gentle early resonance & tonal balance before saturation
    first_params = rig.clear_all_points_dict()
    first_params.update({
        0: 46.0, 1: 16.0, 2: 52.0, 3: 30.0, 7: 42.0, 13: 7.0,
        23: 1.0, 24: 280.0, 25: -15.0, 26: 0.9, 153: 90.0,
        27: 1.0, 28: 2850.0, 29: -17.0, 30: 1.3, 154: 100.0,
    })
    rig.set_params(0, 0, first_params)

    # Stage 3 (last in chain, visible): smooth post-saturation upper-mid grit & sibilance
    last_params = rig.clear_all_points_dict()
    last_params.update({
        0: 58.0, 1: 15.5, 2: 34.0, 3: 25.0, 7: 58.0, 13: 9.0, 185: 5.0,
        23: 1.0, 24: 4300.0, 25: -14.0, 26: 1.25, 153: 110.0,
        27: 1.0, 28: 7000.0, 29: -17.5, 30: 1.7, 154: 115.0,
    })
    rig.set_params(0, 2, last_params)
    hdr = rig.detect_header_buttons(wid)
    rig.lua("reaper.SetEditCurPos(0.0, false, true) reaper.OnPlayButton()")
    time.sleep(1.3)

    raw = raw_dir / "chain-first-last.mkv"
    p_home = (300, 220)
    p_grit0 = (x_at(4300), guard_y(1.5))
    p_grit1 = (x_at(4300), guard_y(-5.5))
    rig.xdo("mousemove", ox + p_home[0], oy + p_home[1])
    rec = rig.start_record(raw, ox, oy)
    try:
        time.sleep(0.95)
        # Pull the 4.3 kHz point down slightly to catch post-saturation grit
        rig.move_smooth(ox, oy, p_home, p_grit0, 0.60, steps=18)
        rig.drag_smooth(ox, oy, p_grit0, p_grit1, 1.05, steps=22)
        time.sleep(1.05)
        # Click Bypass briefly so the viewer sees the post-saturation upper-mid spikes return raw
        rig.move_smooth(ox, oy, p_grit1, hdr["bypass"], 0.60, steps=18)
        rig.click_at(ox, oy, hdr["bypass"])
        time.sleep(1.65)
        # Re-engage final Spectral Temper to smooth the vocal chain cleanly
        rig.click_at(ox, oy, hdr["bypass"])
        rig.move_smooth(ox, oy, hdr["bypass"], (190, 200), 0.50, steps=14)
        time.sleep(1.25)
        if shots_dir is not None:
            # Click empty plot area so no point is selected -> clean full spectrum overview shot
            rig.click_at(ox, oy, (120, 150))
            time.sleep(0.35)
            shots_dir.mkdir(parents=True, exist_ok=True)
            img = rig.shot(wid)[-H:, :W]
            Image.fromarray(img).save(shots_dir / "spectrum.png")
    finally:
        rig.stop_record(rec)
        rig.lua("reaper.OnStopButton()")

    info = encode_deliverables(raw, out_dir, "chain-first-last", poster_time=7.1, anim_webp_dir=anim_webp_dir)
    if with_audio:
        after_wav = raw_dir / "chain-first-last-after.wav"
        before_wav = raw_dir / "chain-first-last-before.wav"
        # After = full 3-stage chain (SFS -> Sat/Presence -> SFS)
        rig.render_track_wav(after_wav)
        # Before = Sat/Presence alone (both SFS stages bypassed) so listeners hear the exact harshness SFS tames
        rig.lua("local t=reaper.GetTrack(0,0) reaper.TrackFX_SetEnabled(t,0,false) reaper.TrackFX_SetEnabled(t,2,false)")
        rig.render_track_wav(before_wav)
        info["audio"] = export_matched_audio(before_wav, after_wav, out_dir, "chain-first-last")
    return info


def play_from(rig: DemoRig, at: float, settle: float) -> None:
    rig.lua(f"reaper.SetEditCurPos({at}, false, true) reaper.OnPlayButton()")
    time.sleep(settle)


def save_shot(rig: DemoRig, wid: str, shots_dir: Path | None, name: str) -> None:
    if shots_dir is not None:
        shots_dir.mkdir(parents=True, exist_ok=True)
        Image.fromarray(rig.shot(wid)[-H:, :W]).save(shots_dir / f"{name}.png")


def cut_curtain(rig: DemoRig, ox: int, oy: int) -> None:
    """View > Cut curtain draws the cut as a curve from the top. A new copy starts in Carved spectrum."""
    rig.click_at(ox, oy, (186, 20))
    time.sleep(0.3)
    rig.click_at(ox, oy, (212, 52))
    time.sleep(0.2)


def capture_first_opening(rig: DemoRig, out_dir: Path, raw_dir: Path, shots_dir: Path | None, anim_webp_dir: Path | None) -> dict:
    """What a new copy shows: Carved spectrum, three example points and the line above the sound. No setting is touched."""
    wid, ox, oy = rig.load_scene_project(rig.media / "mix.wav", [rig.fx_name()], 0, rig.mix_length, -7.0)
    rig.xdo("mousemove", 2550, 1490)
    play_from(rig, 1.0, 3.0)
    save_shot(rig, wid, shots_dir, "first-opening")
    rig.lua("reaper.OnStopButton()")
    return {"name": "first-opening", "threshold": round(rig.get_param(0, 0, 1), 2), "max_cut": round(rig.get_param(0, 0, 13), 2)}


def capture_voice_harsh(rig: DemoRig, out_dir: Path, raw_dir: Path, shots_dir: Path | None, anim_webp_dir: Path | None) -> dict:
    """One point goes onto the harsh spot of a voice. The cut comes when that spot sticks out and lets go when it does not."""
    wid, ox, oy = rig.load_scene_project(rig.media / "voice.wav", [rig.fx_name()], 0, rig.voice_length, -8.0)
    params = rig.clear_all_points_dict()
    params.update({0: 40.0, 1: 27.5, 2: 45.0, 3: 0.0, 7: 60.0, 13: 12.0, 20: 1500.0})
    rig.set_params(0, 0, params)
    play_from(rig, 0.8, 1.7)
    raw = raw_dir / "voice-harsh.mkv"
    p_home, p_new, p_spot = (520, 330), (x_at(2300), guard_y(27.5)), (x_at(rig.voice_hz), guard_y(rig.voice_db))
    rig.xdo("mousemove", ox + p_home[0], oy + p_home[1])
    rec = rig.start_record(raw, ox, oy)
    try:
        time.sleep(0.5)
        rig.move_smooth(ox, oy, p_home, p_new, 0.45, steps=14)
        rig.double_click_at(ox, oy, p_new)
        time.sleep(0.3)
        rig.drag_smooth(ox, oy, p_new, p_spot, 1.7, steps=44)
        time.sleep(0.4)
        rig.move_smooth(ox, oy, p_spot, (300, 250), 0.5, steps=14)
        time.sleep(1.0)
        save_shot(rig, wid, shots_dir, "voice-harsh")
        time.sleep(2.0)
    finally:
        rig.stop_record(rec)
        rig.lua("reaper.OnStopButton()")
    return encode_deliverables(raw, out_dir, "voice-harsh", poster_time=5.4, anim_webp_dir=anim_webp_dir)


def capture_shelf_sharp(rig: DemoRig, out_dir: Path, raw_dir: Path, shots_dir: Path | None, anim_webp_dir: Path | None) -> dict:
    """A high shelf is pulled down gently, then Sharp goes from the whole side to the peaks on it."""
    wid, ox, oy = rig.load_scene_project(rig.media / "bright_top.wav", [rig.fx_name()], 0)
    params = rig.clear_all_points_dict()
    params.update({0: 100.0, 1: 24.0, 2: 55.0, 3: 0.0, 7: 50.0, 13: 9.0, 23: 1.0, 24: 3000.0, 25: 0.0, 26: 0.8, 186: shape_code(2, sharp=0.0)})
    rig.set_params(0, 0, params)
    cut_curtain(rig, ox, oy)
    play_from(rig, 0.0, 1.5)
    x, y, w, h = top_strip_cells(shelf=True)["sharp"]
    lo, hi, row = x + 12, x + w - 12, y + 32
    raw = raw_dir / "shelf-sharp.mkv"
    p0, p1 = (x_at(3000), guard_y(24.0)), (x_at(3000), guard_y(-3.0))
    rig.xdo("mousemove", ox + 420, oy + 330)
    rec = rig.start_record(raw, ox, oy)
    try:
        time.sleep(0.5)
        rig.move_smooth(ox, oy, (420, 330), p0, 0.45, steps=14)
        rig.drag_smooth(ox, oy, p0, p1, 1.4, steps=30)
        time.sleep(1.3)
        rig.move_smooth(ox, oy, p1, (lo, row), 0.6, steps=16)
        rig.drag_smooth(ox, oy, (lo, row), (hi, row), 2.4, steps=44)
        time.sleep(1.8)
    finally:
        rig.stop_record(rec)
        rig.lua("reaper.OnStopButton()")
    return encode_deliverables(raw, out_dir, "shelf-sharp", poster_time=3.2, anim_webp_dir=anim_webp_dir)


def capture_shelf_edge(rig: DemoRig, out_dir: Path, raw_dir: Path, shots_dir: Path | None, anim_webp_dir: Path | None) -> dict:
    """Edge goes from 0 to 100% on a low shelf with Sharp up. Also the two shelf stills and the filter list."""
    shelf = {0: 100.0, 1: 14.0, 2: 55.0, 3: 0.0, 7: 50.0, 13: 18.0}
    raw = raw_dir / "shelf-edge.mkv"
    wid, ox, oy = rig.load_scene_project(rig.media / "deep_low.wav", [rig.fx_name()], 0)
    params = rig.clear_all_points_dict()
    params.update(shelf | {23: 1.0, 24: 150.0, 25: -18.0, 26: 0.8, 186: shape_code(1, sharp=80.0), 283: 0.0})
    rig.set_params(0, 0, params)
    cut_curtain(rig, ox, oy)
    play_from(rig, 0.0, 1.5)
    x, y, w, h = top_strip_cells(shelf=True)["edge"]
    lo, hi, row = x + 12, x + 12 + 2 * (w - 24), y + 32  # 100% is twice the way
    dot = (x_at(150), guard_y(-4.0))
    rig.click_at(ox, oy, dot)
    rec = rig.start_record(raw, ox, oy)
    try:
        time.sleep(0.8)
        rig.move_smooth(ox, oy, dot, (lo, row), 0.6, steps=16)
        time.sleep(0.5)
        rig.drag_smooth(ox, oy, (lo, row), (hi, row), 2.6, steps=44)
        rig.move_smooth(ox, oy, (hi, row), (620, 300), 0.4, steps=12)
        time.sleep(1.8)
        print(f"  Edge {rig.get_param(0, 0, 283):.0f}%", flush=True)
    finally:
        rig.stop_record(rec)
        rig.lua("reaper.OnStopButton()")
    info = encode_deliverables(raw, out_dir, "shelf-edge", poster_time=5.5, anim_webp_dir=anim_webp_dir)
    if shots_dir is not None:
        rig.set_params(0, 0, {283: 50.0})
        play_from(rig, 0.0, 2.0)
        rig.xdo("mousemove", 2550, 1490)
        time.sleep(1.2)
        save_shot(rig, wid, shots_dir, "edge-low")
        rig.lua("reaper.OnStopButton()")
        wid, ox, oy = rig.load_scene_project(rig.media / "bright_top.wav", [rig.fx_name()], 0)
        params = rig.clear_all_points_dict()
        params.update(shelf | {1: 24.0, 13: 9.0, 23: 1.0, 24: 4500.0, 25: -27.0, 26: 0.8, 186: shape_code(2, sharp=70.0), 283: 100.0})
        rig.set_params(0, 0, params)
        cut_curtain(rig, ox, oy)
        play_from(rig, 0.0, 1.5)
        rig.click_at(ox, oy, (x_at(4500), guard_y(-3.0)))
        rig.xdo("mousemove", 2550, 1490)
        time.sleep(1.5)
        save_shot(rig, wid, shots_dir, "edge-high")
        rig.click_at(ox, oy, (480, 20))
        rig.xdo("mousemove", ox + 480, oy + 140)
        time.sleep(1.0)
        save_shot(rig, wid, shots_dir, "guide")
        rig.lua("reaper.OnStopButton()")
    return info


def capture_q_steepness(rig: DemoRig, out_dir: Path, raw_dir: Path, shots_dir: Path | None, anim_webp_dir: Path | None) -> dict:
    """One shelf: Q moves how far the flat side reaches, then Steepness changes how fast the line comes back."""
    wid, ox, oy = rig.load_scene_project(rig.media / "bright_top.wav", [rig.fx_name()], 0)
    params = rig.clear_all_points_dict()
    params.update({0: 100.0, 1: 24.0, 2: 55.0, 3: 0.0, 7: 50.0, 13: 6.0, 23: 1.0, 24: 4500.0, 25: -25.0, 26: 0.8, 186: shape_code(2, sharp=0.0)})
    rig.set_params(0, 0, params)
    cut_curtain(rig, ox, oy)
    play_from(rig, 0.0, 1.5)
    cells = top_strip_cells(shelf=True)
    q, steep = ((cells[c][0] + cells[c][2] // 2, 64) for c in ("q", "steep"))
    dot = (x_at(4500), guard_y(-1.0))
    rig.click_at(ox, oy, dot)
    raw = raw_dir / "q-steepness.mkv"
    rec = rig.start_record(raw, ox, oy)
    try:
        time.sleep(0.6)
        rig.move_smooth(ox, oy, dot, q, 0.5, steps=14)
        rig.drag_smooth(ox, oy, q, (q[0] + 60, q[1]), 1.5, steps=30)
        time.sleep(0.9)
        rig.move_smooth(ox, oy, (q[0] + 60, q[1]), steep, 0.3, steps=10)
        rig.drag_smooth(ox, oy, steep, (steep[0] + 60, steep[1]), 1.7, steps=34)
        time.sleep(0.5)
        rig.move_smooth(ox, oy, (steep[0] + 60, steep[1]), (300, 250), 0.4, steps=12)
        time.sleep(1.2)
        print(f"  Q {rig.get_param(0, 0, 26):.2f}", flush=True)
    finally:
        rig.stop_record(rec)
        rig.lua("reaper.OnStopButton()")
    return encode_deliverables(raw, out_dir, "q-steepness", poster_time=6.5, anim_webp_dir=anim_webp_dir)


def capture_group_q(rig: DemoRig, out_dir: Path, raw_dir: Path, shots_dir: Path | None, anim_webp_dir: Path | None) -> dict:
    """Three points are selected with a box and Q is dragged once. Each keeps its Q in proportion to the others."""
    wid, ox, oy = rig.load_scene_project(rig.media / "voice.wav", [rig.fx_name()], 0, rig.voice_length, -8.0)
    params = rig.clear_all_points_dict()
    params.update({0: 40.0, 1: 22.0, 2: 45.0, 3: 0.0, 7: 60.0, 13: 9.0})
    for n, (hz, q) in enumerate(((420.0, 1.0), (1500.0, 2.0), (5200.0, 4.0))):
        params.update({23 + 4 * n: 1.0, 24 + 4 * n: hz, 25 + 4 * n: -14.0, 26 + 4 * n: q})
    rig.set_params(0, 0, params)
    play_from(rig, 0.0, 1.2)
    x, y, w, h = top_strip_cells()["q"]
    dial = (x + w // 2, 64)
    a, b = (x_at(250), guard_y(16.0)), (x_at(8200), guard_y(0.0))
    raw = raw_dir / "group-q.mkv"
    rig.xdo("mousemove", ox + a[0], oy + a[1])
    rec = rig.start_record(raw, ox, oy)
    try:
        time.sleep(0.6)
        rig.drag_smooth(ox, oy, a, b, 1.1, steps=26)
        time.sleep(0.6)
        rig.move_smooth(ox, oy, b, dial, 0.6, steps=16)
        rig.drag_smooth(ox, oy, dial, (dial[0] + 34, dial[1]), 1.5, steps=30)
        time.sleep(0.7)
        rig.drag_smooth(ox, oy, (dial[0] + 34, dial[1]), (dial[0] - 6, dial[1]), 1.5, steps=30)
        time.sleep(0.8)
        print("  Q " + " ".join(f"{rig.get_param(0, 0, 26 + 4 * n):.2f}" for n in range(3)), flush=True)
    finally:
        rig.stop_record(rec)
        rig.lua("reaper.OnStopButton()")
    return encode_deliverables(raw, out_dir, "group-q", poster_time=4.6, anim_webp_dir=anim_webp_dir)


def load_env_defaults() -> dict[str, str]:
    env = dict(os.environ)
    cfg = Path.home() / ".config/sfs-gate.env"
    if cfg.exists():
        for line in cfg.read_text(encoding="utf-8").splitlines():
            if "=" in line and not line.startswith("#"):
                k, v = (x.strip() for x in line.split("=", 1))
                env.setdefault(k, v)
    return env


def main() -> None:
    env = load_env_defaults()
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--reaper", default=env.get("SFS_REAPER") or shutil.which("reaper"), help="Path to REAPER binary")
    ap.add_argument("--xvfb", default=env.get("SFS_XVFB") or shutil.which("Xvfb"), help="Path to Xvfb binary")
    ap.add_argument("--format", choices=("vst3", "clap", "jsfx"), default="vst3", help="Plug-in format to capture")
    ap.add_argument("--vst3", type=Path, help="Path to 'Spectral Temper.vst3' bundle")
    ap.add_argument("--clap", type=Path, help="Path to 'Spectral Temper.clap' file")
    ap.add_argument("--jsfx", type=Path, help="Path to 'Spectral Flex Shaper.jsfx' (or Spectral-Temper.jsfx)")
    ap.add_argument("--out", type=Path, required=True, help="Output directory for silent MP4, WebM, and WebP posters")
    ap.add_argument("--work", type=Path, help="Scratch directory for throwaway REAPER profile (default: temp dir)")
    ap.add_argument("--hero-gif", type=Path, help="Optional output path for the looping README hero GIF")
    ap.add_argument("--anim-webp-dir", type=Path, help="Optional directory to write silent animated WebP loops for each captured scene")
    ap.add_argument("--screenshots-dir", type=Path, help="Optional directory for the still pictures")
    ap.add_argument("--voice", type=Path, help="Sung recording for the voice-harsh scene. screenshots/SOURCES.md names the recordings behind the published pictures. Made-up sound without it")
    ap.add_argument("--mix", type=Path, help="Full mix for the mix-balance and shelf-gentle scenes")
    ap.add_argument("--voice-spot", default="3400,5", help="Where the point goes on that voice: Hz, dB on the gold scale")
    ap.add_argument("--only", default="", help="Comma-separated subset of scenes to capture")
    ap.add_argument("--with-audio", action="store_true", help="Off by default: also render separate Before/After MP3 clips (video streams remain silent -an)")
    ap.add_argument("--keep-work", action="store_true", help="Keep scratch REAPER work directory after completion")
    args = ap.parse_args()

    missing = [n for n, v in (("REAPER", args.reaper), ("Xvfb", args.xvfb), ("xdotool", shutil.which("xdotool")), ("xwd", shutil.which("xwd")), ("ffmpeg", shutil.which("ffmpeg")), ("ffprobe", shutil.which("ffprobe"))) if not v]
    if missing:
        sys.exit(f"Missing required tools: {', '.join(missing)}")
    if args.format == "vst3" and (not args.vst3 or not args.vst3.exists()):
        sys.exit("--vst3 path is required when --format vst3")
    if args.format == "clap" and (not args.clap or not args.clap.exists()):
        sys.exit("--clap path is required when --format clap")
    if args.format == "jsfx" and (not args.jsfx or not args.jsfx.exists()):
        sys.exit("--jsfx path is required when --format jsfx")

    all_scenes = [
        "first-opening",
        "voice-harsh",
        "mix-balance",
        "shelf-gentle",
        "shelf-sharp",
        "shelf-edge",
        "q-steepness",
        "group-q",
        "drag-and-drop",
        "de-essing",
        "mid-side-width",
        "band-sharpness",
        "chain-first-last",
    ]
    wanted = [s.strip() for s in args.only.split(",") if s.strip()] if args.only else all_scenes
    unknown = set(wanted) - set(all_scenes)
    if unknown:
        sys.exit(f"Unknown scene(s): {', '.join(sorted(unknown))}; available: {', '.join(all_scenes)}")

    args.out.mkdir(parents=True, exist_ok=True)
    own_work = args.work is None
    work_dir = Path(tempfile.mkdtemp(prefix="sfs-capture-")) if own_work else args.work.resolve()
    raw_dir = work_dir / "raw"

    manifest = {
        "format": args.format,
        "plugin": str(getattr(args, args.format)),
        "audio_exported": bool(args.with_audio),
        "scenes": [],
    }
    if args.with_audio:
        manifest["audio_license"] = "CC0 1.0 Public Domain (deterministic synthetic signals generated by tools/capture_demos.py)"
    try:
        with DemoRig(work_dir, args.reaper, args.xvfb, args.format, args.vst3, args.clap, args.jsfx) as rig:
            raw_dir.mkdir(parents=True, exist_ok=True)
            print("Generating deterministic synthetic audio fixtures (CC0 1.0)...", flush=True)
            make_vocal_sibilance(rig.media / "vocal_sibilance.wav")
            make_full_mix_boxy(rig.media / "full_mix_boxy.wav")
            make_wide_stereo_band(rig.media / "wide_stereo_band.wav")
            make_sharpness_band(rig.media / "sharpness_band.wav")
            make_bright_top(rig.media / "bright_top.wav")
            make_deep_low(rig.media / "deep_low.wav")
            for name, given, spare in (("voice", args.voice, "vocal_sibilance"), ("mix", args.mix, "full_mix_boxy")):
                to = rig.media / f"{name}.wav"
                shutil.copy2(given or rig.media / f"{spare}.wav", to)
                probe = ["ffprobe", "-v", "error", "-show_entries", "format=duration", "-of", "default=nw=1:nk=1", str(to)]
                setattr(rig, f"{name}_length", float(subprocess.run(probe, capture_output=True, text=True, check=True).stdout))
            rig.voice_hz, rig.voice_db = (float(v) for v in (args.voice_spot if args.voice else "2850,-6").split(","))

            for scene in wanted:
                print(f"Capturing scene: {scene} ...", flush=True)
                new = {"first-opening": capture_first_opening, "voice-harsh": capture_voice_harsh, "mix-balance": capture_mix_balance, "shelf-gentle": capture_shelf_gentle, "shelf-sharp": capture_shelf_sharp, "shelf-edge": capture_shelf_edge, "q-steepness": capture_q_steepness, "group-q": capture_group_q}
                if scene in new:
                    info = new[scene](rig, args.out, raw_dir, args.screenshots_dir, args.anim_webp_dir)
                elif scene == "drag-and-drop":
                    info = capture_drag_and_drop(rig, args.out, raw_dir, args.hero_gif, args.anim_webp_dir)
                elif scene == "de-essing":
                    info = capture_de_essing(rig, args.out, raw_dir, args.with_audio, args.screenshots_dir, args.anim_webp_dir)
                elif scene == "mid-side-width":
                    info = capture_mid_side_width(rig, args.out, raw_dir, args.with_audio, args.screenshots_dir, args.anim_webp_dir)
                elif scene == "band-sharpness":
                    info = capture_band_sharpness(rig, args.out, raw_dir, args.with_audio, args.anim_webp_dir)
                elif scene == "chain-first-last":
                    info = capture_chain_first_last(rig, args.out, raw_dir, args.with_audio, args.screenshots_dir, args.anim_webp_dir)
                manifest["scenes"].append(info)
                print(f"  done: {json.dumps(info)}", flush=True)

        (args.out / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
        print(f"Manifest written to {args.out / 'manifest.json'}", flush=True)
    finally:
        if own_work and not args.keep_work:
            shutil.rmtree(work_dir, ignore_errors=True)


if __name__ == "__main__":
    main()
