# SPDX-License-Identifier: GPL-3.0-or-later
"""Keep the help inventory in sync with all 251 JSFX sliders (the plug-ins add Max cut, Edge and Threshold below -36 dB for every point)."""

import re
from pathlib import Path

src = next((Path(__file__).resolve().parents[1] / "Effects").glob("*.jsfx")).read_text()
sliders = {int(i) for i in re.findall(r"^slider(\d+):", src, re.M)}
assert sliders == set(range(1, 252))

gt_start = src.index("function guide_text(n)")
gt_end = src.index("function draw_help_row(")
gt_block = src[gt_start:gt_end]
cards = re.findall(
    r'n==(\d+)(?: && [^?"]*)? \? (?:\(\s*)?guide_lines\("([^"]+)","([^"]+)","([^"]+)","([^"]+)","([^"]+)","([^"]*)","([^"]*)","([^"]*)","([^"]*)"\)',
    gt_block,
)
# 39 was the old delay readout. The engine switch, Lookahead, and Point max cut have distinct help.
assert {int(n) for n, *_ in cards} == set(range(1, 60)) - {39}, f"Got {len(cards)} cards"
assert len(cards) == 63   # Sharp has cards for a shelf, a shelf with Heron and a bell with Swallow. Steepness has two, Sharpness one more for Swallow
assert any(c[:2] == ("58", "Edge") and "12 dB" in " ".join(c) and "Max cut stays the limit" in " ".join(c) for c in cards)
assert not re.search(r'"[^"\n]*\b(Dyn|Dynamic shelf)\b[^"\n]*"', src, re.I), "Every shelf is dynamic: no switch and no second name for it"
for n, title, k1, t1, k2, t2, k3, t3, k4, t4 in cards:
    assert 12 <= len(t1) <= 95, f"Card {n} ({title}) row 1 length {len(t1)}: {t1!r}"
    assert 12 <= len(t2) <= 95, f"Card {n} ({title}) row 2 length {len(t2)}: {t2!r}"
    if t3:
        assert 3 <= len(t3) <= 95, f"Card {n} ({title}) row 3 length {len(t3)}: {t3!r}"
    if t4:
        assert 3 <= len(t4) <= 95, f"Card {n} ({title}) row 4 length {len(t4)}: {t4!r}"

# An update can swap the engine live or replace the whole plug-in. No text may promise the first for every update.
for where, text in [("script", src)] + [(f.name, f.read_text()) for f in (Path(__file__).resolve().parents[1] / "src").glob("Upda*.h")]:
    shown = "\n".join(re.findall(r'"[^"\n]*"', text))
    assert not re.search(r"without restarting|no DAW restart", shown, re.I), f"{where}: promises that no update needs a restart"
    assert not re.search(r"\bstaged|\bshim\b|crossfade|finish applying", shown, re.I), f"{where}: an update sentence in words of programmers"
# The header button and its tooltip name REAPER only in REAPER.
said = [line for line in src.splitlines() if "native_update_state==2 ?" in line and "Restart" in line]
assert len(said) == 2, said
for line in said:
    in_reaper, elsewhere = re.findall(r'"[^"]*"', line[line.index("native_host_reaper"):])
    assert "REAPER" in in_reaper and "DAW" not in in_reaper and "DAW" in elsewhere and "REAPER" not in elsewhere, line
others = [t for line in src.splitlines() if "native_update_state==" in line and line not in said for t in re.findall(r'"[^"]*"', line)]
assert len(others) >= 8 and not any("REAPER" in t for t in others), others
assert re.search(r'"Updates",[^\n]*Some updates[^\n"]*restart', gt_block), "The Updates help card must say that some updates need a restart"
assert "Lookahead is remembered for Efficient" in src and "Applies in Efficient only" in src
assert '"Click: listen to this band. Drag: sweep it by ear - stops when you let go."' in src, "Missing updated Listen tooltip"
assert "this point never cuts more than" in gt_block.lower(), "Missing plain-English per-point Max cut help"
assert "Legacy" not in src and "Fixed FFT" not in src
for jargon in ("samples", "FFT", "detector", "filter length", "crossfade", "prominence"):
    assert jargon.lower() not in gt_block.lower(), f"Forbidden jargon in help copy: {jargon}"
assert not re.search(r"\bring[a-z]*\b", gt_block, re.I), "Forbidden 'ring' language in help copy"
slider_lines = "\n".join(re.findall(r"^slider\d+:.*$", src, re.M))
assert not re.search(r"\bring[a-z]*\b", slider_lines, re.I), "Forbidden 'ring' language in slider names"
# v1 checks: Filter type card covers Heron/Canopy/Swallow; Knee card covers 6 dB/3 dB; no latency readout text or Release/Legacy
ft_slider = re.search(r"^slider251:.*$", src, re.M).group(0)
assert "adds 3 ms" not in src.lower() and "release" not in ft_slider.lower() and "legacy" not in ft_slider.lower(), f"Stale Release/Legacy or latency text: {ft_slider}"
ft_card = [c for c in cards if c[0] == "57" or "Filter type" in c[1]]
assert ft_card, "Missing Filter type help card"
# The FILTER button's tooltip is the name alone.
tip = re.search(r'n==57 \? \(\s*ft_cur_t=timing_filter\(\);\s*strcpy\(#tip_str,([^\n]*)\);', src)
assert tip and re.findall(r'"([^"]*)"', tip.group(1)) == ["Heron", "Canopy", "Swallow"], "Filter tooltip must be the names only"
ft_text = " ".join(ft_card[0])
# What the words mean: more Sharpness is narrower, less is wider. Swallow's Sharpness picks sounds, not a width.
narrow, wide = r"surgical|tighter|narrow", r"wide|softer|broad"
turns = [c for c in cards if c[0] in ("8", "54") and c[1] in ("Sharpness", "Point sharpness") and "Swallow" not in " ".join(c)]
assert len(turns) == 2, f"Expected the Sharpness cards of the filter and of a point: {turns}"
for c in turns:
    says = dict(zip(c[2::2], c[3::2]))
    assert re.search(narrow, says["Up"]) and not re.search(wide, says["Up"]), f"{c[1]} up must say narrow: {says['Up']!r}"
    assert re.search(wide, says["Down"]) and not re.search(narrow, says["Down"]), f"{c[1]} down must say wide: {says['Down']!r}"
# The words on the buttons that change what you hear.
assert re.findall(r'button\(del_x,ty,del_w,thh,"([^"]*)",slider153,', src) == ["Delta"], "The Delta button has another label"
assert re.findall(r'jj==0\?"([^"]*)":jj==1\?"([^"]*)":"([^"]*)"', src) == [("St", "M", "S")], "The Channel buttons are not St, M, S"
assert re.findall(r'chan_k==1\?"([^"]*)":"([^"]*)"', src) == [("Mid", "Side")], "The name beside a Mid or Side point is wrong"
for name in ("Heron", "Canopy", "Swallow"):
    assert name in ft_text, f"Filter type help missing {name}: {ft_text!r}"
knee_card = [c for c in cards if "Knee" in c[1]]
assert knee_card and "6 dB for Heron, 3 dB for Canopy and Swallow" in " ".join(knee_card[0]), f"Knee help mismatch: {knee_card}"
print("63 complete help cards, 251 JSFX sliders (+32 Max cut, 32 Edge and 32 Threshold below -36 dB in the plug-ins = 347), v1 Heron/Canopy/Swallow/Knee copy verified")
