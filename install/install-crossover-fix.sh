#!/bin/sh
# Makes a copy of CrossOver with the patched ntdll.so from wine/, for the freeze where the picture
# stops and the audio keeps going (a Wine bug, seen mostly in the Practice Range).
#   ./install/install-crossover-fix.sh                 makes CrossOver-Evolve.app
#   ./install/install-crossover-fix.sh --test-client   makes CrossOver-EvolveTest.app, which also has the patched
#                                              crypt32 for the Modded Evolve Test Environment client
# What it does:
#   - checks that CrossOver is version 26.3.0.39832 and that the files it replaces are CodeWeavers' originals
#   - copies CrossOver.app next to it under the new name (your CrossOver is not changed)
#   - replaces ntdll.so in the copy with wine/26.3.0.39832/ntdll.so, and with --test-client also
#     crypt32.dll and crypt32.so with the ones in wine/26.3.0.39832/test-client (source: wine/README.md)
# The copy uses the same bottles. Quit CrossOver before you open the copy, and play Evolve from the copy.
# Run it again to rebuild the copy, for example after updating CrossOver (it refuses other versions).
# Set CROSSOVER_APP if CrossOver is not in /Applications.
set -e
HERE="$(cd "$(dirname "$0")/.." && pwd)"
APP="${CROSSOVER_APP:-/Applications/CrossOver.app}"
APP="${APP%/}"
VERSION=26.3.0.39832
W=Contents/SharedSupport/CrossOver/lib/wine
NAME=CrossOver-Evolve
case "$1" in
  "") ;;
  --test-client) NAME=CrossOver-EvolveTest ;;
  *) echo "usage: $0 [--test-client]"; exit 1 ;;
esac
DEST="$(dirname "$APP")/$NAME.app"
# Each line: file in the app, file in this repo, its SHA-256, SHA-256 of CodeWeavers' original.
FILES="$W/x86_64-unix/ntdll.so wine/$VERSION/ntdll.so 988a98126eff1506548951ecbb1166204956e032f8c0b6fd769b9ec67bc48275 ab32585d767ae631154235861a2e0e8ea61bd09267a2dd341a439e3e8ed071fc"
if [ "$NAME" = CrossOver-EvolveTest ]; then
  FILES="$FILES
$W/x86_64-windows/crypt32.dll wine/$VERSION/test-client/crypt32.dll 33696430e14d8e7a72754d1749267b9415987a0d0bee1bf8cf8b8d35934b623f c45a99a3ac159b51192c76ba693a5214767c84c84c623646e6aac9b29973db98
$W/x86_64-unix/crypt32.so wine/$VERSION/test-client/crypt32.so 35c3b5de947db68dfe12bc603d6341c86279b7ba04a3a1255e6f260fc107073f 6f13094d768fa0f751d26c8656fe9a20e53493ae6e6a4c6ca2024198726fc2db"
fi
sha() { shasum -a 256 "$1" | cut -d' ' -f1; }

[ -d "$APP" ] || { echo "CrossOver not found at $APP (set CROSSOVER_APP)"; exit 1; }
case "$APP" in */CrossOver-Evolve*.app) echo "Point CROSSOVER_APP at your normal CrossOver.app, not a copy"; exit 1 ;; esac
have="$(defaults read "$APP/Contents/Info.plist" CFBundleVersion 2>/dev/null || true)"
[ "$have" = "$VERSION" ] || { echo "This fix is built for CrossOver $VERSION; $APP is ${have:-unknown}. Nothing changed."; exit 1; }
echo "$FILES" | while read -r lib new new_sha old_sha; do
  [ "$(sha "$APP/$lib")" = "$old_sha" ] || { echo "$APP has a changed $(basename "$lib") (another fix installed?). Nothing changed."; exit 1; }
  [ "$(sha "$HERE/$new")" = "$new_sha" ] || { echo "$new is not the expected file. Download the repo again."; exit 1; }
done
if pgrep -f "$DEST/" >/dev/null 2>&1; then echo "$NAME is running. Quit it and its games first."; exit 1; fi

[ -e "$DEST.old" ] && { echo "Delete $DEST.old from the last run first, then run this again."; exit 1; }
TMP="$(dirname "$APP")/.$NAME.app.tmp"
[ -e "$TMP" ] && { echo "Leftover $TMP from an earlier run: delete it, then run this again."; exit 1; }
echo "Copying $APP (this takes a moment)..."
cp -cR "$APP" "$TMP" 2>/dev/null || cp -R "$APP" "$TMP"
echo "$FILES" | while read -r lib new new_sha old_sha; do
  cp "$HERE/$new" "$TMP/$lib.new"
  mv "$TMP/$lib.new" "$TMP/$lib"
  [ "$(sha "$TMP/$lib")" = "$new_sha" ] || { echo "Copying $(basename "$lib") failed. $TMP is left for you to delete."; exit 1; }
done
if [ -e "$DEST" ]; then
  [ -f "$DEST/$W/x86_64-unix/ntdll.so" ] || { echo "$DEST exists and is not a CrossOver copy. $TMP is left for you to delete."; exit 1; }
  mv "$DEST" "$DEST.old"
  mv "$TMP" "$DEST"
  echo "Replaced the earlier copy; it is kept as $DEST.old until you delete it."
else
  mv "$TMP" "$DEST"
fi
echo "Made $DEST"
echo "Next:"
echo "  1. Quit CrossOver."
echo "  2. Open $NAME. The first time, macOS says it's damaged, because a file in it was changed."
echo "     Click Cancel (not Move to Trash), go to System Settings > Privacy & Security, and click"
echo "     Open Anyway next to the message about $NAME. Click Open and enter your Mac password."
if [ "$NAME" = CrossOver-EvolveTest ]; then
  echo "  3. In the test client's bottle, start C:\\drshim\\PlayEvolveTest.bat (install-crossover.sh puts it there)."
  echo "     More, if Play still fails: Instructions/Troubleshooting.md, Test Environment client."
else
  echo "  3. Start Evolve from your launcher in $NAME, the same way as before."
fi
