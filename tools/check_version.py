#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 W98SB contributors
"""check_version.py - the release version agrees with itself (`make test`).

win98/include/version.h is the one place the version is kept; the VxD and the
helper take it from there at build time, install/kit.sh and the release
workflow read it. The places that cannot include a header keep a copy,
checked here:

- version.h itself: W98SB_VERSION_STR spells W98SB_VERSION_MAJOR, _MINOR and
  _PATCH;
- install/W98SB.INF: its Product string (Add/Remove Programs) names the
  version;
- the user documents name the version in their first 12 lines: README.md
  (the kit's README.TXT), RELEASE-NOTES.md (RELNOTES.TXT) and
  install/GUIDE.md (GUIDE.TXT);
- RELEASE-NOTES.md has a "## W98SB <version>" heading (the release workflow
  takes the release's text from that section).

Usage: python3 -I tools/check_version.py [repository root]
Prints the version; exits non-zero on a mismatch.
"""
import re
import sys
from pathlib import Path

DOCS = ("README.md", "RELEASE-NOTES.md", "install/GUIDE.md")


def main():
    root = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(__file__).resolve().parents[1]
    hdr = (root / "win98/include/version.h").read_text()
    defs = dict(re.findall(r"^#define[ \t]+(W98SB_(?:VERSION|NAME)_\w+)[ \t]+(.+?)[ \t]*(?:/\*.*)?$", hdr, re.M))
    errors = []
    try:
        nums = [int(defs["W98SB_VERSION_" + k]) for k in ("MAJOR", "MINOR", "PATCH")]
    except (KeyError, ValueError) as e:
        print(f"check_version: version.h: a number is missing or not decimal ({e})")
        return 1
    ver = "%d.%d.%d" % tuple(nums)
    if defs.get("W98SB_VERSION_STR") != f'"{ver}"':
        errors.append(f"version.h: W98SB_VERSION_STR is {defs.get('W98SB_VERSION_STR')}, the numbers say \"{ver}\"")
    name = defs.get("W98SB_NAME_STR", "").strip('"')
    if not name:
        errors.append("version.h: no W98SB_NAME_STR")
    word = r"(?<![\d.])" + re.escape(ver) + r"(?![\d])"

    inf = (root / "install/W98SB.INF").read_text(errors="replace")
    m = re.search(r'^Product\s*=\s*"([^"]*)"', inf, re.M)
    if not m or not re.search(word, m.group(1)) or name not in m.group(1):
        errors.append(f"install/W98SB.INF: the Product string ({m.group(1) if m else None}) does not name {name} {ver}")

    for doc in DOCS:
        head = (root / doc).read_text(errors="replace").splitlines()[:12]
        if not any(re.search(word, line) for line in head):
            errors.append(f"{doc}: the version {ver} is not in its first 12 lines")
        if name and not any(name in line for line in head):
            errors.append(f"{doc}: the name {name} is not in its first 12 lines")

    notes = (root / "RELEASE-NOTES.md").read_text(errors="replace")
    if not re.search(r"^## " + re.escape(name) + " " + re.escape(ver) + r"(?![\d.])", notes, re.M):
        errors.append(f"RELEASE-NOTES.md: no '## {name} {ver}' heading")

    for e in errors:
        print("check_version: " + e)
    if errors:
        return 1
    print(f"== {name} {ver}: version.h, the INF and the user documents agree")
    return 0


if __name__ == "__main__":
    sys.exit(main())
