#!/bin/bash
# Downloads the installers that GitHub Actions built for the current commit (Windows setup .exe
# and .msi, Mac .dmg) into one folder on this computer, replacing the previous ones. Virtual
# machines that share your home folder (such as UTM's Windows and Linux VMs) can install from there.
#
#   scripts/fetch-installers.sh              # the commit checked out now; waits for its build
#   scripts/fetch-installers.sh COMMIT       # another commit or branch
#
# Folder: EMAIL_CLEANER_INSTALLERS_DIR, or "~/Downloads/Email Cleaner installers".
# Needs the GitHub CLI, signed in (brew install gh && gh auth login).
set -euo pipefail
cd "$(dirname "$0")/.."

repository="PaulCarrick/email-cleaner"
destination="${EMAIL_CLEANER_INSTALLERS_DIR:-$HOME/Downloads/Email Cleaner installers}"
commit="$(git rev-parse "${1:-HEAD}")"

if ! command -v gh >/dev/null 2>&1; then
  echo "Skipping installers: the GitHub CLI (gh) is not installed." >&2
  exit 1
fi

run="$(gh run list -R "$repository" --workflow build.yml --commit "$commit" --limit 1 \
  --json databaseId --jq '.[0].databaseId // empty')"
if [ -z "$run" ]; then
  echo "No GitHub build for ${commit:0:7} yet. Push the commit (or open a pull request), then run this again." >&2
  exit 1
fi

echo "Waiting for GitHub build $run (commit ${commit:0:7})…"
gh run watch "$run" -R "$repository" --exit-status --interval 30 >/dev/null || {
  echo "GitHub build $run failed: https://github.com/$repository/actions/runs/$run" >&2
  exit 1
}

download="$(mktemp -d)"
trap 'rm -rf "$download"' EXIT
gh run download "$run" -R "$repository" -D "$download"

# One lowercase folder per system: email-cleaner-windows -> windows, email-cleaner-linux-x86_64 -> linux.
platformOf() {
  local name
  name="$(basename "$1")"
  name="${name#email-cleaner-}"
  printf '%s' "${name%%-*}" | tr '[:upper:]' '[:lower:]'
}

mkdir -p "$destination"
# Empty every folder first, so artifacts that share a folder don't remove each other's files.
for artifact in "$download"/*; do
  rm -rf "${destination:?}/$(platformOf "$artifact")"
done
for artifact in "$download"/*; do
  platform="$(platformOf "$artifact")"
  mkdir -p "$destination/$platform"
  find "$artifact" -type f -exec mv {} "$destination/$platform/" \;
done
printf 'Commit %s\nBuild https://github.com/%s/actions/runs/%s\nDownloaded %s\n' \
  "$commit" "$repository" "$run" "$(date)" >"$destination/build.txt"

echo "Installers for ${commit:0:7} are in: $destination"
find "$destination" -type f ! -name build.txt | sed "s|$destination/|  |"
