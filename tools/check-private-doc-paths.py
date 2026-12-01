#!/usr/bin/env python3
# XFOIL.next
#
# Copyright (C) 2026 Olaf Frommann
# https://github.com/of33/XFOIL.next
#
# XFOIL.next is based on XFOIL 6.99 by Mark Drela and
# Harold Youngren.
#
# This program is free software: you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation, either version 3 of the License, or
# (at your option) any later version.
#
# This program is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with this program. If not, see <https://www.gnu.org/licenses/>.
#
# SPDX-License-Identifier: GPL-3.0-or-later

"""Reject tracked private/local documentation paths.

The protected roots are intentionally local-only and must never be part of
the public Git tree. This gate uses Git paths, not working-tree ignores, so a
temporary $GIT_DIR/info/exclude rule cannot hide a tracked file.
"""

from __future__ import annotations

import argparse
import subprocess
import sys
from pathlib import Path

PROTECTED_ROOTS = (
    "docs/gui",
    "docs/library",
    "docs/xfoil.next-library",
)


def normalize(path: str) -> str:
    return path.replace("\\", "/").strip("/")


def is_protected(path: str) -> bool:
    path = normalize(path)
    return any(path == root or path.startswith(root + "/")
               for root in PROTECTED_ROOTS)


def matching_paths(paths: list[str]) -> list[str]:
    return sorted(path for path in paths if is_protected(path))


def self_test() -> None:
    allowed = [
        "docs/public-api.md",
        "docs/gui.md",
        "docs/library.md",
        "docs/xfoil.next-library.md",
        "tools/check-private-doc-paths.py",
    ]
    forbidden = [
        "docs/gui",
        "docs/gui/file.txt",
        "docs/library",
        "docs/library/deep/file.tex",
        "docs/xfoil.next-library",
        "docs/xfoil.next-library/sections/01-introduction.tex",
    ]
    if matching_paths(allowed):
        raise SystemExit("FAIL: allowed path classified as protected")
    matched = matching_paths(forbidden)
    if matched != sorted(forbidden):
        raise SystemExit("FAIL: protected path was not rejected")
    print("private documentation path gate self-test: PASS")


def git_paths(root: Path) -> list[str]:
    result = subprocess.run(
        ["git", "-C", str(root), "ls-files", "--",
         *PROTECTED_ROOTS],
        text=True,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
    )
    if result.returncode != 0:
        detail = result.stderr.strip()
        raise SystemExit(
            "ERROR: git ls-files failed" + (f": {detail}" if detail else ""))
    return [line for line in result.stdout.splitlines() if line.strip()]


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Reject tracked private documentation paths.")
    parser.add_argument("--root", default=".", help="repository root")
    parser.add_argument("--self-test", action="store_true",
                        help="run synthetic path-classification tests")
    args = parser.parse_args()
    if args.self_test:
        self_test()
        return 0

    paths = git_paths(Path(args.root).resolve())
    offenders = matching_paths(paths)
    if offenders:
        print("ERROR: private/local documentation paths are tracked:",
              file=sys.stderr)
        for path in offenders:
            print(f"  {path}", file=sys.stderr)
        return 1
    print("private documentation path gate: OK "
          "(0 tracked files under protected roots)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
