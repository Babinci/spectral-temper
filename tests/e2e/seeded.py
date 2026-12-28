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
    {"name": "Old frames seen by the plug-in shell", "stage": "shell", "edits": DRAW, "expect": r"picture"},
    {"name": "Old frames seen in real REAPER", "stage": "reaper", "edits": DRAW, "needed": PLUGINS, "parts": ("display",), "expect": r"^(VST3|CLAP) picture"},
    {"name": "Plot background no longer redrawn", "stage": "twin", "expect": r"picture",
     "edits": [(JSFX, "gfx_blit(0,1,0,0,top-2,gfx_w,height+6,0,top-2,gfx_w,height+6);", "0;"), (JSFX, "chrome ? gfx_blit(0,1,0) :", "chrome && !playing ? gfx_blit(0,1,0) :")]},
    {"name": "A Side point changes the middle (before beta.5)", "stage": "sound", "sweeps": ("other",), "expect": r"^ms .*other half changed",
     "edits": [(JSFX, "dsp_cut_r[i]=ms_route_s[i]>0 ? p*(1-ms_route_s[i])+ms_cut_s[i] : p;", "p*=1-max(ms_route_m[i],ms_route_s[i]);dsp_cut_r[i]=p+ms_cut_s[i];")]},
    {"name": "Windows build breaks on ssize_t (beta.5)", "stage": "portability", "expect": r"Plugin.cpp for Windows \| .*ssize_t",
     "edits": [("src/Updater.h", "(juce::pointer_sized_int) padded", "(ssize_t)padded")]},
    {"name": "Automation lanes show numbers (beta.5)", "stage": "shell", "expect": r"^lane of",
     "edits": [("src/Plugin.cpp", "auto text = juce::isPositiveAndBelow(k, names.size()) ? names[k] : juce::String(juce::roundToInt(v));", "auto text = juce::String(k);")]},
    {"name": "Reported delay one sample off", "stage": "twin", "edits": [(JSFX, "\npdc_delay=res_total;", "\npdc_delay=res_total+1;")], "expect": r"latency"},
    {"name": "Project loses a setting", "stage": "shell", "expect": r"state: parameter",
     "edits": [("src/Plugin.cpp", "for (auto* p : params) out.writeFloat(p->get());", "for (auto* p : params) out.writeFloat(p==params[0] ? 30.0f : p->get());")]},
    {"name": "CLAP renders late after an engine change (beta.6)", "stage": "reaper", "needed": PLUGINS, "parts": ("audio",), "expect": r"^first render after",
     "edits": [("src/Plugin.cpp", "            lastReportedLatency = c->latency();\n            setLatencySamples(lastReportedLatency);", "            lastReportedLatency = c->latency();\n            if (!is_clap) setLatencySamples(lastReportedLatency);"),
               ("src/Plugin.cpp", "if (getLatencySamples() != delay) setLatencySamples(delay);", "if (!is_clap && getLatencySamples() != delay) setLatencySamples(delay);")]},
    {"name": "Native engine 0.001 dB louder than the JSFX", "stage": "sound", "sweeps": ("null",), "expect": r"dBFS, cut difference",
     "edits": [("src/native/sfs_native.cpp", "spl[0]*=*e.dsp_out_gain; spl[1]*=*e.dsp_out_gain;", "spl[0]*=1.0001*(*e.dsp_out_gain); spl[1]*=1.0001*(*e.dsp_out_gain);")]},
    {"name": "Filter changes without a crossfade", "stage": "sound", "sweeps": ("switch",), "expect": r"^tone ",
     "edits": [(JSFX, "dsp_blend_step=1/(.015*srate);", "dsp_blend_step=1;")]},
    {"name": "Edge of a shelf passes Max cut", "stage": "sound", "sweeps": ("shelf",), "expect": r"^shelf .*deepest",
     "edits": [(JSFX, "g+=sf_edge[i]*min(max(0,cap-g),min(12,peak)*e*x);", "g+=sf_edge[i]*min(12,peak)*e*x;"), (JSFX, "out[k]=max(out[k],r*min(g,cap));", "out[k]=max(out[k],r*g);")]},
    {"name": "The first half of Sharp hardly moves a shelf", "stage": "sound", "sweeps": ("shelf",), "expect": r"^shelf feel .*quarters",
     "edits": [(JSFX, "s=1-sf_sharp[i]; s*=1-1.6*s*sqr(1-s);", "s=1-sqr(sqr(sf_sharp[i]));")]},
    {"name": "Edge comes back a hair different after saving", "stage": "twin", "expect": r"^Edge of a new shelf comes back.*sound",
     "edits": [(JSFX, "floor((native_mc_sliders ? slider(284+i)*.01 : pt_edge[i])*10000+.5)*.0001", "native_mc_sliders ? slider(284+i)*.01 : pt_edge[i]")]},
    {"name": "Double-click on a held peak does nothing after a drag (1.5.0)", "stage": "ctest", "expect": r"CTest hover",
     "edits": [(JSFX, "sel_clear(); drag=5; drag_travel=0;", "sel_clear(); drag=5;")]},
    {"name": "Many shelves together pass Max cut", "stage": "sound", "sweeps": ("several",), "expect": r"^several 4 low .*deepest",
     "edits": [(JSFX, "out[k]=max(out[k],r*min(g,cap));", "out[k]+=r*min(g,cap);")]},
    {"name": "The curve draws a Mid/Side cut that is not heard (1.5.0)", "stage": "sound", "sweeps": ("several",), "expect": r"^curve .*(unlinked|global M/S) (Mid|Side) bell",
     "edits": [(JSFX, " capture_gr && ds_running ? (\n", " capture_gr && ms_run ? g+=min(0,min(ms_cut_m[i],ms_cut_s[i]));\n capture_gr && ds_running ? (\n")]},
    {"name": "Channel changes the Steepness of an old shelf", "stage": "ctest", "expect": r"CTest hover",
     "edits": [(JSFX, "v%3 && st<6 ? st=st?24:12;", "v%3 && st<6 ? st=12;")]},
    {"name": "Automation of a converted shelf stays open", "stage": "ctest", "expect": r"CTest hover",
     "edits": [(JSFX, "function record() (checkpoint(); commit(); adopted_end(););", "function record() (checkpoint(); commit(););")]},
    {"name": "Feedback names the wrong Edge for an old Dynamic Shelf", "stage": "shell", "expect": r"^feedback names",
     "edits": [("src/Plugin.cpp", "juce::String(edge, 0)", "juce::String(paramToEngine(283 + j), 0)")]},
    {"name": "A word typed into Edge sets it to Off", "stage": "shell", "expect": r"^typed Edge",
     "edits": [("src/Plugin.cpp", "                        if (!t.containsAnyOf(\"0123456789\")) return params[(size_t)i]->get();  // not a number: no change\n                        return juce::jlimit(0.0f, 100.0f,", "                        return juce::jlimit(0.0f, 100.0f,")]},
    {"name": "A copy added after Update and before the restart crashes the host (1.5.0)", "stage": "ctest", "expect": r"CTest engine_swap_host",
     "edits": [("src/Plugin.cpp", "        o.bundledLib = sfs::loadEngineLib(o.bundledFile, \"bundled\", o.shimAbi, &why);\n", "")]},
    {"name": "A Stereo bell repeats the cut of a shelf beside a Mid point (1.6.0 test)", "stage": "sound", "sweeps": ("several",), "expect": r"^a far (Mid|Side) point .*Heron",
     "edits": [(JSFX, "      ms_merge ? ms_cut0[i]=min(0,ms_cut0[i]+sf_claim[480+i]);\n", "")]},
    {"name": "A Mid shelf pulls on a Stereo bell", "stage": "sound", "sweeps": ("other",), "expect": r"shelf (Mid|Side) filter2 .*with a bell",
     "edits": [(JSFX, "      chi==0 && ms_merge && sp_running ? dbl=dbr=ft_interp_cut(ms_cut0,fci);\n", ""), ("src/native/ft_engine.h", "hop_len, shelves ? linked_cut : nullptr", "hop_len, nullptr")]},
    {"name": "A shelf clicks when a point goes to Mid or Side", "stage": "sound", "sweeps": ("several",), "expect": r"^a point to Mid and back",
     "edits": [(JSFX, "      !sf_split ? memcpy(sp_slot(8),sp_slot(0),8*320);\n", "")]},
    {"name": "Threshold below -36 dB shows but does not cut", "stage": "sound", "sweeps": ("edge",), "expect": r"^Threshold -36, -48, -60 dB",
     "edits": [(JSFX, "function pthr(i) (slider(26+4*i)-pthrext(i));", "function pthr(i) (slider(26+4*i));")]},
    {"name": "A group loses its proportions at a limit (1.6.0 test)", "stage": "ctest", "expect": r"CTest hover",
     "edits": [(JSFX, "  max(a,min(b,d));\n);\n// Freq", "  d;\n);\n// Freq")]},
]
