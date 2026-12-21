# SPDX-License-Identifier: GPL-3.0-or-later
"""Synthetic synthesis-stage tests for Spectral Temper. Run from any directory."""

import csv
import platform
from pathlib import Path

import matplotlib as mpl

mpl.use("Agg")
import matplotlib.pyplot as plt
import numpy as np
import scipy
from numpy.fft import irfft, rfft, rfftfreq
from scipy import signal

OUT = Path(__file__).resolve().parents[1] / "docs" / "img"
FS, N, HOP = 48000, 4096, 1024
LENGTH = N - HOP + 1
MID = LENGTH // 2
F0 = 3000
GRID = 20 * 2 ** (np.arange(240) / 24)
BINS = rfftfreq(N, 1 / FS)
CASES = {"Bell Q 2": 2, "Bell Q 12": 12, "Shelf Q 0.5": 0.5}
METHODS = ["SFS FIR", "Linear FIR", "IIR", "STFT"]
COLORS = ["#007b72", "#bc5100", "#3546bc", "#a52b73"]
ORIGIN = 8 * HOP
T = (np.arange(2 * ORIGIN) - ORIGIN) / FS
IMPULSE = (T == 0).astype(float)


def db(x):
    return 20 * np.log10(np.maximum(np.abs(x), 1e-15))


def reference(q):
    """RBJ peaking EQ or high shelf. Q sets alpha even on the shelf."""
    a = 10 ** (-9 / 40)
    w = 2 * np.pi * F0 / FS
    c, alpha = np.cos(w), np.sin(w) / (2 * q)
    if q != 0.5:
        return (
            [1 + alpha * a, -2 * c, 1 - alpha * a],
            [1 + alpha / a, -2 * c, 1 - alpha / a],
        )
    p, m, d = a + 1, a - 1, 2 * np.sqrt(a) * alpha
    return (
        a * np.array([p + m * c + d, -2 * (m + p * c), p + m * c - d]),
        [p - m * c + d, 2 * (m - p * c), p - m * c - d],
    )


def ideal(ba, frequencies):
    return db(signal.freqz(*ba, worN=frequencies, fs=FS)[1])


def sample_grid(gains):
    """JSFX prepare_filters maps a dB vector onto the synthesis FFT."""
    valid = (BINS >= 20) & (BINS <= 20000)
    out = np.zeros_like(BINS)
    out[valid] = np.interp(np.log(BINS[valid]), np.log(GRID), gains)
    return out


def causal(log_mag):
    """dsp_build_response, using NumPy's normalized inverse transforms."""
    c = irfft(log_mag)
    c[1 : N // 2] *= 2
    c[N // 2 + 1 :] = 0
    h = irfft(np.exp(rfft(c)))[:LENGTH].copy()
    h[-HOP - 1 :] *= 0.5 + 0.5 * np.cos(np.pi * np.arange(HOP + 1) / HOP)
    return h


def symmetric(mag):
    h = np.roll(irfft(mag), MID)[:LENGTH].copy()
    # Same fractional taper length as the causal experiment, shared by two tails.
    ramp = 0.5 - 0.5 * np.cos(np.pi * np.arange(HOP // 2 + 1) / (HOP // 2))
    h[: len(ramp)] *= ramp
    h[-len(ramp) :] *= ramp[::-1]
    return h


def overlap_save(x, h, *, ysfx=False):
    prefix = N - HOP
    padded = np.pad(x, (prefix, -len(x) % HOP))
    frames = np.lib.stride_tricks.sliding_window_view(padded, N)[::HOP]
    bins = rfft(h, N)
    if ysfx:
        # Pinned WDL convolve_c rounds the count of complex pairs down to even.
        bins[-2] = 1
    y = irfft(rfft(frames) * bins)[:, prefix:]
    return y.flatten()[: len(x)]


def wola(x, mag, step=False):
    """Frame centers on the hop grid. Return in source time with buffering removed."""
    win = signal.windows.hann(N, sym=False)
    buf = np.pad(x, N)
    y = np.zeros_like(buf)
    weight = np.zeros_like(buf)
    for start in range(0, len(buf) - N + 1, HOP):
        region = slice(start, start + N)
        center = start - N // 2
        gain = 1 if step and center < ORIGIN + HOP / 2 else mag
        y[region] += win * irfft(rfft(win * buf[region]) * gain)
        weight[region] += win**2
    return y[N:-N] / weight[N:-N]


def operators(ba):
    log_mag = sample_grid(ideal(ba, GRID)) * np.log(10) / 20
    mag = np.exp(log_mag)
    h, g = causal(log_mag), symmetric(mag)
    assert np.allclose(g, g[::-1], atol=1e-13)
    return [
        lambda x: overlap_save(x, h),
        lambda x: overlap_save(np.pad(x, (0, MID)), g)[MID:],
        lambda x: signal.lfilter(*ba, x),
        lambda x: wola(x, mag),
    ], mag


def energy(x, full):
    ratio = np.sum(x * x) / np.sum(full * full)
    return 10 * np.log10(ratio) if ratio > 1e-24 else -np.inf


def response(y):
    # Re{DFT(n h[n])/DFT(h[n])} uses signed indices about the direct sample.
    f = rfftfreq(len(y), 1 / FS)
    return f, db(rfft(y)), 1000 * np.real(rfft(y * T) / rfft(y))


def sweep():
    t = np.arange(4 * FS) / FS
    x = signal.chirp(t, 48, 4, 22000) * signal.windows.tukey(len(t), 0.01)
    return np.pad(x, N)


def transient():
    rng = np.random.default_rng(20261216)
    u = np.maximum(0, T)
    y = 0.14 * rng.standard_normal(len(T)) * np.exp(-u / 0.006) + 0.22 * np.sin(
        2 * np.pi * 185 * u
    ) * np.exp(-u / 0.012)
    return IMPULSE + (T > 0) * y


def transition(x, wet, mag, mode):
    if mode == "STFT":
        return wola(x, mag, step=True)
    if mode == "Hard switch":
        return np.where(T < 0, x, wet)
    phase = np.clip((T * FS + 0.5) / HOP, 0, 1)
    return x + (0.5 - 0.5 * np.cos(np.pi * phase)) * (wet - x)


def step_metrics(y):
    # Demodulate nonoverlapping carrier cycles. Reference the measured endpoints.
    level = np.sqrt(2 * np.mean(y.reshape(-1, 16) ** 2, axis=1))
    fraction = (1 - level) / (1 - np.mean(level[-64:]))
    times = (np.arange(len(level)) * 16 + 7.5 - ORIGIN) * 1000 / FS
    crossings = [times[np.flatnonzero(fraction >= v)[0]] for v in (0.1, 0.9)]
    s = rfft(y * signal.windows.hann(len(y), sym=False))
    far = abs(rfftfreq(len(y), 1 / FS) - F0) > 250
    return (*crossings, float(db(np.linalg.norm(s[far]) / np.linalg.norm(s))))


def measure():
    x, hit = sweep(), transient()
    f = rfftfreq(len(x), 1 / FS)
    use = (f >= 250) & (f <= 16000)
    drive = rfft(x)[use]
    tone = np.cos(2 * np.pi * F0 * T)
    examples, rows, moves = {}, [], {}
    for case, q in CASES.items():
        ba = reference(q)
        filters, mag = operators(ba)
        examples[case] = []
        target = ideal(ba, f[use])
        for method, apply in zip(METHODS, filters):
            y = apply(IMPULSE)
            assert np.argmax(abs(y)) == ORIGIN
            hz, gain, delay = response(y)
            k = np.argmin(abs(hz - F0))
            band = (hz >= 2000) & (hz <= 4000)
            error = db(rfft(apply(x))[use] / drive) - target
            pre = energy(y[:ORIGIN], y)
            post = energy(y[ORIGIN + 1 :], y)
            if method in ("IIR", "SFS FIR"):
                assert np.isneginf(pre)
            if method == "Linear FIR":
                assert np.max(abs(delay[band])) < 1e-8 and abs(pre - post) < 1e-8
            rows.append(
                [
                    case,
                    method,
                    gain[k],
                    pre,
                    post,
                    delay[k],
                    delay[band].min(),
                    delay[band].max(),
                    np.sqrt(np.mean(error**2)),
                    max(abs(error)),
                ]
            )
            examples[case].append((y, gain, delay, apply(hit)))
            if q == 12:
                wet = apply(tone)
                moves[method] = transition(tone, wet, mag, method)
                if method == "SFS FIR":
                    hard = transition(tone, wet, mag, "Hard switch")
        # A WOLA mask can have a periodically varying impulse response.
        phase_tests = []
        for off in range(0, HOP, HOP // 8):
            shifted = np.roll(filters[-1](np.roll(IMPULSE, off)), -off)
            phase_tests.append(energy(shifted[:ORIGIN], shifted))
        print(case, "STFT pre dB range", min(phase_tests), max(phase_tests))
    moves["Hard switch"] = hard
    return examples, rows, moves, hz, hit


def write_table(name, labels, rows):
    with (OUT / name).open("w", newline="", encoding="utf-8") as file:
        writer = csv.writer(file, lineterminator="\n")
        writer.writerow(labels.split())
        for row in rows:
            values = [v if isinstance(v, str) else f"{v:.6f}" for v in row]
            writer.writerow(values)
            print(*values)


def style():
    mpl.rcParams.update(
        {
            "font.size": 10,
            "axes.spines.top": False,
            "axes.spines.right": False,
            "axes.spines.left": False,
            "axes.spines.bottom": False,
            "axes.grid": True,
            "grid.color": "#dfe6ee",
            "axes.axisbelow": True,
            "axes.labelcolor": "#334660",
            "text.color": "#172f49",
            "xtick.color": "#435671",
            "ytick.color": "#435671",
            "axes.titleweight": "bold",
            "axes.titlelocation": "left",
            "axes.titlepad": 9,
            "lines.linewidth": 1.65,
        }
    )


def finish(fig, file, title, labels=METHODS, colors=COLORS):
    fig.suptitle(title, x=0.06, y=0.987, ha="left", size=16, weight="bold")
    handles = [
        mpl.lines.Line2D([], [], color=c, lw=2.5, ls=ls)
        for c, ls in zip(colors, ["-", "-", "--", "--", "-"])
    ]
    fig.legend(
        handles,
        labels,
        frameon=False,
        loc="upper left",
        bbox_to_anchor=(0.05, 0.949),
        ncol=len(labels),
        fontsize=10,
    )
    fig.savefig(
        OUT / file, dpi=155, facecolor="white", bbox_inches="tight", pad_inches=0.18
    )
    plt.close(fig)


def curve(ax, idx, x, y):
    ax.plot(
        x, y, color=COLORS[idx], ls="--" if idx >= 2 else "-", lw=1.3 if idx >= 2 else 2
    )


def static_plots(data, hz, hit):
    fig, axes = plt.subplots(3, 2, figsize=(11, 9))
    fig.subplots_adjust(hspace=0.51, wspace=0.23, top=0.86, left=0.08)
    for (name, series), (a, b) in zip(data.items(), axes):
        band = (hz >= 2000) & (hz <= 4000)
        if name.startswith("Shelf"):
            band = (hz >= 250) & (hz <= 16000)
        for i, (_, gain, delay, _) in enumerate(series):
            curve(a, i, hz[band] / 1000, gain[band])
            curve(b, i, hz[band] / 1000, delay[band])
        a.set(title=name + "   /   magnitude", ylabel="dB", ylim=(-9.6, 0.3))
        b.set(title="Group delay after alignment", ylabel="ms")
        for ax in (a, b):
            ax.set_xlabel("Frequency (kHz)")
            ax.margins(x=0)
    finish(
        fig,
        "filter-response.png",
        "01    How close is the cut, and where does phase change?",
    )

    fig, axes = plt.subplots(3, 2, figsize=(11, 9))
    fig.subplots_adjust(hspace=0.52, wspace=0.24, top=0.86, left=0.09)
    for (name, series), (a, b), width in zip(data.items(), axes, [1.3, 6, 0.6]):
        region = abs(T * 1000) <= width
        b.plot(T[region] * 1000, hit[region], color="#8898ae", lw=1)
        for i, (h, _, _, y) in enumerate(series):
            # Sample magnitudes rather than an envelope. Keep the direct sample.
            curve(a, i, T[region] * 1000, np.maximum(-100, db(h[region])))
            curve(b, i, T[region] * 1000, y[region])
        a.set(title=name + "   /   unit impulse", ylabel="|h| (dB)", ylim=(-102, 3))
        b.set(title="Synthetic attack", ylabel="Amplitude")
        for ax in (a, b):
            ax.set_xlabel("Time from input onset (ms)")
            ax.set_xlim(-width, width)
    finish(
        fig,
        "filter-impulse.png",
        "02    Where does energy fall around the attack?",
        METHODS + ["Dry attack"],
        COLORS + ["#8898ae"],
    )


def move_plot(moves):
    fig = plt.figure(figsize=(11, 8))
    grid = fig.add_gridspec(
        3, 3, top=0.85, hspace=0.66, wspace=0.29, left=0.08, right=0.97
    )
    level = fig.add_subplot(grid[0, :])
    for i, (name, y) in enumerate(moves.items()):
        ax = fig.add_subplot(grid[1 + i // 3, i % 3])
        amp = np.sqrt(2 * np.mean(y.reshape(-1, 16) ** 2, axis=1))
        t = 1000 * (np.arange(len(amp)) * 16 + 7.5 - ORIGIN) / FS
        level.plot(
            t, db(amp), color=(COLORS + ["#555b69"])[i], ls="--" if i in (2, 3) else "-"
        )
        f, time, z = signal.stft(
            y,
            FS,
            window="hann",
            nperseg=1536,
            noverlap=1536 - 48,
            nfft=3072,
            boundary=None,
            padded=False,
        )
        time = 1000 * (time - ORIGIN / FS)
        keep = (f >= 2250) & (f <= 3750)
        ax.grid(False)
        mesh = ax.pcolormesh(
            time,
            (f[keep] - F0),
            db(2 * z[keep]),
            cmap="magma",
            vmin=-100,
            vmax=0,
            shading="auto",
        )
        ax.axvline(0, color="white", ls=":", lw=0.9)
        ax.set(title=name, xlim=(-35, 55), xlabel="Time (ms)", yticks=[-500, 0, 500])
        if i % 3 == 0:
            ax.set_ylabel("Offset (Hz)")
    level.axvspan(0, 1000 * HOP / FS, color="#e7edf5", zorder=-1)
    level.set(
        xlim=(-35, 55),
        xlabel="Time from command (ms)",
        ylabel="Cycle RMS (dB rel.)",
        title="3 kHz tone   /   shaded interval is one hop",
    )
    last = fig.add_subplot(grid[2, 2])
    last.axis("off")
    last.text(0.03, 0.86, "Level relative to input tone", weight="bold")
    fig.colorbar(
        mesh,
        cax=last.inset_axes([0.03, 0.55, 0.91, 0.15]),
        orientation="horizontal",
        label="dB",
        ticks=[-100, -75, -50, -25, 0],
    )
    finish(
        fig,
        "filter-step.png",
        "03    Switching from flat to the Q 12 cut",
        list(moves),
        COLORS + ["#555b69"],
    )


def controls():
    # Separate band sampling from the finite cepstral reconstruction.
    ba = reference(12)
    full = ideal(ba, BINS)
    sampled = sample_grid(ideal(ba, GRID))
    k = N * F0 // FS
    print("Closest band (Hz)", GRID[np.argmin(abs(GRID - F0))])
    for name, gain in [
        ("Grid", sampled),
        ("Direct bins", np.where((BINS >= 20) & (BINS <= 20000), full, 0)),
    ]:
        h = causal(gain * np.log(10) / 20)
        print(name, "3 kHz dB before and after FIR", gain[k], db(rfft(h, N)[k]))
    # Flat transfer and valid convolution tests.
    rng = np.random.default_rng(42)
    noise = rng.normal(size=N + 151)
    for apply in operators(([1], [1]))[0]:
        np.testing.assert_allclose(apply(noise), noise, atol=1e-12, rtol=0)
    taps = causal(sampled * np.log(10) / 20)
    np.testing.assert_allclose(
        overlap_save(noise, taps), signal.lfilter(taps, [1], noise), atol=1e-12, rtol=0
    )
    for name, q in CASES.items():
        taps = causal(sample_grid(ideal(reference(q), GRID)) * np.log(10) / 20)
        ph = signal.freqz(taps, worN=[3100.0], fs=FS)[1][0]
        print(name, "phase at 3100 Hz (degrees)", np.angle(ph, deg=True))
        if q == 0.5:
            extended = sample_grid(ideal(reference(q), GRID))
            extended[BINS > 20000] = ideal(reference(q), BINS[BINS > 20000])
            h = causal(extended * np.log(10) / 20)
            print("Shelf extended through Nyquist, post dB", energy(h[1:], h))
        err, early = [], []
        for offset in range(0, HOP, HOP // 8):
            x = np.roll(IMPULSE, offset)
            host = overlap_save(x, taps, ysfx=True)
            err.append(max(abs(host - overlap_save(x, taps))))
            early.append(energy(host[: ORIGIN + offset], host))
        print(name, "ysfx model, peak error and worst pre dB", max(err), max(early))


def main():
    print(platform.python_version(), np.__version__, scipy.__version__, mpl.__version__)
    OUT.mkdir(exist_ok=True, parents=True)
    controls()
    data, rows, moves, hz, hit = measure()
    write_table(
        "filter-static.csv",
        "case method gain_3k_dB pre_dB post_dB delay_3k_ms "
        "delay_min_ms delay_max_ms sweep_rms_dB sweep_max_abs_dB",
        rows,
    )
    write_table(
        "filter-step.csv",
        "method t10_ms t90_ms far_dB",
        [[name, *step_metrics(y)] for name, y in moves.items()],
    )
    style()
    static_plots(data, hz, hit)
    move_plot(moves)


if __name__ == "__main__":
    main()
