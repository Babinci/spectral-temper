// SPDX-License-Identifier: GPL-3.0-or-later
// Versioned hot-swappable engine shared library (engine-<version>.so/.dll/.dylib).
// Wraps ysfx + WDL/EEL2 + pffft + native kernels + embedded script + fonts behind
// the permanent C ABI in EngineApi.h so open VST3/CLAP instances can load and
// unload engine versions cleanly without restarting the DAW.
#include "EngineApi.h"
#include <ysfx.h>
extern "C" void sfs_bind_after_init(ysfx_t* fx);
#include <cstdio>
#include <cstring>
#include <exception>
#include <memory>
#include <vector>

static_assert((int)SFS_MOD_SHIFT == (int)ysfx_mod_shift, "mod_shift mismatch");
static_assert((int)SFS_MOD_CTRL == (int)ysfx_mod_ctrl, "mod_ctrl mismatch");
static_assert((int)SFS_MOD_ALT == (int)ysfx_mod_alt, "mod_alt mismatch");
static_assert((int)SFS_MOD_SUPER == (int)ysfx_mod_super, "mod_super mismatch");
static_assert((int)SFS_BTN_LEFT == (int)ysfx_button_left, "btn_left mismatch");
static_assert((int)SFS_BTN_MIDDLE == (int)ysfx_button_middle, "btn_middle mismatch");
static_assert((int)SFS_BTN_RIGHT == (int)ysfx_button_right, "btn_right mismatch");
static_assert((int)SFS_KEY_BACKSPACE == (int)ysfx_key_backspace, "key_backspace mismatch");
static_assert((int)SFS_KEY_ESCAPE == (int)ysfx_key_escape, "key_escape mismatch");
static_assert((int)SFS_KEY_DELETE == (int)ysfx_key_delete, "key_delete mismatch");
static_assert((int)SFS_KEY_LEFT == (int)ysfx_key_left, "key_left mismatch");
static_assert((int)SFS_KEY_UP == (int)ysfx_key_up, "key_up mismatch");
static_assert((int)SFS_KEY_RIGHT == (int)ysfx_key_right, "key_right mismatch");
static_assert((int)SFS_KEY_DOWN == (int)ysfx_key_down, "key_down mismatch");

#ifndef SFS_EXTRA_LATENCY
#define SFS_EXTRA_LATENCY 0
#endif
#ifndef SFS_TEST_SHIM_ABI
#define SFS_TEST_SHIM_ABI SFS_SHIM_ABI
#endif

struct sfs_engine_handle {
    ysfx_t* fx = nullptr;
    sfs_log_cb log_fn = nullptr;
    void* log_ctx = nullptr;
    sfs_menu_cb menu_fn = nullptr;
    void* menu_ctx = nullptr;
    ysfx_real* ring = nullptr;

    ~sfs_engine_handle() {
        if (fx) ysfx_free(fx);
    }
};

namespace {

void writeErr(char* buf, size_t cap, const char* msg) {
    if (!buf || cap == 0) return;
    if (!msg) { buf[0] = '\0'; return; }
    std::snprintf(buf, cap, "%s", msg);
}

void logBridge(intptr_t userdata, ysfx_log_level, const char* text) {
    auto* h = reinterpret_cast<sfs_engine_handle*>(userdata);
    if (h && h->log_fn && text) h->log_fn(h->log_ctx, text);
}

int32_t menuBridge(void* context, const char* text, int32_t x, int32_t y) {
    try {
        auto* h = static_cast<sfs_engine_handle*>(context);
        if (!h || !h->menu_fn || !text) return 0;
        std::unique_ptr<ysfx_menu_t, decltype(&ysfx_menu_free)> spec(ysfx_parse_menu(text), ysfx_menu_free);
        if (!spec) return 0;
        std::vector<sfs_menu_item> items;
        items.reserve(spec->insn_count);
        for (uint32_t i = 0; i < spec->insn_count; ++i) {
            const auto& insn = spec->insns[i];
            if (insn.opcode == ysfx_menu_separator) {
                items.push_back({SFS_MENU_SEPARATOR, 0, 0, ""});
            } else if (insn.opcode == ysfx_menu_item) {
                uint32_t flags = 0;
                if (insn.item_flags & ysfx_menu_item_disabled) flags |= SFS_MENU_FLAG_DISABLED;
                if (insn.item_flags & ysfx_menu_item_checked) flags |= SFS_MENU_FLAG_CHECKED;
                items.push_back({SFS_MENU_ITEM, (int32_t)insn.id, flags, insn.name ? insn.name : ""});
            }
        }
        h->menu_fn(h->menu_ctx, items.data(), (uint32_t)items.size(), x, y);
    } catch (...) {
    }
    return 0;
}

const unsigned char* api_bundled_font(int bold, size_t* size) {
    return ysfx_sfs_bundled_font(bold, size);
}

sfs_engine_handle* api_create(sfs_log_cb log_fn, void* log_ctx,
                              const char* override_eel_text,
                              char* err_buf, size_t err_cap) {
    try {
        auto h = std::make_unique<sfs_engine_handle>();
        h->log_fn = log_fn;
        h->log_ctx = log_ctx;
        auto* cfg = ysfx_config_new();
        if (!cfg) { writeErr(err_buf, err_cap, "cannot allocate engine config"); return nullptr; }
        ysfx_set_user_data(cfg, reinterpret_cast<intptr_t>(h.get()));
        ysfx_set_log_reporter(cfg, &logBridge);
        h->fx = ysfx_new(cfg);
        ysfx_config_free(cfg);
        if (!h->fx) { writeErr(err_buf, err_cap, "cannot allocate engine instance"); return nullptr; }
        ysfx_sfs_set_source(h->fx, (override_eel_text && *override_eel_text) ? override_eel_text : nullptr);
        if (!ysfx_load_file(h->fx, "Spectral Flex Shaper.jsfx", ysfx_load_ignoring_imports)) {
            writeErr(err_buf, err_cap, "engine does not parse");
            return nullptr;
        }
        if (ysfx_slider_exists(h->fx, SFS_PARAM_COUNT)) {
            writeErr(err_buf, err_cap, "engine has more parameters than this plug-in");
            return nullptr;
        }
        if (!ysfx_compile(h->fx, 0)) {
            writeErr(err_buf, err_cap, "engine does not compile");
            return nullptr;
        }
        h->ring = ysfx_find_var(h->fx, "dsp_position");
        return h.release();
    } catch (const std::exception& e) {
        writeErr(err_buf, err_cap, e.what());
        return nullptr;
    } catch (...) {
        writeErr(err_buf, err_cap, "engine initialization failed");
        return nullptr;
    }
}

void api_destroy(sfs_engine_handle* h) { delete h; }

int api_param_info(sfs_engine_handle* h, uint32_t index, sfs_param_info* out) {
    if (!h || !h->fx || !out) return 0;
    ysfx_slider_range_t r{};
    if (!ysfx_slider_get_range(h->fx, index, &r)) return 0;
    out->min_val = r.min;
    out->max_val = r.max;
    out->def_val = r.def;
    out->is_enum = ysfx_slider_is_enum(h->fx, index) ? 1 : 0;
    out->enum_count = out->is_enum ? ysfx_slider_get_enum_size(h->fx, index) : 0;
    return 1;
}

const char* api_param_name(sfs_engine_handle* h, uint32_t index) {
    return (h && h->fx) ? ysfx_slider_get_name(h->fx, index) : "";
}

const char* api_param_enum_name(sfs_engine_handle* h, uint32_t index, uint32_t enum_index) {
    return (h && h->fx) ? ysfx_slider_get_enum_name(h->fx, index, enum_index) : "";
}

void api_prepare(sfs_engine_handle* h, double sample_rate, uint32_t block_size) {
    if (!h || !h->fx) return;
    ysfx_set_sample_rate(h->fx, sample_rate);
    ysfx_set_block_size(h->fx, block_size);
}

void api_init(sfs_engine_handle* h) {
    if (!h || !h->fx) return;
    ysfx_init(h->fx);
    sfs_bind_after_init(h->fx);
}

void api_set_time_info(sfs_engine_handle* h, const sfs_time_info* info) {
    if (!h || !h->fx || !info) return;
    ysfx_time_info_t t{};
    t.tempo = info->tempo;
    t.playback_state = info->playback_state;
    t.time_position = info->time_position;
    t.beat_position = info->beat_position;
    t.time_signature[0] = info->time_signature[0];
    t.time_signature[1] = info->time_signature[1];
    ysfx_set_time_info(h->fx, &t);
}

void api_process_f32(sfs_engine_handle* h, const float* const* ins, float* const* outs,
                     uint32_t num_ins, uint32_t num_outs, uint32_t frames) {
    if (h && h->fx) ysfx_process_float(h->fx, ins, outs, num_ins, num_outs, frames);
}

void api_process_f64(sfs_engine_handle* h, const double* const* ins, double* const* outs,
                     uint32_t num_ins, uint32_t num_outs, uint32_t frames) {
    if (h && h->fx) ysfx_process_double(h->fx, ins, outs, num_ins, num_outs, frames);
}

int api_latency(sfs_engine_handle* h) {
    return (h && h->fx) ? (int)ysfx_get_pdc_delay(h->fx) + (int)(SFS_EXTRA_LATENCY) : 0;
}

int64_t api_phase(sfs_engine_handle* h) {
    return (h && h->ring) ? (int64_t)(*h->ring) : -1;
}

double api_get_param(sfs_engine_handle* h, uint32_t index) {
    return (h && h->fx) ? (double)ysfx_slider_get_value(h->fx, index) : 0.0;
}

void api_set_param(sfs_engine_handle* h, uint32_t index, double value) {
    if (h && h->fx) ysfx_slider_set_value(h->fx, index, (ysfx_real)value);
}

int api_get_var(sfs_engine_handle* h, const char* name, double* out) {
    if (!h || !h->fx || !name || !out) return 0;
    if (auto* v = ysfx_find_var(h->fx, name)) {
        *out = (double)(*v);
        return 1;
    }
    return 0;
}

int api_set_var(sfs_engine_handle* h, const char* name, double value) {
    if (!h || !h->fx || !name) return 0;
    if (auto* v = ysfx_find_var(h->fx, name)) {
        *v = (ysfx_real)value;
        return 1;
    }
    return 0;
}

void api_gfx_setup(sfs_engine_handle* h, const sfs_gfx_cfg* cfg) {
    if (!h || !h->fx) return;
    ysfx_gfx_config_t gc{};
    if (cfg && cfg->pixels) {
        h->menu_fn = cfg->show_menu;
        h->menu_ctx = cfg->user_data;
        gc.user_data = h;
        gc.show_menu = cfg->show_menu ? &menuBridge : nullptr;
        gc.pixels = cfg->pixels;
        gc.pixel_width = cfg->pixel_width;
        gc.pixel_height = cfg->pixel_height;
        gc.pixel_stride = cfg->pixel_stride;
        gc.scale_factor = cfg->scale_factor;
    } else {
        h->menu_fn = nullptr;
        h->menu_ctx = nullptr;
    }
    ysfx_gfx_setup(h->fx, &gc);
}

void api_gfx_update_mouse(sfs_engine_handle* h, uint32_t mods, int32_t x, int32_t y,
                          uint32_t buttons, double wheel, double hwheel) {
    if (h && h->fx) ysfx_gfx_update_mouse(h->fx, mods, x, y, buttons, wheel, hwheel);
}

void api_gfx_add_key(sfs_engine_handle* h, uint32_t mods, uint32_t key, int press) {
    if (h && h->fx) ysfx_gfx_add_key(h->fx, mods, key, press != 0);
}

void api_gfx_run(sfs_engine_handle* h) {
    if (h && h->fx) ysfx_gfx_run(h->fx);
}

const sfs_engine_api_v1 kApi = {
    (uint32_t)sizeof(sfs_engine_api_v1),
    SFS_TEST_SHIM_ABI,
    SFS_PARAM_COUNT,
    SFS_VERSION,
    &api_bundled_font,
    &api_create,
    &api_destroy,
    &api_param_info,
    &api_param_name,
    &api_param_enum_name,
    &api_prepare,
    &api_init,
    &api_set_time_info,
    &api_process_f32,
    &api_process_f64,
    &api_latency,
    &api_phase,
    &api_get_param,
    &api_set_param,
    &api_get_var,
    &api_set_var,
    &api_gfx_setup,
    &api_gfx_update_mouse,
    &api_gfx_add_key,
    &api_gfx_run,
};

// Compatibility probe for beta.13..beta.16 shims (ABI v1, 250 params):
// those shims check paramCount == 250 before abi != 1, so returning param_count=250
// with shim_abi=SFS_TEST_SHIM_ABI (>=2) causes them to set abiMismatch=true and
// cleanly fall back to downloading the full beta.17 VST3/CLAP package + restart.
// No function pointer is ever called because abi != 1 rejects the library immediately.
const sfs_engine_api_v1 kV1CompatProbe = {
    (uint32_t)sizeof(sfs_engine_api_v1),
    SFS_TEST_SHIM_ABI,
    250u,
    SFS_VERSION,
    nullptr, nullptr, nullptr, nullptr, nullptr, nullptr,
    nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr,
    nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr,
};

}  // namespace

#if defined(_WIN32)
#define SFS_ENGINE_EXPORT __declspec(dllexport)
#else
#define SFS_ENGINE_EXPORT __attribute__((visibility("default")))
#endif

extern "C" SFS_ENGINE_EXPORT const sfs_engine_api_v1* sfs_engine_v2_entry(void) {
    return &kApi;
}

extern "C" SFS_ENGINE_EXPORT const sfs_engine_api_v1* sfs_engine_v1_entry(void) {
    return &kV1CompatProbe;
}
