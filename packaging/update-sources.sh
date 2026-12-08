#!/usr/bin/env bash
# Pin packaging/sources to the current tips of the forks' wine-teams branches.
set -euo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
. "$HERE/sources"
dxvk=$(git ls-remote "$DXVK_REPO" refs/heads/wine-teams | cut -f1)
session=$(git ls-remote "$SESSION_REPO" refs/heads/wine-teams | cut -f1)
[[ -n $dxvk && -n $session ]] || { echo "could not read the forks' wine-teams branches" >&2; exit 1; }
sed -i -e "s/^DXVK_COMMIT=.*/DXVK_COMMIT=$dxvk/" -e "s/^SESSION_COMMIT=.*/SESSION_COMMIT=$session/" "$HERE/sources"
echo "DXVK $dxvk"
echo "sg-session $session"
