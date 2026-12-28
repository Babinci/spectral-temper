# SPDX-License-Identifier: GPL-3.0-or-later
"""Known bugs, ready to be put back. tools/gate prove seeds each one in a copy and demands that its stage goes red.

When a bug is fixed, add it here: the edits that bring it back as (file, text now, text with the bug), the stage that
must notice, and a pattern its message must match. "needed", "sweeps" and "parts" only keep the run short.
"""

JSFX = "Effects/Spectral Flex Shaper.jsfx"
DRAW = [("src/embed.py", '"    if (sfs_first_init) // SFS:', '"    if (sfs_first_init || true) // SFS:')]
PLUGINS = ["Shaper_VST3", "Shaper_CLAP"]

BUGS = [
    {"name": "Old frames pile up after play (beta.5)", "stage": "twin", "edits": DRAW, "expect": r"without its font|picture"},
    {"name": "The same, seen by the plug-in shell", "stage": "shell", "edits": DRAW, "expect": r"picture"},
    {"name": "The same, seen in real REAPER", "stage": "reaper", "edits": DRAW, "needed": PLUGINS, "parts": ("display",), "expect": r"^(VST3|CLAP) picture"},
    {"name": "Plot background no longer redrawn", "stage": "twin", "expect": r"picture",
     "edits": [(JSFX, "gfx_blit(0,1,0,0,top-2,gfx_w,height+6,0,top-2,gfx_w,height+6);", "0;"), (JSFX, "chrome ? gfx_blit(0,1,0) :", "chrome && !playing ? gfx_blit(0,1,0) :")]},
    {"name": "A Side point changes the middle (before beta.5)", "stage": "sound", "sweeps": ("other",), "expect": r"^ms .*other half changed",
     "edits": [(JSFX, "dsp_cut_r[i]=ms_route_s[i]>0 ? p*(1-ms_route_s[i])+ms_cut_s[i] : p;", "p*=1-max(ms_route_m[i],ms_route_s[i]);dsp_cut_r[i]=p+ms_cut_s[i];")]},
    {"name": "Windows build breaks on ssize_t (beta.5)", "stage": "portability", "expect": r"Plugin.cpp for Windows \| .*ssize_t",
     "edits": [("src/Updater.h", "(juce::pointer_sized_int) padded", "(ssize_t)padded")]},
    {"name": "Automation lanes show numbers (beta.5)", "stage": "shell", "expect": r"^lane of",
     "edits": [("src/Plugin.cpp", "return juce::isPositiveAndBelow(k, names.size()) ? names[k] : juce::String(juce::roundToInt(v));", "return juce::String(k);")]},
    {"name": "Reported delay one sample off", "stage": "twin", "edits": [(JSFX, "\npdc_delay=res_total;", "\npdc_delay=res_total+1;")], "expect": r"latency"},
    {"name": "Project loses a setting", "stage": "shell", "expect": r"state: parameter",
     "edits": [("src/Plugin.cpp", "for (auto* p:params) out.writeFloat(p->get());", "for (auto* p:params) out.writeFloat(p==params[0] ? 30.0f : p->get());")]},
    {"name": "CLAP renders late after an engine change (beta.6)", "stage": "reaper", "needed": PLUGINS, "parts": ("audio",), "expect": r"^first render after",
     "edits": [(JSFX, "(!audio_ran || !(play_state&1)) && res_changed() ?", "!audio_ran && res_changed() ?"),
               (JSFX, "!(play_state&1) && !res_phase && res_total!=", "0 && !res_phase && res_total!=")]},
    {"name": "Native engine 0.001 dB louder than the JSFX", "stage": "sound", "sweeps": ("null",), "expect": r"dBFS, cut difference",
     "edits": [("src/native/sfs_native.cpp", "spl[0]*=*e.dsp_out_gain; spl[1]*=*e.dsp_out_gain;", "spl[0]*=1.0001*(*e.dsp_out_gain); spl[1]*=1.0001*(*e.dsp_out_gain);")]},
    {"name": "Filter changes without a crossfade", "stage": "sound", "sweeps": ("switch",), "expect": r"^tone ",
     "edits": [(JSFX, "dsp_blend_step=1/(.015*srate);", "dsp_blend_step=1;")]},
]
