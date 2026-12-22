#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Bring Felucca's newest fixes under the XEN work: rebase main on upstream/main, update the submodules,
# run the XEN tests, push.
#   tools/xen/sync_upstream.sh
set -e
cd "$(dirname "$0")/../.."
[ -z "$(git status --porcelain --untracked-files=no)" ] || { echo "sync: commit or stash your changes first"; exit 1; }
git fetch upstream
git rebase upstream/main
git submodule update --init
sh tools/xen/test.sh
git push --force-with-lease origin main
