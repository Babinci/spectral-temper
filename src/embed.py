# SPDX-License-Identifier: GPL-3.0-or-later
"""Adapt the pinned Apache-2.0 ysfx checkout for this one embedded effect.

usage: embed.py <ysfx source dir> <effect.jsfx> [<build dir> <version>]
With a build dir it also writes the generated embedded engine source and sfs_shell.h
(engine ABI number and shell id) there.
"""

import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
import engine_abi  # noqa: E402
import native_embed  # noqa: E402

root, effect = Path(sys.argv[1]), Path(sys.argv[2])
build = Path(sys.argv[3]) if len(sys.argv) > 3 else None
version = sys.argv[4] if len(sys.argv) > 4 else None


def edit(file, old, new):
    path = root / file
    data = path.read_text()
    if new in data:
        return
    if old not in data:
        raise ValueError(f"Unexpected ysfx source in {file}")
    path.write_text(data.replace(old, new))


# Accept a dependency tree previously configured for previous betas.
for filename in ("include/ysfx.h", "sources/ysfx_api_reaper.cpp"):
    path = root / filename
    old = path.read_text()
    updated = old
    for count in ("152", "153", "186", "218", "250", "282", "283", "315"):
        updated = updated.replace(f"ysfx_max_sliders = {count},", "ysfx_max_sliders = 347,").replace(f"for all {count}", "for all 347")
    if updated != old:
        path.write_text(updated)
edit(
    "include/ysfx.h",
    "ysfx_max_sliders = 64,",
    "ysfx_max_sliders = 347, // SFS: extended slider bank",
)
edit(
    "sources/ysfx_api_reaper.cpp",
    "mask = (uint64_t)1 << slider;",
    "mask = slider < 64 ? (uint64_t)1 << slider : 0; // SFS uses value comparison for all 347",
)
edit(
    "sources/ysfx.cpp",
    "visible |= (uint64_t)slider.initially_visible << i;",
    "if (i < 64) visible |= (uint64_t)slider.initially_visible << i; // SFS",
)
# REAPER keeps a script's images and fonts when @init runs again at playback start or a
# rate change. ysfx dropped them on every @init, so the editor blitted an empty background
# cache (old frames piled up) and drew text in the fallback font. Reset them on the first
# @init only.
edit(
    "sources/ysfx.cpp",
    """    if (fx->is_freshly_compiled) {
        ysfx_first_init(fx);""",
    """    const bool sfs_first_init = fx->is_freshly_compiled;
    if (fx->is_freshly_compiled) {
        ysfx_first_init(fx);""",
)
edit(
    "sources/ysfx.cpp",
    "    fx->gfx.must_init.store(true, std::memory_order_release);",
    "    if (sfs_first_init) // SFS: REAPER keeps gfx images and fonts across @init\n"
    "        fx->gfx.must_init.store(true, std::memory_order_release);",
)
# The shell may load a verified engine file instead of the embedded copy.
hpp = root / "sources/ysfx.hpp"
if "sfs_source;" not in hpp.read_text():
    edit("sources/ysfx.hpp", "    NSEEL_VMCTX_u vm;\n",
         "    NSEEL_VMCTX_u vm;\n    std::string sfs_source; // SFS: engine text chosen by the shell, empty = embedded\n")
edit(
    "include/ysfx.h",
    "YSFX_API ysfx_real ysfx_get_pdc_delay(ysfx_t *fx);",
    "YSFX_API ysfx_real ysfx_get_pdc_delay(ysfx_t *fx);\n"
    "// SFS: compile this engine text on the next ysfx_load_file; null or empty = the embedded engine.\n"
    "YSFX_API void ysfx_sfs_set_source(ysfx_t *fx, const char *text);",
)
edit(
    "include/ysfx.h",
    "YSFX_API void ysfx_sfs_set_source(ysfx_t *fx, const char *text);",
    "YSFX_API void ysfx_sfs_set_source(ysfx_t *fx, const char *text);\n"
    "// SFS: bundled IBM Plex Sans Regular (bold=0) and Bold (bold=1) TTF bytes + process registration.\n"
    "YSFX_API const unsigned char *ysfx_sfs_bundled_font(int bold, size_t *size);\n"
    "YSFX_API void ysfx_sfs_ensure_fonts(void);",
)
# Embed unmodified IBM Plex Sans Regular & Bold (SIL OFL 1.1) into ysfx_api_gfx.cpp.
# Reuse an already configured dependency without injecting the fonts twice.
gfx_source = root / "sources/ysfx_api_gfx.cpp"
cached = gfx_source.read_text()
if '"/SpectralFlexShaper"' in cached:
    gfx_source.write_text(cached.replace('"/SpectralFlexShaper"', '"/SpectralTemper"'))

fonts_dir = Path(__file__).resolve().parent.parent / "assets/fonts"
for ttf_name, inc_name in (
    ("IBMPlexSans-Regular.ttf", "sfs_font_regular.inc"),
    ("IBMPlexSans-Bold.ttf", "sfs_font_bold.inc"),
):
    raw = (fonts_dir / ttf_name).read_bytes()
    inc_text = "\n".join(
        ",".join(map(str, raw[i : i + 32])) + "," for i in range(0, len(raw), 32)
    )
    inc_path = root / "sources" / inc_name
    if not inc_path.exists() or inc_path.read_text() != inc_text:
        inc_path.write_text(inc_text)
edit(
    "sources/ysfx_api_gfx.cpp",
    "#include <cassert>\n",
    "#include <cassert>\n"
    "#include <cstdio>\n"
    "#include <cstdlib>\n"
    "#include <mutex>\n"
    "#include <string>\n"
    "#if !defined(_WIN32)\n"
    "#   include <sys/stat.h>\n"
    "#   include <unistd.h>\n"
    "#endif\n",
)
edit(
    "sources/ysfx_api_gfx.cpp",
    "void ysfx_api_init_gfx()\n{\n#if !defined(YSFX_NO_GFX)\n    lice_stb_install_loaders();\n#endif",
    "// SFS: bundled IBM Plex Sans Regular + Bold (SIL OFL 1.1, unmodified)\n"
    "#if !defined(YSFX_NO_GFX)\n"
    "static const unsigned char sfs_font_regular_data[] = {\n"
    "#include \"sfs_font_regular.inc\"\n"
    "};\n"
    "static const unsigned char sfs_font_bold_data[] = {\n"
    "#include \"sfs_font_bold.inc\"\n"
    "};\n"
    "#endif\n\n"
    "const unsigned char *ysfx_sfs_bundled_font(int bold, size_t *size)\n{\n"
    "#if !defined(YSFX_NO_GFX)\n"
    "    const unsigned char *ptr = bold ? sfs_font_bold_data : sfs_font_regular_data;\n"
    "    const size_t len = bold ? sizeof(sfs_font_bold_data) : sizeof(sfs_font_regular_data);\n"
    "    if (size) *size = len;\n"
    "    return ptr;\n"
    "#else\n"
    "    (void)bold;\n"
    "    if (size) *size = 0;\n"
    "    return nullptr;\n"
    "#endif\n"
    "}\n\n"
    "void ysfx_sfs_ensure_fonts(void)\n{\n"
    "#if !defined(YSFX_NO_GFX)\n"
    "    static std::once_flag once;\n"
    "    std::call_once(once, [] {\n"
    "#   if defined(_WIN32)\n"
    "        struct SfsWinFontGuard {\n"
    "            HANDLE h1 = nullptr, h2 = nullptr;\n"
    "            SfsWinFontGuard() {\n"
    "                DWORD n1 = 0, n2 = 0;\n"
    "                h1 = AddFontMemResourceEx((void *)sfs_font_regular_data, (DWORD)sizeof(sfs_font_regular_data), nullptr, &n1);\n"
    "                h2 = AddFontMemResourceEx((void *)sfs_font_bold_data, (DWORD)sizeof(sfs_font_bold_data), nullptr, &n2);\n"
    "            }\n"
    "            ~SfsWinFontGuard() {\n"
    "                if (h1) RemoveFontMemResourceEx(h1);\n"
    "                if (h2) RemoveFontMemResourceEx(h2);\n"
    "            }\n"
    "        };\n"
    "        static SfsWinFontGuard sfs_win_fonts;\n"
    "#   else\n"
    "        std::string base;\n"
    "        if (const char *xdg = std::getenv(\"XDG_CACHE_HOME\"); xdg && *xdg)\n"
    "            base = std::string(xdg) + \"/SpectralTemper\";\n"
    "        else if (const char *home = std::getenv(\"HOME\"); home && *home) {\n"
    "            std::string cache = std::string(home) + \"/.cache\";\n"
    "            ::mkdir(cache.c_str(), 0700);\n"
    "            base = cache + \"/SpectralTemper\";\n"
    "        } else {\n"
    "            const char *tmp = std::getenv(\"TMPDIR\");\n"
    "            base = std::string(tmp && *tmp ? tmp : \"/tmp\") + \"/sfs-cache\";\n"
    "        }\n"
    "        ::mkdir(base.c_str(), 0700);\n"
    "        std::string dir = base + \"/fonts\";\n"
    "        ::mkdir(dir.c_str(), 0700);\n"
    "        auto write_and_reg = [&](const char *name, const unsigned char *data, size_t len) {\n"
    "            std::string path = dir + \"/\" + name;\n"
    "            struct stat st{};\n"
    "            if (::stat(path.c_str(), &st) != 0 || (size_t)st.st_size != len) {\n"
    "                std::string tmp = path + \".\" + std::to_string((long)::getpid()) + \".tmp\";\n"
    "                if (FILE *f = std::fopen(tmp.c_str(), \"wb\")) {\n"
    "                    const bool ok = std::fwrite(data, 1, len, f) == len;\n"
    "                    std::fclose(f);\n"
    "                    if (ok) std::rename(tmp.c_str(), path.c_str());\n"
    "                    else std::remove(tmp.c_str());\n"
    "                }\n"
    "            }\n"
    "            AddFontResourceEx(path.c_str(), FR_PRIVATE, nullptr);\n"
    "        };\n"
    "        write_and_reg(\"IBMPlexSans-Regular.ttf\", sfs_font_regular_data, sizeof(sfs_font_regular_data));\n"
    "        write_and_reg(\"IBMPlexSans-Bold.ttf\", sfs_font_bold_data, sizeof(sfs_font_bold_data));\n"
    "#   endif\n"
    "    });\n"
    "#endif\n"
    "}\n\n"
    "void ysfx_api_init_gfx()\n{\n#if !defined(YSFX_NO_GFX)\n    lice_stb_install_loaders();\n    ysfx_sfs_ensure_fonts();\n#endif",
)
edit(
    "sources/ysfx.cpp",
    "ysfx_real ysfx_get_pdc_delay(ysfx_t *fx)\n",
    "void ysfx_sfs_set_source(ysfx_t *fx, const char *text)\n{\n    fx->sfs_source = text ? text : \"\";\n}\n\n"
    "ysfx_real ysfx_get_pdc_delay(ysfx_t *fx)\n",
)
path = root / "sources/ysfx.cpp"
s = path.read_text()
if "SFS embedded" in s and "sfs_source.empty()" not in s:
    s = s.replace("        ysfx::string_text_reader reader(script);\n",
                  "        ysfx::string_text_reader reader(fx->sfs_source.empty() ? script : fx->sfs_source.c_str());\n", 1)
    path.write_text(s)
if "SFS embedded" not in s:
    a = s.index("        ysfx::FILE_u stream")
    b = s.index("        ysfx_parse_error error;", a)
    s = (
        s[:a]
        + """        // SFS embedded source, or the verified engine file the shell chose. No user-supplied scripts.
        static const char script[] = {
#include "sfs.inc"
        0};
        ysfx::string_text_reader reader(fx->sfs_source.empty() ? script : fx->sfs_source.c_str());
"""
        + s[b:]
    )
    path.write_text(s)
# The wrapper reports gestures to the DAW. ysfx only implements the single-argument call.
s = re.sub(
    r"slider_automate\((slider\(\w+\)),[-]?1\)",
    r"slider_automate(\1)",
    effect.read_text(),
)
# Native host state is parameter-based, including deletion via the slot's On value.
s = s.replace("removed[i]=1;", "removed[i]=0;")
# Heavy DSP runs in src/native (pffft FFTs, native kernels, block engine).
s = native_embed.transform(s)
native_embed.patch_ysfx(root)
# Avoid compiler-specific length limits on concatenated literals.
s = s.replace("@init", "@init\nnative_host=1;", 1)
data = s.encode("ascii")
(root / "sources/sfs.inc").write_text(
    "\n".join(
        ",".join(map(str, data[i : i + 32])) + "," for i in range(0, len(data), 32)
    )
)
if build:
    abi, _ = engine_abi.read()
    text = f'#pragma once\n#define SFS_SHIM_ABI_CHECK {abi}\n'
    h = build / "sfs_shell.h"
    if not h.exists() or h.read_text() != text:
        h.write_text(text)
