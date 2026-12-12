#!/bin/sh
# Builds and tests the engine, then builds the Linux app packages (.deb, .rpm and AppImage) for the
# processor it runs on, inside a fresh Debian 12 container. Debian 12's libraries are old enough
# that the packages also run on newer Debian, Ubuntu 22.04 and later, Fedora and RHEL 9 relatives.
# The source is read from /source and the packages are copied to /out:
#   docker run --rm -v "$PWD:/source:ro" -v "$PWD/dist:/out" debian:12 \
#     sh /source/packaging/linux/build-in-container.sh
# Google sign-in is built in from local.cmake, or from EMAIL_CLEANER_GOOGLE_CLIENT_ID and
# EMAIL_CLEANER_GOOGLE_CLIENT_SECRET passed with docker run -e.
set -eu
export DEBIAN_FRONTEND=noninteractive
apt-get update -qq
apt-get install -y -qq build-essential cmake git curl ca-certificates file xz-utils pkg-config \
  libcurl4-openssl-dev libssl-dev \
  libwebkit2gtk-4.1-dev libgtk-3-dev libayatana-appindicator3-dev librsvg2-dev libxdo-dev > /dev/null

case "$(uname -m)" in
  x86_64) NODE_PROCESSOR=x64 ;;
  aarch64) NODE_PROCESSOR=arm64 ;;
  *) echo "Unsupported processor: $(uname -m)" >&2; exit 1 ;;
esac
NODE_VERSION=$(curl -sSfL https://nodejs.org/dist/index.json | sed -n 's/.*"version":"\(v22\.[0-9.]*\)".*/\1/p' | head -1)
mkdir -p /opt/node
curl -sSfL "https://nodejs.org/dist/$NODE_VERSION/node-$NODE_VERSION-linux-$NODE_PROCESSOR.tar.xz" \
  | tar -xJ -C /opt/node --strip-components=1
curl -sSf https://sh.rustup.rs | sh -s -- -y -q --profile minimal > /dev/null
export PATH="/opt/node/bin:$HOME/.cargo/bin:$PATH"
echo "Node $(node --version), $(rustc --version), $(cmake --version | head -1)"

rm -rf /work
mkdir /work
# Everything but what earlier builds left behind on the Mac.
tar -C /source --exclude=./build --exclude=./dist --exclude=./app/node_modules --exclude=./app/dist \
  --exclude=./app/src-tauri/target --exclude=./app/src-tauri/binaries -cf - . | tar -C /work -xf -
cd /work

cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure

cd app
npm ci --silent
npm run prepare-engine
# linuxdeploy, which makes the AppImage, is itself an AppImage; containers have no FUSE to mount it.
export APPIMAGE_EXTRACT_AND_RUN=1
npx tauri build --bundles deb,rpm,appimage

# Plain file names, so download links stay the same from one version to the next.
BUNDLE=src-tauri/target/release/bundle
case "$(uname -m)" in
  x86_64) DEBIAN_PROCESSOR=amd64 ;;
  aarch64) DEBIAN_PROCESSOR=arm64 ;;
esac
mkdir -p /out
cp "$BUNDLE"/deb/*.deb "/out/email-cleaner_$DEBIAN_PROCESSOR.deb"
cp "$BUNDLE"/rpm/*.rpm "/out/email-cleaner.$(uname -m).rpm"
cp "$BUNDLE"/appimage/*.AppImage "/out/Email-Cleaner-$(uname -m).AppImage"
ls -la /out
