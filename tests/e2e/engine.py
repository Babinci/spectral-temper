# SPDX-License-Identifier: GPL-3.0-or-later
"""Make a test-only ysfx translation unit that compiles the script held in sfs_script.

The shipped plug-ins embed one script. The end-to-end checks load several: the working JSFX,
the native variant exactly as embed.py ships it, and JSFX files from earlier releases.
usage: engine.py YSFX_SOURCE_DIR OUT.cpp
"""

import sys
from pathlib import Path

root, out = map(Path, sys.argv[1:])
source = (root / "sources/ysfx.cpp").read_text()
old = """        static const char script[] = {
#include "sfs.inc"
        0};
"""
if source.count(old) != 1:
    raise ValueError("Expected the embedded reader")
out.write_text(
    "#include <string>\nstd::string sfs_script;\n"
    + source.replace(old, "        const char* script = sfs_script.c_str();\n")
    # The JSFX keeps the Lift points in its own memory. A check writes them there, as the editor does.
    + '\nextern "C" double* sfs_ram(ysfx_t* fx,unsigned a){ int n=0; return NSEEL_VM_getramptr(fx->vm.get(),a,&n); }\n'
)
# REAPER reports how many values are left while a state loads. Stock ysfx always answers 0.
files = (root / "sources/ysfx_api_file.cpp").read_text()
old = """int32_t ysfx_serializer_t::avail()
{
    if (m_write)
        return -1;
    else
        return 0;
"""
if files.count(old) != 1:
    raise ValueError("Expected the serializer")
out.with_name("sfs_lab_file.cpp").write_text(
    files.replace(old, old.replace("return 0;", "return m_buffer ? (int32_t)((m_buffer->size() - m_pos) / 4) : 0;"))
)
