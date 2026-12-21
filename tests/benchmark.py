# SPDX-License-Identifier: GPL-3.0-or-later
"""Interleave baseline and candidate on identical 32-second stereo renders."""

import argparse
import statistics
import subprocess
from pathlib import Path

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument(
    "directory", type=Path, help="directory containing the test executables"
)
args = parser.parse_args()
data = {"sfs_reference": [], "sfs_js": [], "sfs_embedded": []}
for n in range(12):
    for name in list(data) if n % 2 == 0 else list(reversed(data)):
        line = subprocess.check_output(
            [args.directory.resolve() / name, "bench"], text=True
        )
        seconds, last = map(float, line.split())
        if n:
            data[name].append(seconds)
for name, times in data.items():
    print(name, times, "median CPU seconds", statistics.median(times))
baseline = statistics.median(data["sfs_reference"])
for name in ("sfs_js", "sfs_embedded"):
    savings = 100 * (1 - statistics.median(data[name]) / baseline)
    print(f"{name} CPU time saved {savings:.2f}%")
