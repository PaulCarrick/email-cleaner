#!/bin/sh
# Builds the engine (with any OAuth clients from local.cmake) and the Email Cleaner app: the Mac
# app on a Mac, and the .deb, .rpm and AppImage on Linux. For Windows, use scripts\build-app.ps1.
# On a Mac it then downloads the Windows, Mac and Linux installers that GitHub built for this
# commit (scripts/fetch-installers.sh); set EMAIL_CLEANER_SKIP_INSTALLERS=1 to skip that.
set -e
cd "$(dirname "$0")/.."
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
cd app
npm install --silent
npm run prepare-engine
if [ "$(uname)" = Darwin ]; then
  npx tauri build --bundles app
  echo "Built: $(pwd)/src-tauri/target/release/bundle/macos/Email Cleaner.app"
  if [ -z "${EMAIL_CLEANER_SKIP_INSTALLERS:-}" ]; then
    ../scripts/fetch-installers.sh || echo "The installers were not downloaded (see above); the Mac app is built."
  fi
else
  npx tauri build --bundles deb,rpm,appimage
  echo "Built: $(pwd)/src-tauri/target/release/bundle (deb, rpm and appimage folders)"
fi
