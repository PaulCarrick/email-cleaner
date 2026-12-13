#!/bin/sh
# Installs a Linux build of Email Cleaner on this system (run it as root in a fresh container of the
# distribution to test) and checks that:
#   - the engine runs, and the secrets file it writes is readable by its owner only;
#   - the background service starts, opens its socket and stops when asked;
#   - the app's window starts on a virtual screen (Xvfb) and is still running after 20 seconds.
# Used by .github/workflows/build.yml.
#   test-package.sh email-cleaner_amd64.deb
#   test-package.sh email-cleaner.x86_64.rpm
#   test-package.sh Email-Cleaner-x86_64.AppImage
set -eu
FILE="$(realpath "$1")"

case "$FILE" in
  *.deb)
    export DEBIAN_FRONTEND=noninteractive
    apt-get update -qq
    apt-get install -y -qq "$FILE" xvfb xauth netcat-openbsd procps > /dev/null
    ;;
  *.rpm)
    dnf install -y -q "$FILE" xorg-x11-server-Xvfb nmap-ncat procps-ng > /dev/null
    ;;
  *.AppImage)
    # An AppImage carries its own copy of the web view, but relies on the graphics and sound
    # libraries every desktop has. A container has no desktop, so install what WebKitGTK uses.
    if command -v apt-get > /dev/null; then
      export DEBIAN_FRONTEND=noninteractive
      apt-get update -qq
      apt-get install -y -qq xvfb xauth netcat-openbsd procps libwebkit2gtk-4.1-0 > /dev/null
    else
      dnf install -y -q xorg-x11-server-Xvfb nmap-ncat procps-ng webkit2gtk4.1 > /dev/null
    fi
    # Containers cannot mount the AppImage, so unpack it, as users without FUSE would.
    mkdir -p /opt/appimage
    cd /opt/appimage
    cp "$FILE" ./app.AppImage
    chmod +x ./app.AppImage
    ./app.AppImage --appimage-extract > /dev/null
    cd /
    ;;
  *) echo "Unknown kind of file: $FILE" >&2; exit 1 ;;
esac

if [ -d /opt/appimage/squashfs-root ]; then
  ENGINE=/opt/appimage/squashfs-root/usr/bin/email-cleaner
  APP=/opt/appimage/squashfs-root/AppRun
else
  DESKTOP_FILE=$(ls /usr/share/applications/*.desktop | head -1)
  echo "Menu entry: $DESKTOP_FILE"
  grep -E '^(Name|Exec|Icon|Categories)=' "$DESKTOP_FILE"
  APP=$(sed -n 's/^Exec=\([^ ]*\).*/\1/p' "$DESKTOP_FILE" | head -1)
  case "$APP" in /*) ;; *) APP=$(command -v "$APP") ;; esac
  ENGINE="$(dirname "$APP")/email-cleaner"
fi
test -x "$ENGINE"
test -x "$APP"
echo "App: $APP"
echo "Engine: $ENGINE"

# The engine, and a secrets file only its owner can read.
export HOME=/tmp/test-home
mkdir -p "$HOME"
DATA="$HOME/.config/email-cleaner"
mkdir -p "$DATA"
printf '{"masterAccount": "test", "accounts": [{"name": "test", "emailAddress": "test@example.com", "provider": "imap", "providerSettings": {"host": "imap.example.com"}}]}\n' > "$DATA/settings.json"
printf 'not-a-real-key\n' | "$ENGINE" set-secret --gemini
"$ENGINE" secret-status || true
MODE=$(stat -c %a "$DATA/secrets.json")
echo "Secrets file mode: $MODE"
if [ "$MODE" != 600 ]; then
  echo "The secrets file can be read by others (mode $MODE)." >&2
  exit 1
fi

# The background service, started on its own as the app does.
setsid "$ENGINE" serve < /dev/null > "$DATA/service.log" 2>&1 &
for attempt in 1 2 3 4 5 6 7 8 9 10; do
  [ -S "$DATA/service.sock" ] && break
  sleep 1
done
if [ ! -S "$DATA/service.sock" ]; then
  cat "$DATA/service.log"
  echo "The background service did not open its socket." >&2
  exit 1
fi
STATUS=$(printf '{"command":"status"}\n' | nc -U -w 5 "$DATA/service.sock" || true)
echo "Service status: $STATUS"
printf '{"command":"shutdown"}\n' | nc -U -w 5 "$DATA/service.sock" > /dev/null || true
sleep 2
if pgrep -f "email-cleaner serve" > /dev/null; then
  echo "The background service did not stop when asked." >&2
  exit 1
fi
case "$STATUS" in
  *'"ok"'*) ;;
  *) echo "The background service did not answer." >&2; exit 1 ;;
esac

# The app's window.
Xvfb :99 -screen 0 1280x800x24 > /dev/null 2>&1 &
sleep 3
set +e
DISPLAY=:99 WEBKIT_DISABLE_COMPOSITING_MODE=1 timeout 20 "$APP" > /tmp/app.log 2>&1
STATUS=$?
set -e
if [ "$STATUS" -ne 124 ]; then
  cat /tmp/app.log
  echo "The app closed by itself (exit $STATUS)." >&2
  exit 1
fi
echo "The app ran for 20 seconds with no error."
