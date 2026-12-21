# SPDX-License-Identifier: GPL-3.0-or-later
"""Remove JUCE 7's unused window snapshot call, unavailable in the macOS 15 SDK."""
from pathlib import Path
import sys
if sys.platform == "darwin":
    path = Path("modules/juce_gui_basics/native/juce_Windowing_mac.mm")
    code = path.read_text()
    if "CGWindowListCreateImage" in code:
        start = code.index("{", code.index("static Image createNSWindowSnapshot (NSWindow* nsWindow)"))
        end = code.index("\n}", start)
        code = code[:start] + """{
    // Spectral Temper does not capture native windows.
    ignoreUnused (nsWindow);
    return {};""" + code[end:]
        path.write_text(code)
