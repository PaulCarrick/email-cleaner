#!/bin/sh
# Builds the engine (with any OAuth clients from local.cmake) and the Email Cleaner Mac app.
# For Windows, use scripts\build-app.ps1.
set -e
cd "$(dirname "$0")/.."
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
cd app
npm install --silent
npm run prepare-engine
npx tauri build --bundles app
echo "Built: $(pwd)/src-tauri/target/release/bundle/macos/Email Cleaner.app"
