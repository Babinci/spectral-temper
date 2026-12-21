#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Verify packaging/public_text.py and packaging/check-release.py catch third-person
author narration, AI-process words, forbidden filenames, private hosts/paths/emails,
secret tokens, risky competitor references, relative release-notes links, missing SPDX
headers, missing legal notices, and non-ASCII JSFX while allowing legal copyright/author
notices and third-party credits."""
import hashlib
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "packaging"))
import public_text  # noqa: E402

failures = 0


def check(ok, what):
    global failures
    print(("PASS " if ok else "FAIL ") + what)
    failures += not ok


# 1. Real repository must be completely clean.
real_hits = public_text.scan_repo(ROOT)
check(real_hits == [], f"current repository is clean (got {len(real_hits)} hits: {real_hits[:5]})")

# 2. Allow-listed copyright/author lines and third-party credits pass.
good_doc = "\n".join([
    "author:Wojtek",
    "// Copyright 2026 Wojtek and contributors",
    "Copyright 2026 Wojtek and contributors. GPL-3.0-or-later.",
    "This project began with chmaha's Intelligent Spectral Compressor, a port of Robbert van der Helm's Spectral Compressor.",
    "Removed boxy borders and neon gradients.",
    "The user clicks Check for updates; User-Agent: Spectral-Temper.",
    "loop(32, i += 1;);",
    "git config user.email t@example.invalid",
    "const juce::File home(\"/home/u\");",
])
check(public_text.scan_text("README.md", good_doc) == [], "allow-listed copyright/author notices and third-party credits pass")

# 3. Planted violations across every enforced rule class must fail.
planted_cases = [
    ("forbidden filename CLAUDE.md", "CLAUDE.md", "# Guide", "forbidden-filename"),
    ("forbidden filename AGENTS.md", "AGENTS.md", "# Guide", "forbidden-filename"),
    ("third-person author bio", "README.md", "Wojtek's earlier point editor began as an extension.", "author-third-person"),
    ("author call narration", "tools/attest.py", "a stable release is Wojtek's call, tag it by hand", "author-third-person"),
    ("pronoun request narration", "docs/NOTES.md", "Implemented because he asked for a wider slider.", "author-third-person"),
    ("his call narration", "tools/release", "Refused because that release is his call.", "author-third-person"),
    ("maintainer third-person", "CONTRIBUTING.md", "Tagged manually by the maintainer.", "author-third-person"),
    ("as requested narration", "docs/NOTES.md", "Updated the spacing as requested.", "author-third-person"),
    ("extra author mention on copyright line", "README.md", "Copyright 2026 Wojtek and contributors. Built for Wojtek.", "author-third-person"),
    ("AI model name (Claude)", "PROVENANCE.md", "The port also notes assistance from Claude.", "ai-process"),
    ("AI model name (Gemini)", "README.md", "Drafted with Gemini Neon (xhigh).", "ai-process"),
    ("coding assistant wording", "CONTRIBUTING.md", "Guide for contributors and coding assistants.", "ai-process"),
    ("Co-Authored-By trailer", "CHANGELOG.md", "Co-Authored-By: Example Bot <bot@example.com>", "ai-process"),
    ("AI assisted development", "PROVENANCE.md", "Project means additions including its assisted development.", "ai-process"),
    ("AI orchestrator/agent", "tools/gate", "# Run by the orchestrator agent loop.", "ai-process"),
    ("Oracle verdict marker", "Effects/Spectral Flex Shaper.jsfx", "// Oracle verdict: lock out typing", "ai-process"),
    ("private home path", "docs/INSTALL.md", "Copied from /home/tester/work/plugin.", "private-path"),
    ("private /mnt path", "docs/TESTING.md", "Saved output in /mnt/volume/fixtures/test.", "private-path"),
    ("private domain/host", "docs/BRAINSTORM.md", "Endpoint https://feedback.examplefixture.invalid/v1/sfs", "private-host"),
    ("private workstation host", "docs/TESTING.md", "Verified on demo-ai-pc.", "private-host"),
    ("other private project", "README.md", "Tested on the Demo  Mix vocal bus.", "private-project"),
    ("private email address", "README.md", "Contact maintainer@personal-domain.example for builds.", "private-email"),
    ("secret GitHub PAT", "docs/TESTING.md", "TOKEN=ghp_1234567890abcdefghij1234567890abcd", "secret-token"),
    ("competitor brand reference", "README.md", "Works like Soothe2 and FabFilter Pro-Q.", "brand-reference"),
    ("relative release-notes link", "docs/RELEASE-NOTES.md", "Earlier changes are in the [changelog](../CHANGELOG.md).", "relative-release-link"),
]
# Plant synthetic labels so the tests themselves contain no private names.
markers = {hashlib.sha256(name.encode()).hexdigest(): kind for name, kind in (
    ("demo-ai-pc", "private-host"), ("examplefixture", "private-host"), ("demo mix", "private-project")
)}
with patch.dict(public_text.PRIVATE_MARKERS, markers):
    for label, rel, line, expected_rule in planted_cases:
        hits = public_text.scan_text(rel, line)
        check(any(f"[{expected_rule}]" in h for h in hits), f"catches planted {label} ({expected_rule})")
    check(not public_text.private_markers("realexamplefixture demo mixer"), "matches whole words only")
    check(any("[commit-private-host]" in h for h in public_text.scan_commit_message("c", "On DEMO-AI-PC.")),
          "checks private labels in messages")
    check(any("[commit-identity-private]" in h for h in public_text.scan_commit_identity(
        "c", "author", "Demo Mix", "tester@users.noreply.github.com")), "checks private labels in identities")

check(
    any("[missing-spdx]" in h for h in public_text.check_spdx("tools/foo.py", "print('hi')\n")),
    "catches missing SPDX header in Python script",
)
check(
    public_text.check_spdx("tools/foo.py", "#!/usr/bin/env python3\n# SPDX-License-Identifier: GPL-3.0-or-later\n") == [],
    "accepts SPDX header after shebang",
)

# 4. End-to-end: packaging/check-release.py fails on a temp repo copy with planted violations.
with tempfile.TemporaryDirectory() as d:
    tmp = Path(d)
    for rel in (
        "version.txt",
        "README.md",
        "CREDITS.md",
        "THIRD-PARTY-NOTICES.md",
        "PROVENANCE.md",
        "CHANGELOG.md",
        "index.xml",
        "docs/INSTALL.md",
        "docs/RELEASE-NOTES.md",
        "Effects/Spectral Flex Shaper.jsfx",
        "packaging/setup.iss",
        "packaging/stage.py",
        "packaging/check-release.py",
        "packaging/public_text.py",
    ):
        dst = tmp / rel
        dst.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(ROOT / rel, dst)

    ok_run = subprocess.run([sys.executable, str(tmp / "packaging/check-release.py")], capture_output=True, text=True)
    check(ok_run.returncode == 0, f"check-release.py passes on clean copy ({ok_run.stdout.strip() or ok_run.stderr.strip()})")

    # Plant a third-person + AI-process line in README.md and demand failure.
    readme = tmp / "README.md"
    readme.write_text(readme.read_text(encoding="utf-8") + "\nWojtek asked Claude to tune the filter.\n", encoding="utf-8")
    bad_run = subprocess.run([sys.executable, str(tmp / "packaging/check-release.py")], capture_output=True, text=True)
    out = bad_run.stdout + bad_run.stderr
    check(bad_run.returncode != 0 and "README.md:" in out and "author-third-person" in out and "ai-process" in out,
          "check-release.py fails on planted README line with author-third-person and ai-process")

    # Restore README and plant a non-ASCII byte in JSFX.
    shutil.copy2(ROOT / "README.md", readme)
    jsfx = tmp / "Effects/Spectral Flex Shaper.jsfx"
    jsfx.write_bytes(jsfx.read_bytes() + "\n// non-ascii \u2014 dash\n".encode("utf-8"))
    bad_jsfx = subprocess.run([sys.executable, str(tmp / "packaging/check-release.py")], capture_output=True, text=True)
    check(bad_jsfx.returncode != 0 and "jsfx-ascii" in (bad_jsfx.stdout + bad_jsfx.stderr),
          "check-release.py fails on non-ASCII byte in JSFX")

    # Restore JSFX and plant a forbidden CLAUDE.md file.
    shutil.copy2(ROOT / "Effects/Spectral Flex Shaper.jsfx", jsfx)
    (tmp / "CLAUDE.md").write_text("# Private notes\n", encoding="utf-8")
    bad_fn = subprocess.run([sys.executable, str(tmp / "packaging/check-release.py")], capture_output=True, text=True)
    check(bad_fn.returncode != 0 and "forbidden-filename" in (bad_fn.stdout + bad_fn.stderr),
          "check-release.py fails on forbidden CLAUDE.md filename")

# 5. Commit message and author/committer identity checks.
check(public_text.scan_git_history(ROOT, "--all") == [], "current repository git history is clean")
check(
    public_text.scan_commit_identity("commit 1", "author", "Babinci", "56366501+Babinci@users.noreply.github.com") == [],
    "accepts Babinci noreply GitHub identity",
)
check(
    any("[commit-identity-email]" in h for h in public_text.scan_commit_identity("commit 1", "author", "Author", "author@mail.example")),
    "rejects personal Gmail author email",
)
check(
    any("[commit-identity-ai]" in h for h in public_text.scan_commit_identity("commit 1", "author", "Claude Bot", "123+bot@users.noreply.github.com")),
    "rejects AI/agent author name",
)
check(
    any("[commit-ai-process]" in h for h in public_text.scan_commit_message("commit 1", "Fix DSP\n\nCo-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>\n")),
    "rejects Co-Authored-By Claude trailer in commit message",
)
check(
    any("[commit-ai-process]" in h for h in public_text.scan_commit_message("commit 1", "Apply Greek Oracle verdict from agent loop")),
    "rejects Oracle/agent-loop wording in commit message",
)
check(
    any("[commit-private-email]" in h for h in public_text.scan_commit_message("commit 1", "Contact dev@mail.example for questions")),
    "rejects personal email in commit message",
)
check(
    any("[commit-author-name]" in h for h in public_text.scan_commit_message("commit 1", "Wojtek asked for wider slider")),
    "rejects third-person author narration in commit message",
)

# 6. End-to-end temp Git repo + --commit-msg CLI check.
with tempfile.TemporaryDirectory() as d:
    repo = Path(d)
    git = lambda *a: subprocess.run(["git", "-C", d, *a], capture_output=True, text=True, check=True)
    git("init", "-q", "-b", "main")
    git("config", "user.name", "Babinci")
    git("config", "user.email", "56366501+Babinci@users.noreply.github.com")
    (repo / "note.txt").write_text("hello\n", encoding="utf-8")
    git("add", "note.txt")
    git("commit", "-q", "-m", "Add note")
    check(public_text.scan_git_history(repo, "--all") == [], "clean temp git repo passes scan_git_history")

    msg_file = repo / "COMMIT_EDITMSG"
    msg_file.write_text("Fix filter gain\n# Comment line ignored\n", encoding="utf-8")
    ok_cli = subprocess.run(
        [sys.executable, str(ROOT / "packaging/public_text.py"), "--repo", str(repo), "--commit-msg", str(msg_file)],
        capture_output=True, text=True,
    )
    check(ok_cli.returncode == 0, "--commit-msg CLI accepts clean message and noreply identity")

    msg_file.write_text("Tune EQ\n\nCo-Authored-By: Claude Fable 5.2 <noreply@anthropic.com>\n", encoding="utf-8")
    bad_cli = subprocess.run(
        [sys.executable, str(ROOT / "packaging/public_text.py"), "--repo", str(repo), "--commit-msg", str(msg_file)],
        capture_output=True, text=True,
    )
    check(bad_cli.returncode != 0 and "commit-ai-process" in (bad_cli.stdout + bad_cli.stderr),
          "--commit-msg CLI refuses Co-Authored-By trailer")

    git("config", "user.email", "personal@mail.example")
    msg_file.write_text("Clean subject\n", encoding="utf-8")
    bad_id_cli = subprocess.run(
        [sys.executable, str(ROOT / "packaging/public_text.py"), "--repo", str(repo), "--commit-msg", str(msg_file)],
        capture_output=True, text=True,
    )
    check(bad_id_cli.returncode != 0 and "commit-identity-email" in (bad_id_cli.stdout + bad_id_cli.stderr),
          "--commit-msg CLI refuses personal git config email")

    (repo / "note.txt").write_text("bad commit\n", encoding="utf-8")
    git("commit", "-qam", "Add feature\n\nCo-Authored-By: Claude <noreply@anthropic.com>")
    hist_hits = public_text.scan_git_history(repo, "--all")
    check(
        any("commit-identity-email" in h for h in hist_hits) and any("commit-ai-process" in h for h in hist_hits),
        "scan_git_history flags both personal email and Co-Authored-By trailer in committed history",
    )

print(f"{'all public-text checks passed' if not failures else f'{failures} public-text checks FAILED'}")
sys.exit(1 if failures else 0)
