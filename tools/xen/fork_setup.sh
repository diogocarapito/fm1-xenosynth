#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# One-time: make your GitHub fork of hugelton/Felucca, point this folder at it and push the XEN work.
#   tools/xen/fork_setup.sh [REPO_NAME]      (default fm1-xenosynth)
# Afterwards: origin = your fork, upstream = hugelton/Felucca. GitHub Actions and Pages are switched on, so the
# push runs .github/workflows/xen.yml: the tests, the virtual FM-1 and the firmware package, published on
# https://<you>.github.io/<REPO_NAME>/
# Needs the GitHub CLI, signed in: brew install gh && gh auth login
set -e
cd "$(dirname "$0")/../.."
NAME="${1:-fm1-xenosynth}"
UPSTREAM=hugelton/Felucca

command -v gh >/dev/null 2>&1 || { echo "fork: brew install gh, then gh auth login"; exit 1; }
gh auth status >/dev/null 2>&1 || { echo "fork: gh auth login first"; exit 1; }
# pushing .github/workflows needs the token's workflow scope
gh auth status 2>&1 | grep -q "workflow" || gh auth refresh -h github.com -s workflow
OWNER=$(gh api user --jq .login)

# 1. the fork (on GitHub only; this folder is already the clone)
if gh repo view "$OWNER/$NAME" >/dev/null 2>&1; then
    echo "fork: $OWNER/$NAME exists"
else
    gh repo fork "$UPSTREAM" --clone=false --fork-name "$NAME"   # (with a repository argument gh adds no remote)
    sleep 3
fi

# 2. remotes: origin = the fork, upstream = Felucca
if git remote get-url upstream >/dev/null 2>&1; then :; else
    if [ "$(git remote get-url origin 2>/dev/null)" = "https://github.com/$UPSTREAM.git" ] ||
       [ "$(git remote get-url origin 2>/dev/null)" = "https://github.com/$UPSTREAM" ]; then
        git remote rename origin upstream
    else
        git remote add upstream "https://github.com/$UPSTREAM.git"
    fi
fi
git remote get-url origin >/dev/null 2>&1 && git remote set-url origin "https://github.com/$OWNER/$NAME.git" ||
    git remote add origin "https://github.com/$OWNER/$NAME.git"
gh auth setup-git

# 3. the whole history (this folder was a shallow copy), then the push
[ "$(git rev-parse --is-shallow-repository)" = true ] && git fetch --unshallow upstream
git push -u origin main

# 4. Actions (off in a new fork) and Pages (deployed by the workflow)
gh api -X PUT "repos/$OWNER/$NAME/actions/permissions" -F enabled=true -f allowed_actions=all >/dev/null
gh api -X POST "repos/$OWNER/$NAME/pages" -f build_type=workflow >/dev/null 2>&1 ||
    gh api -X PUT "repos/$OWNER/$NAME/pages" -f build_type=workflow >/dev/null
gh repo edit "$OWNER/$NAME" --homepage "https://$OWNER.github.io/$NAME/" \
    --description "FM-1 Xenosynth: microtonal additive synth firmware for the M-VAVE FM-1. Any equal division of any period, stretched overtones, live dissonance graph, spectrum and spectrogram. A fork of Felucca by Hügelton Instruments." >/dev/null
gh workflow run xen.yml -R "$OWNER/$NAME" --ref main 2>/dev/null || true

echo "fork: https://github.com/$OWNER/$NAME"
echo "fork: the build: https://github.com/$OWNER/$NAME/actions (about 10 minutes). If that page asks you to"
echo "      enable workflows on this fork, click the green button, then Run workflow on FM-1 Xenosynth."
echo "fork: then the virtual FM-1 and the installer: https://$OWNER.github.io/$NAME/"
