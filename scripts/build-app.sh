#!/bin/sh
# Builds the engine (with any OAuth clients from local.cmake) and the Email Cleaner Mac app.
# For Windows, use scripts\build-app.ps1. Afterwards it downloads the Windows and Mac installers
# that GitHub built for this commit (scripts/fetch-installers.sh); set EMAIL_CLEANER_SKIP_INSTALLERS=1
# to skip that.
set -e
cd "$(dirname "$0")/.."
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
cd app
npm install --silent
npm run prepare-engine
npx tauri build --bundles app
echo "Built: $(pwd)/src-tauri/target/release/bundle/macos/Email Cleaner.app"

if [ -z "${EMAIL_CLEANER_SKIP_INSTALLERS:-}" ]; then
  ../scripts/fetch-installers.sh || echo "The installers were not downloaded (see above); the Mac app is built."
fi
