#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""tools/reuse.py: what counts as a change, and when an earlier result may be taken over. Works on a copy of this source."""
import json, re, shutil, sys, tempfile
from datetime import datetime, timedelta, timezone
from importlib.machinery import SourceFileLoader
from importlib.util import module_from_spec, spec_from_loader
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / "tools"), str(ROOT / "tests/e2e")]
sys.dont_write_bytecode = True
import reuse    # noqa: E402
import scripts  # noqa: E402

failures = 0
GATE, NAMES, UNKNOWN = "the gate and its helpers", "names of the code files", "files that no test claims"
EFFECT = "Effects/Spectral Flex Shaper.jsfx"


def check(ok, what):
    global failures
    print(("PASS " if ok else "FAIL ") + what)
    failures += not ok


with tempfile.TemporaryDirectory() as d:
    root = Path(d) / "copy"
    for name in ("src", "tests", "tools", "packaging", "docs", "Effects"):
        shutil.copytree(ROOT / name, root / name, ignore=shutil.ignore_patterns("__pycache__"))
    for name in ("README.md", "CMakeLists.txt", "version.txt"):
        shutil.copy(ROOT / name, root / name)

    def look():
        return reuse.from_source(root, root, reuse.source_files(root))

    def changed_by(edit):
        """Which of the marks that count for every part does an edit change? Put everything back afterwards."""
        keep = Path(d) / "keep"
        shutil.copytree(root, keep)
        before = look()
        edit()
        after = look()
        shutil.rmtree(root)
        keep.rename(root)
        return {k for k in after if after[k] != before[k]}

    def add(name, text="\n# changed\n"):
        def do():
            (root / name).parent.mkdir(exist_ok=True)
            with open(root / name, "a") as f:
                f.write(text)
        return do

    check(changed_by(add("README.md")) == set(), "README: no part that counts for all")
    check(changed_by(add("docs/NEW.md")) == set(), "a new document: the same")
    for name in ("tools/gate", "tools/reuse.py", "tests/e2e/cases.h", "tests/e2e/engine.py", "tests/CMakeLists.txt", "CMakeLists.txt"):
        check(changed_by(add(name)) == {GATE}, f"{name}: everything runs")
    check(changed_by(add("src/New.h")) == {NAMES}, "a new source file: everything runs")
    check(changed_by(add("tests/helper.py")) == {NAMES, UNKNOWN}, "a new file no test claims: everything runs")
    check(changed_by(add("packaging/mac-sdk.py")) == {UNKNOWN}, "a file no test claims: everything runs")
    check(changed_by(lambda: (root / "tests/hover.cpp").unlink()) == {NAMES}, "a deleted test: everything runs")
    check(changed_by(lambda: (root / "src/Feedback.h").rename(root / "src/Report.h")) == {NAMES}, "a renamed file: everything runs")
    version = lambda: (root / "CMakeLists.txt").write_text((root / "CMakeLists.txt").read_text().replace("SpectralTemper VERSION ", "SpectralTemper VERSION 9"))
    check(changed_by(version) == set(), "the version in CMakeLists.txt: seen in the built programs only")

    files = reuse.source_files(ROOT) if (ROOT / ".git").exists() else {}
    gone = [p for group in reuse.CLAIMED.values() for p in group if files and not any(reuse.match(f, (p,)) for f in files) and p != "gate/attestation.json"]
    check(not gone, f"every claim still names a file {gone or ''}")

    # The scripts for the sweeps and the random lives.
    s = (ROOT / EFFECT).read_text()
    v = (ROOT / "version.txt").read_text().strip()
    lives, sound = scripts.without_version(s), scripts.without_window(scripts.without_version(s))
    check(lives == scripts.without_version(s.replace(v, "12.34.56")) and lives != s, "another version number: the same script for the random lives")
    cut = s.index("\n@gfx")
    check("@gfx" not in sound and scripts.without_version(s)[:cut - 20] == sound[:cut - 20], "the script for the sweeps ends where the window starts")
    check(scripts.without_window(scripts.without_version(s[:cut] + s[cut:].replace("gfx_rect", "gfx_line", 5))) == sound, "another window: the same script for the sweeps")
    check(scripts.without_window("@init\na;\n@gfx 10 20\nb;\n@sample\nc;\n") == "@init\na;\n@sample\nc;\n", "a section behind the window stays")
    check(scripts.without_version(s.replace("@init\n", f'@init\nx="{v} ";\n', 1)) != lives, "the version in a new place counts")

    # The filter tests may never be taken over.
    named = re.findall(r'"([^"]+)"', re.search(r"^REUSABLE = \((.*?)\)$", (ROOT / "tools/gate").read_text(), re.M | re.S)[1])
    filters = {"sound shelf", "sound several", "sound bells", "sound edge", "sound steepness", "sound original", "sound fresh", "sound hand", "sound bass", "js_audio", "embedded_audio", "native_audio"}
    check(len(named) == 16 and not filters & set(named) and not any("contract" in n for n in named), "the filter tests always run")

    check([c for c in ("quick", "changed", "full", "check", "nightly", "reads", "prove", "at") if reuse.allowed(c, False)] == ["changed"] and not reuse.allowed("changed", True),
          "only changed takes results over, and not with --fresh")
    loader = SourceFileLoader("gate", str(ROOT / "tools/gate"))
    gate = module_from_spec(spec_from_loader("gate", loader)); loader.exec_module(gate)
    for text, red in (("", True), ("INFO nothing ran\n", True), ("PASS a | b\n", False)):
        g = gate.Gate("full", Path(d), {}, quiet=True)
        part = gate.Part("twin", "random lives", {}); part.texts = [text]; g.parts_seen = {"random lives": part}
        g.stage_lines = [("PASS", "another part | fine")]
        g.record_stage("twin", 1.0)
        check(bool(g.failed) == red, f"a part that says {text.strip() or 'nothing'!r} and exits 0: {'red' if red else 'green'}")

    # Folders and results.
    (root / "box").mkdir(); (root / "box/a.md").write_text("1"); (root / "box/b").write_text("1")
    one = reuse.tree_hash(root / "box", ("*.md",))
    (root / "box/a.md").write_text("2"); two = reuse.tree_hash(root / "box", ("*.md",))
    (root / "box/b").write_text("2"); three = reuse.tree_hash(root / "box", ("*.md",))
    check(one == two != three, "a folder hash sees contents, except where only names count")
    (root / "far").mkdir(); (root / "far/c").write_text("1"); (root / "box/link").symlink_to(root / "far")
    one = reuse.tree_hash(root / "box")
    (root / "far/c").write_text("2")
    check(one != reuse.tree_hash(root / "box"), "a folder hash sees what a link brings in from outside")

    store = reuse.Store(Path(d) / "results")
    inputs = {"program": "1", "compiler": "gcc 13"}
    run = {"text": "PASS a | b\n", "seconds": 5, "commit": "c" * 40, "clean": True, "files": {}}
    check(store.look("hover", inputs) == (None, "no green run yet"), "nothing known: runs")
    store.green("hover", inputs, **run | {"text": ""})
    store.green("hover", inputs, **run | {"text": "INFO nothing ran\n"})
    check(store.look("hover", inputs) == (None, "no green run yet"), "a run without one passed check: not kept")
    store.write("hover", inputs, "green", **run | {"text": ""})
    check(store.look("hover", inputs)[0] is None, "an empty result from before: not taken over")
    store.green("hover", inputs, **run)
    check(store.look("hover", inputs)[0]["text"] == run["text"], "the same inputs after a green run: taken over")
    check(store.look("hover", inputs | {"compiler": "gcc 14"}) == (None, "changed: compiler"), "a new compiler: runs, and says why")
    check(store.look("hover", inputs | {"new thing": "1"}) == (None, "changed: new thing"), "one more input: runs")
    check(store.look("sound null", inputs)[0] is None, "another part never answers")
    store.failed("hover", inputs, "it failed")
    check(store.look("hover", inputs) == (None, "failed before with exactly these inputs"), "green, then red with the same inputs: runs")
    store.green("hover", inputs, **run)
    check(store.look("hover", inputs)[0] is None, "red once, green later: an unsteady test is never taken over")
    old = store.path("lives", inputs)
    store.green("lives", inputs, **run)
    past = (datetime.now(timezone.utc) - reuse.MAX_AGE - timedelta(hours=1)).strftime("%Y-%m-%dT%H:%M:%SZ")
    old.write_text(json.dumps(json.loads(old.read_text()) | {"time": past}))
    check("older than" in store.look("lives", inputs)[1], "an old result: runs")
    old.write_text("{ damaged")
    check(store.look("lives", inputs)[0] is None, "a damaged result file: runs")

print(f"{'all reuse checks passed' if not failures else f'{failures} reuse checks FAILED'}")
sys.exit(1 if failures else 0)
