#!/usr/bin/env bash
# Builds the public website and puts it online: a commit on the branch gh-pages, which GitHub shows at
# https://sephiroth74.github.io/esp32-photo-frame/. The working folder and the current branch do not change.
set -euo pipefail
cd "$(dirname "$0")/.."

node site/test.mjs
rm -rf build/site
"${PF_PYTHON:-python3}" site/build.py

index=$(mktemp -d)
trap 'rm -rf "$index"' EXIT
export GIT_INDEX_FILE="$index/index"
git --work-tree=build/site add --all --force .
tree=$(git write-tree)

git fetch --quiet origin gh-pages 2>/dev/null && before=$(git rev-parse FETCH_HEAD) || before=""
if [[ -n "$before" && "$(git rev-parse "$before^{tree}")" == "$tree" ]]; then
  echo "The website is already up to date"
  exit 0
fi
commit=$(git commit-tree "$tree" ${before:+-p "$before"} -m "website from $(git rev-parse --short HEAD)")
git push origin "$commit:refs/heads/gh-pages"
