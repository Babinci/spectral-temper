# SPDX-License-Identifier: GPL-3.0-or-later
"""Native kernels for the embedded build (VST3/CLAP only). The REAPER JSFX stays pure EEL.

transform(script) rewrites the embedded copy of the effect so its heavy DSP runs in
src/native/sfs_native.cpp; patch_ysfx(root) registers those kernels and the block engine in ysfx.
Every step keeps the EEL arithmetic; the regression tests compare the result with the pinned
golden renders.
"""

import re


def _replace_function(s, name, body):
    a = s.index("function " + name + "(")
    ends = [e for e in (s.find("\nfunction ", a + 1), s.find("\n//", a + 1), s.find("\n@", a + 1)) if e > 0]
    b = s.rindex("\n);", a, min(ends)) + 4
    return s[:a] + body + s[b:]


def transform(s):
    # REAPER needs fractional steps to recall the point modifiers. The native
    # wrapper handles the fractions, so ysfx gets its required unit enum step.
    s = s.replace("<0,8,0.000001{Bell / Stereo,", "<0,8,1{Bell / Stereo,")
    s = s.replace("<0,8,0.001{Bell / Stereo,", "<0,8,1{Bell / Stereo,")
    # FFTs: pffft, natural bin order; fft_permute/fft_ipermute become no-ops.
    for name in ["fft_real", "ifft_real", "fft_permute", "fft_ipermute"]:
        s, count = re.subn(r"(?<![\w.])" + name + r"\(", "sfs_" + name + "(", s)
        if not count:
            raise ValueError("expected " + name)
    s = _replace_function(s, "dsp_build_response", """function dsp_build_response(dsp_dst,dsp_gains)
(
  sfs_build(dsp_dst,dsp_gains,filter_fft_size,dsp_filter_len,cep_base_raw,cep_frac_raw,cep_valid_raw,cepstrum_taper,dsp_log_gain,dsp_inv_fft,live,shelf_lo,shelf_hi);
  live ? partition(streaming_bank(dsp_dst),dsp_dst,dsp_hop,filter_fft_size);
);
""")
    s = _replace_function(s, "dsp_filter_channel", """function dsp_filter_channel(dsp_channel,dsp_is_ms,dsp_previous,dsp_current,dsp_destination,dsp_changed,dsp_capture_low,dsp_low_cache)
(
  sfs_filter(dsp_channel,dsp_is_ms,dsp_previous,dsp_current,dsp_destination,dsp_changed,dsp_capture_low,dsp_low_cache,
    dsp_ring_l,dsp_ring_r,dsp_position,filter_fft_size,dsp_hop,dsp_inv_fft,dsp_xfade_prev,dsp_xfade_cur,live,
    dsp_hann_lo,dsp_freq_grid,dsp_low_start,dsp_low_count,dsp_low_norm,dsp_low_bins,dsp_low_weights);
);
""")
    s = _replace_function(s, "stream_sample", """function stream_sample(ring,idx,pos,h,n,prev,cur,morph,dst)
(
  sfs_stream(ring,idx,pos,h,n,prev,cur,morph,dst,stream_fade);
);
""")
    s = _replace_function(s, "dsp_detector", """function dsp_detector(dsp_input,dsp_ema,dsp_previous,dsp_smooth,dsp_dst,dsp_channel_weight,dsp_channel,dsp_activity_ok,dsp_point_state)
(
  sfs_detector(dsp_input,dsp_ema,dsp_previous,dsp_smooth,dsp_dst,dsp_point_state,dsp_channel_weight,dsp_channel,dsp_activity_ok,
    slider1,slider2,slider7,slider8,slider12,slider13,slider14,slider17,
    dsp_samples_seen,long_fft_size,dsp_hop,srate,dsp_power_db,dsp_fast_power,dsp_slow_power,depth_negative,meter_monitor,
    power_init_l,power_init_r,dsp_transient_hold,dsp_cached_r0,dsp_cached_r1,dsp_cached_blend,dsp_last_sharpness,dsp_floor_gate,dsp_cal,meter_ex,
    power_alpha,mirror,harmonic_offsets,dsp_freq_grid,harmonic_width,harmonic_taper,dsp_point_offset,meter_cal_audio,dsp_ear_mult,dsp_limit_grid,
    depth_count,depth_offsets,depth_amounts,meter_margin,dsp_attack_grid,dsp_release_grid,det_n,det_w,cut_w,sh_cur,sh_on,sharp_curve,dsp_last_sharp_curve,speed_curve,zatt_cur,zbst_cur,zmsk_cur,poff_cur,zcap_cur,depth_curve,sf_own_on,sf_own);
);
""")
    s = _replace_function(s, "dsp_spectrum_to_bands", """function dsp_spectrum_to_bands(dsp_input_a,dsp_input_b,dsp_channel,dsp_is_ms,dsp_dst,dsp_low_cache,dsp_refresh_low)
(
  sfs_bands(dsp_input_a,dsp_input_b,dsp_channel,dsp_is_ms,dsp_dst,dsp_low_cache,dsp_refresh_low,dsp_position,long_fft_size,short_fft_size,
    dsp_window_low,dsp_window_high,dsp_freq_grid,dsp_low_start,dsp_low_count,dsp_low_norm,dsp_low_bins,dsp_low_weights,
    dsp_high_start,dsp_high_count,dsp_high_norm,dsp_high_bins,dsp_high_weights);
);
""")
    # Mid/Side glue loops.
    s = _replace_function(s, "ms_to_lr", """function ms_to_lr(a,b,n)
(
  sfs_ms_to_lr(a,b,n);
);
""")
    s = _replace_function(s, "ms_sum_bands", """function ms_sum_bands()
(
  sfs_ms_sum(dsp_main_l,dsp_main_r,ms_main_m,ms_main_s,BANDS);
);
""")
    s = _replace_function(s, "ms_merge_curves", """function ms_merge_curves()
(
  sfs_ms_curves(dsp_cut_l,dsp_cut_r,ms_cut0,ms_cut_m,ms_cut_s,ms_route_m,ms_route_s,BANDS);
);
""")
    # Append native-only point Max cut (slider251..282), Edge (slider284..315),
    # and downward threshold extension (slider316..347) sliders.
    # REAPER JSFX hard-caps at 256 sliders, so there all three live in the saved state.
    mc_anchor = "slider251:0<0,2,1{Heron,Canopy,Swallow}>-Filter type\n"
    if mc_anchor not in s:
        raise ValueError("expected slider251 Filter type anchor")
    mc_lines = "".join(f"slider{251 + i}:25<0,25,0.1>-P{i + 1:02d} Max cut dB\n" for i in range(32))
    ft_line = "slider283:0<0,2,1{Heron,Canopy,Swallow}>-Filter type\n"
    edge_lines = "".join(f"slider{284 + i}:50<0,100,0.1>-P{i + 1:02d} Edge %\n" for i in range(32))
    thr_ext_lines = "".join(f"slider{316 + i}:0<0,24,0.01>-P{i + 1:02d} Threshold below -36 dB\n" for i in range(32))
    s = s.replace(mc_anchor, mc_lines + ft_line + edge_lines + thr_ext_lines, 1)
    # The native block engine runs @sample's logic per block (see sfs_block_process).
    s = s.replace("@init\n", "@init\nsfs_native_block=1;\nnative_mc_sliders=1;\n", 1)
    return s


def patch_ysfx(root):
    """Register the kernels and run the block engine in place of the per-sample @sample loop."""
    cpp = root / "sources/ysfx.cpp"
    s = cpp.read_text()
    if "sfs_block_process" not in s:
        s = s.replace("ysfx_api_initializer::ysfx_api_initializer()\n", '''extern "C" void sfs_native_register();
extern "C" void* sfs_block_create(NSEEL_VMCTX vm);
extern "C" void sfs_block_free(void* p);
extern "C" void sfs_block_process(void* p,const double* const* ins,double* const* outs,int num_ins,int num_outs,int frames);
void ysfx_s::sfs_engine_deleter::operator()(void* p) const { sfs_block_free(p); }
ysfx_api_initializer::ysfx_api_initializer()
''', 1)
        s = s.replace("    ysfx_api_init_eel();\n", "    ysfx_api_init_eel();\n    sfs_native_register();\n", 1)
        s = s.replace("""    fx->code = {};

    fx->is_freshly_compiled = false;""", """    fx->sfs_engine.reset();
    fx->sfs_checked = false;
    fx->code = {};

    fx->is_freshly_compiled = false;""", 1)
        old = """        if (fx->code.sample) {
            EEL_F **spl = fx->var.spl;"""
        if old not in s:
            raise ValueError("Unexpected ysfx process loop")
        s = s.replace(old, """        if (fx->code.sample && !fx->sfs_checked) {
            fx->sfs_checked = true;
            fx->sfs_engine.reset(sfs_block_create(fx->vm.get()));
        }
        if (fx->code.sample && fx->sfs_engine && num_code_ins <= 4) {
            const double* din[4]; double* dout[8];
            const uint32_t nout = num_outs < 8 ? num_outs : 8;
            if (std::is_same<Real, double>::value) {
                for (uint32_t ch = 0; ch < num_ins; ++ch) din[ch] = (const double*)ins[ch];
                for (uint32_t ch = 0; ch < nout; ++ch) dout[ch] = (double*)outs[ch];
                sfs_block_process(fx->sfs_engine.get(), din, dout, (int)num_ins, (int)nout, (int)num_frames);
            } else {
                auto &conv = fx->sfs_conv;
                conv.resize((size_t)(num_ins + nout) * num_frames);
                for (uint32_t ch = 0; ch < num_ins; ++ch) {
                    double* d = conv.data() + ch * num_frames;
                    for (uint32_t i = 0; i < num_frames; ++i) d[i] = (double)ins[ch][i];
                    din[ch] = d;
                }
                for (uint32_t ch = 0; ch < nout; ++ch) dout[ch] = conv.data() + (num_ins + ch) * num_frames;
                sfs_block_process(fx->sfs_engine.get(), din, dout, (int)num_ins, (int)nout, (int)num_frames);
                for (uint32_t ch = 0; ch < nout; ++ch)
                    for (uint32_t i = 0; i < num_frames; ++i) outs[ch][i] = (Real)dout[ch][i];
            }
        }
        else if (fx->code.sample) {
            EEL_F **spl = fx->var.spl;""", 1)
        s = "#include <type_traits>\n#include <vector>\n" + s
    # Upgrade older patched checkouts: remove thread_local conv and bind per-instance scratch.
    if "thread_local std::vector<double> conv;" in s:
        s = s.replace("thread_local std::vector<double> conv;", "auto &conv = fx->sfs_conv;", 1)
    if "sfs_scratch_bind" not in s:
        s = s.replace(
            "void ysfx_s::sfs_engine_deleter::operator()(void* p) const { sfs_block_free(p); }\n",
            '''extern "C" void* sfs_scratch_create();
extern "C" void sfs_scratch_free(void* p);
extern "C" void* sfs_scratch_bind(void* p);
void ysfx_s::sfs_engine_deleter::operator()(void* p) const { sfs_block_free(p); }
void ysfx_s::sfs_scratch_deleter::operator()(void* p) const { sfs_scratch_free(p); }
struct sfs_scoped_scratch {
    void* prev;
    explicit sfs_scoped_scratch(void* p) : prev(sfs_scratch_bind(p)) {}
    ~sfs_scoped_scratch() { sfs_scratch_bind(prev); }
};
''',
            1,
        )
        s = s.replace(
            "    ysfx_u fx{new ysfx_t};\n",
            "    ysfx_u fx{new ysfx_t};\n    fx->sfs_scratch.reset(sfs_scratch_create());\n",
            1,
        )
        s = s.replace(
            "void ysfx_init(ysfx_t *fx)\n{\n    if (!fx->code.compiled)\n        return;\n",
            "void ysfx_init(ysfx_t *fx)\n{\n    if (!fx->code.compiled)\n        return;\n    sfs_scoped_scratch sfs_sc_guard(fx->sfs_scratch.get());\n",
            1,
        )
        s = s.replace(
            "    ysfx_set_thread_id(ysfx_thread_id_dsp);\n",
            "    ysfx_set_thread_id(ysfx_thread_id_dsp);\n    sfs_scoped_scratch sfs_sc_guard(fx->sfs_scratch.get());\n",
            1,
        )
    if "sfs_bind_after_init" not in s:
        marker = "void ysfx_init(ysfx_t *fx)\n{"
        if s.count(marker) != 1:
            raise ValueError("Unexpected ysfx init signature")
        s = s.replace(marker, """// Called from the native engine's explicit init only. A host may select
// Focus after preparing another type and before the first block arrives.
extern "C" void sfs_block_prepare(void* engine);
extern "C" void sfs_bind_after_init(ysfx_t* fx)
{
    if (!fx->code.compiled || !fx->code.sample ||
        fx->source.main->header.in_pins.size() > 4 ||
        !ysfx_find_var(fx, "ft_native_mode"))
        return;
    sfs_scoped_scratch scratch(fx->sfs_scratch.get());
    if (!fx->sfs_checked) {
        fx->sfs_engine.reset(sfs_block_create(fx->vm.get()));
        fx->sfs_checked = !!fx->sfs_engine; // retain the lazy retry on failure
    }
    if (fx->sfs_engine) {
        sfs_block_prepare(fx->sfs_engine.get());
        fx->sfs_conv.reserve((size_t)12 * fx->block_size);
    }
}

""" + marker, 1)
    # The host starting to play runs @init inside the audio callback. Without the binding, @block then
    # prepares the script's own filter bank once, about 0.1 s of work that nothing uses.
    start = "        if (fx->must_compute_init)\n            ysfx_init(fx);\n"
    if start in s:
        s = s.replace(start, """        if (fx->must_compute_init) {
            ysfx_init(fx);
            sfs_bind_after_init(fx);
        }
""", 1)
    elif "ysfx_init(fx);\n            sfs_bind_after_init(fx);" not in s:
        raise ValueError("Unexpected ysfx init at play start")
    cpp.write_text(s)
    hpp = root / "sources/ysfx.hpp"
    h = hpp.read_text()
    if "sfs_engine" not in h:
        old = "    NSEEL_VMCTX_u vm;\n"
        if old not in h:
            raise ValueError("Unexpected ysfx header")
        h = h.replace(old, old + """    // SFS native block engine (embedded build); destroyed before the VM.
    struct sfs_engine_deleter { void operator()(void* p) const; };
    std::unique_ptr<void, sfs_engine_deleter> sfs_engine;
    bool sfs_checked = false;
""", 1)
    if "sfs_scratch" not in h:
        h = h.replace(
            "    bool sfs_checked = false;\n",
            """    bool sfs_checked = false;
    struct sfs_scratch_deleter { void operator()(void* p) const; };
    std::unique_ptr<void, sfs_scratch_deleter> sfs_scratch;
    std::vector<double> sfs_conv;
""",
            1,
        )
    hpp.write_text(h)
