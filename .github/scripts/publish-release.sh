#!/usr/bin/env bash
set -euo pipefail

version=$(tr -d '\r' < VERSION)
tag="v$version"
assets=("packages/X32Rack-$version-Windows-x64.zip" "packages/X32Rack-$version-macOS.pkg")
for asset in "${assets[@]}"; do
  if [[ ! -s "$asset" ]]; then
    echo "Missing release asset: $asset" >&2
    exit 1
  fi
done

if git show-ref --verify --quiet "refs/tags/$tag"; then
  if [[ $(git rev-parse "refs/tags/$tag^{commit}") != "$GITHUB_SHA" ]]; then
    echo "$tag already belongs to another commit. Update VERSION for a new release." >&2
    exit 1
  fi
else
  git push origin "$GITHUB_SHA:refs/tags/$tag"
fi

if draft=$(gh release view "$tag" --json isDraft --jq .isDraft); then
  if [[ "$draft" == false ]]; then
    echo "$tag is already published."
    exit 0
  fi
else
  gh release create "$tag" --verify-tag --draft --title "X32Rack $version" --generate-notes \
    --notes "Установщик macOS распространяется без подписи Developer ID и нотарификации Apple."
fi
gh release upload "$tag" "${assets[@]}" --clobber
gh release edit "$tag" --draft=false
