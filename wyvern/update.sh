#!/bin/bash
# Brings this branch onto upstream's master: fetch, rebase, build, test.
# Stops on a conflict; wyvern/HOOKS.md says what ours does in each file.
set -e
cd "$(git rev-parse --show-toplevel)"
git diff --quiet && git diff --cached --quiet || { echo "update: commit or stash the changes here first"; exit 1; }
git fetch -q upstream master
base=$(git merge-base HEAD upstream/master)
echo "update: $(git rev-list --count "$base..upstream/master") new commits upstream"
git rebase upstream/master || { echo "update: conflicts in:"; git diff --name-only --diff-filter=U; echo "fix, git add, git rebase --continue, run this again"; exit 1; }
for t in test; do wyvern/build.sh $t; done
