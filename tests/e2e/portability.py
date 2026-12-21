# SPDX-License-Identifier: GPL-3.0-or-later
"""Compile our sources for Windows and macOS on this machine, without linking.

usage: portability.py DEPS_DIR [SRC_DIR]     (needs the ziglang package: a clang with both systems' C headers)
The Windows pass hides the POSIX names and headers that MinGW offers and Microsoft's compiler does not,
such as ssize_t. It proves that our files compile, not that the installers work: hosted builds still link them.
"""

import os
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

root = Path(__file__).resolve().parents[2]
deps = Path(sys.argv[1]).resolve()
src = Path(sys.argv[2]).resolve() if len(sys.argv) > 2 else root / "src"
ysfx, juce = deps / "ysfx-src", deps / "juce-src"
version = (root / "version.txt").read_text().split()[0]
common = ["-std=c++17", "-O0", "-w", "-c", "-DNDEBUG=1", "-DJUCE_GLOBAL_MODULE_SETTINGS_INCLUDED=1", "-DJUCE_WEB_BROWSER=0", "-DJUCE_USE_CURL=0",
          "-DWDL_FFT_REALSIZE=8", "-DEEL_F_SIZE=8", f'-DSFS_VERSION="{version}"']
common += [f"-I{p}" for p in (juce / "modules", juce / "modules/juce_audio_processors/format_types/VST3_SDK", ysfx / "include", ysfx / "thirdparty/WDL/source", ysfx / "thirdparty/WDL/source/WDL",
                              ysfx / "thirdparty/WDL/source/WDL/eel2", deps / "pffft-src", deps / "pffft-src/include", deps / "clapext-src/include", deps / "clapext-src/clap-libs/clap/include", deps / "clapext-src/clap-libs/clap-helpers/include")]
failed = False
with tempfile.TemporaryDirectory() as tmp:
    msvc = Path(tmp)
    # Plugin.cpp includes the header the build generates beside the engine file (src/embed.py).
    generated = msvc / "generated"
    generated.mkdir()
    abi_fields = dict(line.split("=", 1) for line in (root / "src/native/engine-abi.txt").read_text().split() if "=" in line)
    (generated / "sfs_shell.h").write_text(f'#pragma once\n#define SFS_SHIM_ABI_CHECK {int(abi_fields["abi"])}\n')
    common.append(f"-I{generated}")
    (msvc / "msvc.h").write_text("#include <stddef.h>\n#include <sys/types.h>\nnamespace juce { using ssize_t = long long; }  // JUCE defines its own under MSVC\n")
    for name in ("unistd.h", "dirent.h", "strings.h", "sys/time.h", "dlfcn.h"):
        (msvc / name).parent.mkdir(exist_ok=True)
        (msvc / name).write_text(f'#error "Microsoft\'s compiler has no {name}"\n')
    systems = {"Windows": ["-target", "x86_64-windows-gnu", "-D_SSIZE_T_DEFINED", f"-I{msvc}", "-include", "msvc.h"],
               "macOS arm64": ["-target", "aarch64-macos"], "macOS Intel": ["-target", "x86_64-macos"]}

    def compile_one(job):
        (system, flags), file = job
        p = subprocess.run([sys.executable, "-m", "ziglang", "c++", *flags, *common, str(src / file), "-o", str(msvc / f"{system}-{Path(file).stem}.o")],
                           capture_output=True, text=True, env={**os.environ, "ZIG_GLOBAL_CACHE_DIR": str(deps / "zig-cache")})
        errors = [x for x in p.stderr.splitlines() if "error" in x]
        return p.returncode, f"{file} for {system} | {'; '.join(errors[:3]) or p.stderr[-300:] if p.returncode else 'compiles'}"

    with ThreadPoolExecutor() as pool:
        for code, line in pool.map(compile_one, [(s, f) for s in systems.items() for f in ("Plugin.cpp", "EngineLib.cpp", "native/sfs_native.cpp")]):
            failed |= code != 0
            print("FAIL" if code else "PASS", line)
sys.exit(failed)
