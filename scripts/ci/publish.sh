#!/usr/bin/env bash
# Publishes packs/ as the release of a version. It stays a draft that nobody sees until every file has arrived.
set -euo pipefail
cd "$(dirname "$0")/../.."
tag="v$1"
state=$(gh release view "$tag" --repo "$GITHUB_REPOSITORY" --json isDraft --jq .isDraft 2> /dev/null || echo none)
if [ "$state" = false ]; then echo "$tag is published already"; exit 0; fi
# Left by a run that did not get to its end.
if [ "$state" = true ]; then gh release delete "$tag" --repo "$GITHUB_REPOSITORY" --yes; fi
python3 scripts/ci/release-notes.py > notes.md
gh release create "$tag" packs/* --repo "$GITHUB_REPOSITORY" --target "$GITHUB_SHA" --title "Vein $1" --notes-file notes.md --draft
gh release edit "$tag" --repo "$GITHUB_REPOSITORY" --draft=false --latest
echo "Published $tag" >> "$GITHUB_STEP_SUMMARY"
