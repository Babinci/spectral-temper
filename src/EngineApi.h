// SPDX-License-Identifier: GPL-3.0-or-later
// Permanent C ABI between the thin VST3/CLAP host shim and versioned engine
// shared libraries (engine-<version>.so / .dll / .dylib).
//
// Everything that changes across normal releases — DSP, native FFT/detector
// kernels, ysfx runtime, UI script, help cards, presets and bundled fonts —
// lives inside the versioned engine library so updates swap live in place
// without restarting the DAW.
#pragma once
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SFS_SHIM_ABI 10u
#define SFS_PARAM_COUNT 347u
#define SFS_ENGINE_ENTRY_SYMBOL "sfs_engine_v2_entry"

// Input modifier / button / key constants matching ysfx.
enum {
    SFS_MOD_SHIFT = 1 << 0,
    SFS_MOD_CTRL  = 1 << 1,
    SFS_MOD_ALT   = 1 << 2,
    SFS_MOD_SUPER = 1 << 3,

    SFS_BTN_LEFT   = 1 << 0,
    SFS_BTN_MIDDLE = 1 << 1,
    SFS_BTN_RIGHT  = 1 << 2,

    SFS_KEY_BACKSPACE = 0x08,
    SFS_KEY_ESCAPE    = 0x1b,
    SFS_KEY_DELETE    = 0x7f,
    SFS_KEY_LEFT      = 0xe00c,
    SFS_KEY_UP        = 0xe00d,
    SFS_KEY_RIGHT     = 0xe00e,
    SFS_KEY_DOWN      = 0xe00f,

    SFS_MENU_ITEM      = 0,
    SFS_MENU_SEPARATOR = 1,

    SFS_MENU_FLAG_DISABLED = 1 << 0,
    SFS_MENU_FLAG_CHECKED  = 1 << 1,
};

typedef struct sfs_engine_handle sfs_engine_handle;

typedef struct sfs_param_info {
    double min_val;
    double max_val;
    double def_val;
    int is_enum;
    uint32_t enum_count;
} sfs_param_info;

typedef struct sfs_menu_item {
    int opcode;
    int32_t id;
    uint32_t flags;
    const char* name;
} sfs_menu_item;

typedef void (*sfs_log_cb)(void* ctx, const char* text);
typedef void (*sfs_menu_cb)(void* ctx, const sfs_menu_item* items, uint32_t count, int32_t x, int32_t y);

typedef struct sfs_gfx_cfg {
    void* user_data;
    sfs_menu_cb show_menu;
    uint8_t* pixels;
    uint32_t pixel_width;
    uint32_t pixel_height;
    uint32_t pixel_stride;
    double scale_factor;
} sfs_gfx_cfg;

typedef struct sfs_time_info {
    double tempo;
    uint32_t playback_state;
    double time_position;
    double beat_position;
    uint32_t time_signature[2];
} sfs_time_info;

typedef struct sfs_engine_api_v1 {
    uint32_t struct_size;
    uint32_t shim_abi;
    uint32_t param_count;
    const char* version;

    const unsigned char* (*bundled_font)(int bold, size_t* size);

    sfs_engine_handle* (*create)(sfs_log_cb log_fn, void* log_ctx,
                                 const char* override_eel_text,
                                 char* err_buf, size_t err_cap);
    void (*destroy)(sfs_engine_handle* h);

    int (*param_info)(sfs_engine_handle* h, uint32_t index, sfs_param_info* out);
    const char* (*param_name)(sfs_engine_handle* h, uint32_t index);
    const char* (*param_enum_name)(sfs_engine_handle* h, uint32_t index, uint32_t enum_index);

    void (*prepare)(sfs_engine_handle* h, double sample_rate, uint32_t block_size);
    void (*init)(sfs_engine_handle* h);
    void (*set_time_info)(sfs_engine_handle* h, const sfs_time_info* info);
    void (*process_f32)(sfs_engine_handle* h, const float* const* ins, float* const* outs,
                        uint32_t num_ins, uint32_t num_outs, uint32_t frames);
    void (*process_f64)(sfs_engine_handle* h, const double* const* ins, double* const* outs,
                        uint32_t num_ins, uint32_t num_outs, uint32_t frames);
    int (*latency)(sfs_engine_handle* h);
    int64_t (*phase)(sfs_engine_handle* h);

    double (*get_param)(sfs_engine_handle* h, uint32_t index);
    void (*set_param)(sfs_engine_handle* h, uint32_t index, double value);
    int (*get_var)(sfs_engine_handle* h, const char* name, double* out);
    int (*set_var)(sfs_engine_handle* h, const char* name, double value);

    void (*gfx_setup)(sfs_engine_handle* h, const sfs_gfx_cfg* cfg);
    void (*gfx_update_mouse)(sfs_engine_handle* h, uint32_t mods, int32_t x, int32_t y,
                             uint32_t buttons, double wheel, double hwheel);
    void (*gfx_add_key)(sfs_engine_handle* h, uint32_t mods, uint32_t key, int press);
    void (*gfx_run)(sfs_engine_handle* h);
} sfs_engine_api_v1;

typedef const sfs_engine_api_v1* (*sfs_engine_entry_fn)(void);

#ifdef __cplusplus
}
#endif
