#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copies the plugin's tree, as committed, into a clone of the public repository
# (github.com/YearNorth/easy-matrix), without the internal notes, and commits it there. Nothing is
# pushed: check the commit, then push it and tag the release by hand.
#
#   scripts/publish-public.sh <clone> "<commit message>"
#   scripts/publish-public.sh <clone> "<commit message>" --base <public commit>
#   scripts/publish-public.sh <clone> "<commit message>" --reviewed
#
# The copy replaces the whole public tree, so a commit made directly in the public repository
# would be undone. Before copying, the script stops when the clone has changes not committed,
# when it differs from GitHub, or when the copy would take out lines that public commits added.
# Each commit made here carries "Published-From: <private commit>", which marks where the public
# history last matched this repository; commits after it were made elsewhere and must be brought
# here first. --base names that point once, for a history with no mark. --reviewed goes ahead
# when the missing lines were changed on purpose here.
set -euo pipefail
cd "$(dirname "$0")/.."
target=${1:?clone of the public repository}
message=${2:?commit message}
shift 2
base=""
reviewed=0
while [ $# -gt 0 ]; do
  case "$1" in
    --base) base=${2:?--base needs a public commit}; shift 2 ;;
    --reviewed) reviewed=1; shift ;;
    *) echo "Unknown option: $1" >&2; exit 1 ;;
  esac
done
# Development notes that stay in the private repository.
internal=(STATO_SUITE.md ANALISI_DIPENDENZE_OBS.md REPORT_BUG_COMPATIBILITA.md docs/VALIDATION.md docs/RELEASE_AUDIT_1.0.md)
pub() { git -C "$target" "$@"; }
stop() { echo "Stopped: $*" >&2; exit 1; }

[ -d "$target/.git" ] || stop "not a git clone: $target"
[ -z "$(git status --porcelain --untracked-files=no)" ] || stop "commit first: the public copy is made from HEAD."

# 1. Nothing pending in the clone: work there would be overwritten.
[ -z "$(pub status --porcelain)" ] || { pub status --short >&2; stop "the public clone has changes not committed (above). Commit them there, or bring them here, first."; }

# 2. The clone matches GitHub: commits pushed from elsewhere, or not pushed yet, count too.
pub fetch -q origin
branch=$(pub rev-parse --abbrev-ref HEAD)
remote=$(pub rev-parse "origin/$branch")
[ "$(pub rev-parse HEAD)" = "$remote" ] || {
  pub log --oneline --left-right "HEAD...origin/$branch" >&2
  stop "the clone and GitHub differ (< only here, > only on GitHub). Pull or push there first."
}

# 3. Commits made in the public repository since the last publication from here.
if [ -z "$base" ]; then
  base=$(pub log -1 --format=%H --grep='^Published-From: ' HEAD || true)
  [ -n "$base" ] || stop "no commit in the public history says where it was published from. Check it, then pass --base <the last public commit published from here>."
fi
pub cat-file -e "$base^{commit}" 2>/dev/null || stop "--base $base is not a commit of the public clone."
foreign=$(pub rev-list --no-merges "$base..HEAD")
if [ -n "$foreign" ]; then
  echo "Commits made in the public repository after the last publication from here:"
  pub log --oneline "$base..HEAD"
fi

# The copy.
pub rm -rq --ignore-unmatch . > /dev/null
git archive HEAD | tar -x -C "$target"
for file in "${internal[@]}"; do rm -f "$target/$file"; done
pub add -A
restore() { pub reset -q --hard HEAD; pub clean -qfd; }

# 4. What those commits added must still be there: every line they added (longer than a few
# characters, so blank lines and braces do not count) must still be in its file.
if [ -n "$foreign" ]; then
  missing=$(pub diff "$base" HEAD --unified=0 --no-color --no-renames | awk '
    /^\+\+\+ / { file = substr($0, 7); next }
    /^\+/ && file != "dev/null" { line = substr($0, 2); t = line; gsub(/[ \t]/, "", t); if (length(t) > 3) print file "\t" line }' |
    while IFS=$'\t' read -r file line; do
      # grep reads the whole file: with -q it would stop early, git would get SIGPIPE and
      # pipefail would count a line that is there as missing.
      if ! pub show ":$file" 2>/dev/null | grep -xF -- "$line" > /dev/null; then printf '  %s: %s\n' "$file" "$line"; fi
    done | sort -u)
  if [ -n "$missing" ] && [ "$reviewed" = 0 ]; then
    restore
    echo "$missing" | head -40 >&2
    stop "the copy would take out lines that the public commits above added ($(echo "$missing" | wc -l | tr -d ' ') lines, the first above). Bring those commits here and commit, then publish again; if the lines were changed here on purpose, pass --reviewed."
  fi
  [ -z "$missing" ] && echo "Everything those commits added is in the copy."
fi

if pub diff --cached --quiet; then
  echo "Nothing to publish: the public tree already matches HEAD."
  exit 0
fi
pub commit -q -m "$message" -m "Published-From: $(git rev-parse HEAD)"
pub log -1 --stat --oneline | tail -3
