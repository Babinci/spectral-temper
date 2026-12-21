# SPDX-License-Identifier: GPL-3.0-or-later
"""Privacy, licensing, and public-text hygiene checks for the release gate.

Fails on:
- forbidden AI/agent filenames (CLAUDE.md, AGENTS.md, etc.)
- third-person narration about the author (outside allow-listed copyright/author lines)
- AI-process words, model/agent names, or internal review markers in public text
- local workstation paths, private hostnames/domains, other project names, personal emails, or secret tokens
- risky competitor/brand product references in public text
- relative Markdown links inside docs/RELEASE-NOTES.md (which 404 on GitHub Releases)
- missing SPDX licence headers on code/script/installer files
- missing required third-party legal/trademark notices
- non-ASCII bytes in JSFX sources
- Co-Authored-By trailers, AI/agent words, third-person narration, or personal emails in Git commit messages or author/committer/tagger identities
"""
import argparse
import hashlib
import os
import re
import subprocess
import sys
from pathlib import Path

SKIP_DIRS = {
    ".git",
    "build",
    "build-gate",
    "stage",
    "dist",
    "__pycache__",
    ".venv",
    ".pytest_cache",
}

BINARY_SUFFIXES = {
    ".png", ".jpg", ".jpeg", ".gif", ".webp", ".ico", ".icns",
    ".ttf", ".otf", ".woff", ".woff2",
    ".wav", ".flac", ".mp3",
    ".zip", ".gz", ".tar", ".exe",
    ".so", ".dll", ".dylib", ".a", ".o", ".obj",
    ".ppm", ".csv",
}

# Verbatim upstream licences and the checker/test files that define these patterns.
ALLOW_THIRD_PARTY_FILES = {
    "LICENSE",
    "assets/fonts/IBM-Plex-OFL.txt",
}
SKIP_SELF_FILES = {
    "packaging/public_text.py",
    "tests/public_text_test.py",
}

# Forbidden tracked filenames (AI/agent instruction files must never ship publicly).
FORBIDDEN_FILENAME_RE = re.compile(
    r"(?:^|/)(?:claude|agents|gemini|codex|copilot|cursorrules|windsurfrules)(?:\.[A-Za-z0-9_-]+)?$",
    re.I,
)

# Legal notices that legitimately name the author.
ALLOW_AUTHOR_NOTICES = (
    re.compile(r"^\s*author:\s*Wojtek\s*$"),
    re.compile(r"^\s*(?://\s*|#\s*)?Copyright\s+\d{4}(?:[-\u2013]\d{4})?\s+Wojtek\s+and\s+contributors\b"),
)

# Third-party credit markers (kept intact; never exempt AI-process terms).
ALLOW_THIRD_PARTY_CREDITS = (
    "chmaha",
    "Robbert van der Helm",
    "Jean Pierre Cimalando",
    "Julien Pommier",
    "Steinberg Media Technologies",
    "IBM Corporation",
)

AUTHOR_NAME_RE = re.compile(r"\bwojtek\b", re.I)

THIRD_PERSON_RULES = (
    ("author-third-person", re.compile(r"\bhis\s+(?:call|request|words|ask|decision|voice)\b", re.I)),
    ("author-third-person", re.compile(r"\bhe\s+(?:asked|said|wants|wanted|told|requested|decided)\b", re.I)),
    ("author-third-person", re.compile(r"\bthe\s+owner\b", re.I)),
    ("author-third-person", re.compile(r"\bthe\s+author\s+(?:asked|said|wants|wanted|told|requested|decided)\b", re.I)),
    ("author-third-person", re.compile(r"\bthe\s+author['\u2019]s\s+(?:call|request|words|ask)\b", re.I)),
    ("author-third-person", re.compile(r"\bthe\s+user\s+(?:asked|said|wants|wanted|told|requested)\b", re.I)),
    ("author-third-person", re.compile(r"\b(?:by\s+the\s+maintainer|the\s+maintainer['\u2019]s)\b", re.I)),
    ("author-third-person", re.compile(r"\bas\s+requested\b", re.I)),
)

AI_PROCESS_RULES = (
    ("ai-process", re.compile(r"\b(?:claude|anthropic|gemini|openai|chatgpt|gpt-[345o]|codex|copilot|antigravity|windsurf)\b", re.I)),
    ("ai-process", re.compile(r"\b(?:gemini[\s-]+neon|neon\s*\(\s*x?high\s*\)|sfs-neon|agy_swarm)\b", re.I)),
    ("ai-process", re.compile(r"\b(?:orchestrator|subagent|sub-agent|ai[\s-]+agent|coding\s+agent|coding\s+assistants?|agent\s+loop|ai[\s-]+assisted|assisted\s+development|llm[\s-]+generated|ai[\s-]+generated|prompt\s+engineered|llm\s+proxy|meat\s+proxy)\b", re.I)),
    ("ai-process", re.compile(r"\bco-authored-by\s*:", re.I)),
    ("ai-process", re.compile(r"\boracle\s+(?:verdict|gate|review)\b", re.I)),
)

PRIVATE_PATH_RE = re.compile(
    r"(?:/home/[A-Za-z0-9._-]{2,}|/Users/[A-Za-z0-9._-]{2,}|/mnt/[A-Za-z0-9._-]+|[A-Za-z]:[\\/]+Users[\\/]+[A-Za-z0-9._-]{2,})"
)

# Keep the denylist out of public prose and fixtures. These fingerprints
# avoid publishing literal names. They do not protect against guessing.
PRIVATE_MARKERS = {
    "a25fa30691f6f3b0bea9d6e498a0fe728c99114f006c7e70188621a13460c99f": "private-host",
    "2ce34df8eaf17d710db15873a70fabbb0ddf82b9a10f8e9327ed9e251400199f": "private-host",
    "309c45c2b93028be1588a64557069e6a25a403ac77fc74454feb92ed3c1e29a6": "private-host",
    "cd133781b39536daa043f5bf1de4b6e61e680dba19581020293f31171bdbab97": "private-host",
    "05c22450ef0c5ef1a4b3e69a59bcd1cdc6261e740198e25f57aaf94ee070bc15": "private-host",
    "261b5b417c50b090549a0e33a75defd43f1944e0c53ab9feac1d9d1b8d82a6a8": "private-host",
    "df7c9f5e2a22707a7aaadfe9b1c8bb72038f777cc337599fcd72bba6948aecbc": "private-host",
    "95f39d59a6c4d90ebfe23b48e344e52c6dbfa50a2982b1d0c46d7d15c3099114": "private-host",
    "9cff8637fcee7c16a3179ed27cc665a95ba3a2f099a5b6fa23f70603a452f968": "private-project",
    "2057daf89a0c46b5cb3894b70cea9a532c72e6bf73dc9403539b1f5d1b1be256": "private-project",
    "a3af9383b8ba6598197c665221195d12cd51fbe2c775dfcafc55b41938e1ab06": "private-project",
    "572c786f5b0ad95abc5006ffaa57e30405a2972f337e3b842240920d7fb81625": "private-project",
}


def private_markers(text: str) -> set[str]:
    """Match whole words, two-word names and hosts with up to two hyphens."""
    # Include the extra letter equivalents accepted by re.IGNORECASE.
    text = text.translate(str.maketrans("İıſ", "iis")).lower()
    hits = set()
    words = list(re.finditer(r"\w+", text))
    for i, word in enumerate(words):
        candidates = [word[0]]
        if i:
            gap = text[words[i - 1].end():word.start()]
            if gap.isspace():
                candidates.append(words[i - 1][0] + " " + word[0])
            if gap == "-":
                candidates.append(text[words[i - 1].start():word.end()])
                if i > 1 and text[words[i - 2].end():words[i - 1].start()] == "-":
                    candidates.append(text[words[i - 2].start():word.end()])
        for name in candidates:
            if rule := PRIVATE_MARKERS.get(hashlib.sha256(name.encode()).hexdigest()):
                hits.add(rule)
    return hits



SECRET_TOKEN_RE = re.compile(
    r"(?:\bghp_[A-Za-z0-9]{20,}\b|\bgho_[A-Za-z0-9]{20,}\b|\bgithub_pat_[A-Za-z0-9_]{20,}\b|\bsk-[A-Za-z0-9]{20,}\b|\bAIza[0-9A-Za-z_-]{30,}\b|-----BEGIN [A-Z ]*PRIVATE KEY-----)"
)

BRAND_REFERENCE_RE = re.compile(
    r"\b(?:oeksound|soothe2?|fabfilter|pro-q\s*\d*|gullfoss|soundtheory|izotope|smooth\s+operator|trackspacer|wavesfactory|dseq|tdr\s+nova|mspectraldynamics)\b",
    re.I,
)

EMAIL_RE = re.compile(r"\b[A-Za-z0-9._%+-]+@[A-Za-z0-9.-]+\.[A-Za-z]{2,}\b")
ALLOW_EMAIL_RE = re.compile(
    r"(?:@users\.noreply\.github\.com$|@example\.(?:invalid|com|org)$|^M1i0W@g8\.kHz$)",
    re.I,
)
ALLOW_COMMIT_EMAIL_RE = re.compile(
    r"(?:@users\.noreply\.github\.com$|@example\.invalid$)",
    re.I,
)
AI_IDENTITY_NAME_RE = re.compile(
    r"\b(?:claude|anthropic|gemini|openai|chatgpt|codex|copilot|antigravity|windsurf|fable|assistant|agent|bot)\b",
    re.I,
)
COMMIT_EXTRA_AI_RULES = (
    ("ai-process", re.compile(r"\b(?:greek\s+oracle|oracle\s+dsp|claude[\s-]+(?:opus|sonnet|haiku|fable))\b", re.I)),
)

REL_MD_LINK_RE = re.compile(r"\]\((?!https?://|#|mailto:)([^)\s]+)\)")

SPDX_SUFFIXES = {".py", ".cpp", ".h", ".iss", ".jsfx"}
SPDX_EXACT_PATHS = {"tools/gate", "tools/release"}
SPDX_SKIP_PATHS = {"src/native/engine-abi.txt"}


def _strip_allowed_author_notice(line: str) -> str:
    for rx in ALLOW_AUTHOR_NOTICES:
        m = rx.match(line)
        if m:
            return line[m.end():]
    return line


def scan_text(rel_path: str, text: str) -> list[str]:
    """Return a list of violation messages for one text file."""
    if rel_path in ALLOW_THIRD_PARTY_FILES or rel_path in SKIP_SELF_FILES:
        return []
    hits: list[str] = []
    if FORBIDDEN_FILENAME_RE.search(rel_path):
        hits.append(f"{rel_path}: [forbidden-filename] AI/agent instruction file must not be tracked publicly")

    lines = text.splitlines()
    for lineno, line in enumerate(lines, 1):
        snippet = line.strip()[:140]

        remainder = _strip_allowed_author_notice(line)
        if m := AUTHOR_NAME_RE.search(remainder):
            hits.append(f"{rel_path}:{lineno}: [author-third-person] {m.group(0)!r} in {snippet}")

        for rule in sorted(private_markers(line)):
            hits.append(f"{rel_path}:{lineno}: [{rule}] private name")
        for rule, rx in (*THIRD_PERSON_RULES, *AI_PROCESS_RULES):
            if m := rx.search(line):
                hits.append(f"{rel_path}:{lineno}: [{rule}] {m.group(0)!r} in {snippet}")

        if m := PRIVATE_PATH_RE.search(line):
            hits.append(f"{rel_path}:{lineno}: [private-path] {m.group(0)!r} in {snippet}")

        if m := SECRET_TOKEN_RE.search(line):
            hits.append(f"{rel_path}:{lineno}: [secret-token] matched secret/token pattern in {snippet}")

        if m := BRAND_REFERENCE_RE.search(line):
            hits.append(f"{rel_path}:{lineno}: [brand-reference] {m.group(0)!r} in {snippet}")

        for m in EMAIL_RE.finditer(line):
            if not ALLOW_EMAIL_RE.search(m.group(0)):
                hits.append(f"{rel_path}:{lineno}: [private-email] {m.group(0)!r} in {snippet}")

        if rel_path == "docs/RELEASE-NOTES.md":
            for m in REL_MD_LINK_RE.finditer(line):
                hits.append(
                    f"{rel_path}:{lineno}: [relative-release-link] {m.group(1)!r} must be an absolute URL for GitHub Releases"
                )
    return hits


def check_spdx(rel_path: str, text: str) -> list[str]:
    """Verify code, script, and installer files carry an SPDX header near the top."""
    if rel_path in SPDX_SKIP_PATHS or rel_path in ALLOW_THIRD_PARTY_FILES:
        return []
    suffix = Path(rel_path).suffix.lower()
    if suffix not in SPDX_SUFFIXES and rel_path not in SPDX_EXACT_PATHS:
        return []
    head = "\n".join(text.splitlines()[:6])
    if "SPDX-License-Identifier:" not in head:
        return [f"{rel_path}:1: [missing-spdx] missing SPDX-License-Identifier header in top 6 lines"]
    return []


def check_required_notices(root: Path) -> list[str]:
    """Verify required trademark and third-party licensing notices remain present."""
    hits: list[str] = []
    notices_path = root / "THIRD-PARTY-NOTICES.md"
    if not notices_path.exists():
        hits.append("THIRD-PARTY-NOTICES.md: [missing-legal-notice] file is missing")
    else:
        notices = notices_path.read_text(encoding="utf-8")
        for needle, label in (
            ("registered trademark of Steinberg Media Technologies GmbH", "Steinberg VST registered-trademark notice"),
            ("Independent JPEG Group", "JUCE IJG JPEG notice"),
            ("eel2-gas", "eel2-gas notice"),
            ("SIL Open Font License 1.1", "IBM Plex Sans OFL notice"),
        ):
            if needle not in notices:
                hits.append(f"THIRD-PARTY-NOTICES.md: [missing-legal-notice] missing {label}")

    credits_path = root / "CREDITS.md"
    if credits_path.exists():
        credits = credits_path.read_text(encoding="utf-8")
        for needle, label in (
            ("registered trademark of Steinberg Media Technologies GmbH", "Steinberg VST registered-trademark notice"),
            ("Independent JPEG Group", "JUCE IJG JPEG notice"),
            ("eel2-gas", "eel2-gas notice"),
        ):
            if needle not in credits:
                hits.append(f"CREDITS.md: [missing-legal-notice] missing {label}")

    stage_path = root / "packaging/stage.py"
    if stage_path.exists():
        stage = stage_path.read_text(encoding="utf-8")
        for needle, label in (
            ("THIRD-PARTY-NOTICES.md", "THIRD-PARTY-NOTICES.md staging"),
            ("eel2-gas", "eel2-gas-LICENSE.txt staging"),
            ("BRAINSTORM.md", "BRAINSTORM.md exclusion from staged docs"),
        ):
            if needle not in stage:
                hits.append(f"packaging/stage.py: [missing-legal-notice] missing {label}")
    return hits


def scan_repo(root: Path) -> list[str]:
    """Scan all public text files under root and return any violations."""
    root = Path(root).resolve()
    hits: list[str] = []
    for dirpath, dirnames, filenames in os.walk(root):
        rel_dir = Path(dirpath).resolve().relative_to(root)
        dirnames[:] = sorted(
            d for d in dirnames
            if d not in SKIP_DIRS and not (rel_dir == Path(".") and d.startswith("build-"))
        )
        for name in sorted(filenames):
            path = Path(dirpath) / name
            if path.suffix.lower() in BINARY_SUFFIXES:
                continue
            rel = path.relative_to(root).as_posix()
            if rel in ALLOW_THIRD_PARTY_FILES or rel in SKIP_SELF_FILES:
                continue
            raw = path.read_bytes()
            if path.suffix.lower() == ".jsfx" and any(b >= 128 for b in raw):
                hits.append(f"{rel}: [jsfx-ascii] non-ASCII byte found in JSFX source")
            try:
                text = raw.decode("utf-8")
            except UnicodeDecodeError:
                continue
            hits.extend(scan_text(rel, text))
            hits.extend(check_spdx(rel, text))
    hits.extend(check_required_notices(root))
    return hits


def scan_commit_message(label: str, message: str) -> list[str]:
    """Scan a Git commit or tag message for trailers, AI/agent words, third-person text, or personal emails."""
    hits: list[str] = []
    for lineno, line in enumerate(message.splitlines(), 1):
        snippet = line.strip()[:140]
        if m := AUTHOR_NAME_RE.search(line):
            hits.append(f"{label}:{lineno}: [commit-author-name] {m.group(0)!r} in {snippet}")
        for rule in sorted(private_markers(line)):
            hits.append(f"{label}:{lineno}: [commit-{rule}] private name")
        for rule, rx in (*THIRD_PERSON_RULES, *AI_PROCESS_RULES, *COMMIT_EXTRA_AI_RULES):
            if m := rx.search(line):
                hits.append(f"{label}:{lineno}: [commit-{rule}] {m.group(0)!r} in {snippet}")
        if m := PRIVATE_PATH_RE.search(line):
            hits.append(f"{label}:{lineno}: [commit-private-path] {m.group(0)!r} in {snippet}")
        if m := SECRET_TOKEN_RE.search(line):
            hits.append(f"{label}:{lineno}: [commit-secret-token] matched secret/token pattern in {snippet}")
        if m := BRAND_REFERENCE_RE.search(line):
            hits.append(f"{label}:{lineno}: [commit-brand-reference] {m.group(0)!r} in {snippet}")
        for m in EMAIL_RE.finditer(line):
            if not ALLOW_COMMIT_EMAIL_RE.search(m.group(0)):
                hits.append(f"{label}:{lineno}: [commit-private-email] {m.group(0)!r} in {snippet}")
    return hits


def scan_commit_identity(label: str, role: str, name: str, email: str) -> list[str]:
    """Verify commit author/committer/tagger name and email use a safe public noreply identity."""
    hits: list[str] = []
    clean_name = (name or "").strip()
    clean_email = (email or "").strip().strip("<>")
    if not clean_email or not ALLOW_COMMIT_EMAIL_RE.search(clean_email):
        hits.append(
            f"{label}: [commit-identity-email] {role} email {clean_email!r} must use @users.noreply.github.com"
        )
    if AI_IDENTITY_NAME_RE.search(clean_name) or AI_IDENTITY_NAME_RE.search(clean_email):
        hits.append(f"{label}: [commit-identity-ai] {role} identity {clean_name!r} <{clean_email}> matches AI/agent marker")
    if private_markers(clean_name) or private_markers(clean_email):
        hits.append(f"{label}: [commit-identity-private] {role} identity matches private marker")
    return hits


def scan_git_history(root: Path, rev_range: str = "--all") -> list[str]:
    """Scan Git commits (and annotated tags when rev_range == '--all') for identity and message hygiene."""
    root = Path(root).resolve()
    if not (root / ".git").exists():
        return []
    cmd = ["git", "-C", str(root), "log", "--format=%H%x1f%an%x1f%ae%x1f%cn%x1f%ce%x1f%B%x1e", rev_range]
    res = subprocess.run(cmd, capture_output=True, text=True)
    if res.returncode != 0:
        return [f"git log {rev_range} failed: {res.stderr.strip()[:200]}"]
    hits: list[str] = []
    for rec in res.stdout.split("\x1e"):
        rec = rec.lstrip("\n")
        if not rec.strip():
            continue
        parts = rec.split("\x1f", 5)
        if len(parts) != 6:
            continue
        sha, an, ae, cn, ce, body = parts
        label = f"commit {sha[:12]}"
        hits.extend(scan_commit_identity(label, "author", an, ae))
        hits.extend(scan_commit_identity(label, "committer", cn, ce))
        hits.extend(scan_commit_message(label, body))
    if rev_range == "--all":
        t_res = subprocess.run(
            ["git", "-C", str(root), "for-each-ref", "--format=%(refname:short)%x1f%(objecttype)%x1f%(taggername)%x1f%(taggeremail)%x1f%(contents)%x1e", "refs/tags/"],
            capture_output=True, text=True,
        )
        if t_res.returncode == 0:
            for rec in t_res.stdout.split("\x1e"):
                rec = rec.lstrip("\n")
                if not rec.strip():
                    continue
                parts = rec.split("\x1f", 4)
                if len(parts) != 5 or parts[1] != "tag":
                    continue
                tname, _, tagger_name, tagger_email, tbody = parts
                label = f"tag {tname}"
                hits.extend(scan_commit_identity(label, "tagger", tagger_name, tagger_email))
                hits.extend(scan_commit_message(label, tbody))
    return hits


def _git_config_value(root: Path, key: str) -> str:
    res = subprocess.run(["git", "-C", str(root), "config", "--get", key], capture_output=True, text=True)
    return res.stdout.strip() if res.returncode == 0 else ""


def check_commit_msg_file(msg_path: Path, root: Path | None = None) -> list[str]:
    """Check a staged commit message file and active Git author/committer identity (for commit-msg hook)."""
    raw = Path(msg_path).read_text(encoding="utf-8", errors="replace")
    kept_lines: list[str] = []
    for line in raw.splitlines():
        if line.startswith("# ------------------------ >8 ------------------------"):
            break
        if line.startswith("#"):
            continue
        kept_lines.append(line)
    hits = scan_commit_message("commit-msg", "\n".join(kept_lines))
    repo = Path(root).resolve() if root is not None else Path(__file__).resolve().parents[1]
    if (repo / ".git").exists():
        an = os.environ.get("GIT_AUTHOR_NAME") or _git_config_value(repo, "user.name")
        ae = os.environ.get("GIT_AUTHOR_EMAIL") or _git_config_value(repo, "user.email")
        cn = os.environ.get("GIT_COMMITTER_NAME") or _git_config_value(repo, "user.name")
        ce = os.environ.get("GIT_COMMITTER_EMAIL") or _git_config_value(repo, "user.email")
        hits.extend(scan_commit_identity("commit-msg", "author", an, ae))
        hits.extend(scan_commit_identity("commit-msg", "committer", cn, ce))
    return hits


def check_repo(root: Path) -> None:
    hits = scan_repo(root) + scan_git_history(root, "--all")
    if hits:
        raise SystemExit(
            "Public-text privacy/voice/licensing/commit check failed:\n" + "\n".join("  " + h for h in hits)
        )


def _main() -> None:
    ap = argparse.ArgumentParser(description="Public-text, licensing, and commit-hygiene check.")
    ap.add_argument("--commit-msg", type=Path, help="Check a commit message file and active Git identity")
    ap.add_argument("--git-rev", help="Check Git commit history reachable from this rev (e.g. HEAD or --all)")
    ap.add_argument("--repo", type=Path, default=Path(__file__).resolve().parents[1], help="Repository root")
    args = ap.parse_args()
    if args.commit_msg is not None:
        hits = check_commit_msg_file(args.commit_msg, args.repo)
        if hits:
            raise SystemExit(
                "Commit message/identity hygiene check failed:\n" + "\n".join("  " + h for h in hits)
            )
        return
    if args.git_rev is not None:
        hits = scan_git_history(args.repo, args.git_rev)
        if hits:
            raise SystemExit(
                "Git commit hygiene check failed:\n" + "\n".join("  " + h for h in hits)
            )
        print(f"Git commit hygiene check OK ({args.git_rev})")
        return
    check_repo(args.repo)
    print("Public-text privacy/voice/licensing/commit check OK")


if __name__ == "__main__":
    _main()
