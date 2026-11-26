#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copies the plugin's tree, as committed, into a clone of the public repository
# (github.com/YearNorth/easy-matrix), without the internal notes, and commits it there. Nothing is
# pushed: check the commit, then push it and tag the release by hand.
#
#   scripts/publish-public.sh <clone of the public repository> "<commit message>"
set -euo pipefail
cd "$(dirname "$0")/.."
target=${1:?clone of the public repository}
message=${2:?commit message}
# Development notes that stay in the private repository.
internal=(STATO_SUITE.md ANALISI_DIPENDENZE_OBS.md REPORT_BUG_COMPATIBILITA.md docs/VALIDATION.md docs/RELEASE_AUDIT_1.0.md)
[ -d "$target/.git" ] || { echo "Not a git clone: $target" >&2; exit 1; }
[ -z "$(git status --porcelain --untracked-files=no)" ] || { echo "Commit first: the public copy is made from HEAD." >&2; exit 1; }
# Everything tracked is replaced, so files removed here go there too.
git -C "$target" rm -rq --ignore-unmatch . > /dev/null
git archive HEAD | tar -x -C "$target"
for file in "${internal[@]}"; do rm -f "$target/$file"; done
git -C "$target" add -A
git -C "$target" commit -q -m "$message"
git -C "$target" log -1 --stat --oneline | tail -3
