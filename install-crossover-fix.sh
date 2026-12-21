#!/bin/sh
# Makes a copy of CrossOver with the patched ntdll.so from wine/, for the freeze where the picture
# stops and the audio keeps going (a Wine bug, seen mostly in the Practice Range).
#   ./install-crossover-fix.sh
# What it does:
#   - checks that CrossOver is version 26.3.0.39832 and that its ntdll.so is CodeWeavers' original
#   - copies CrossOver.app to CrossOver-Evolve.app next to it (your CrossOver is not changed)
#   - replaces ntdll.so in the copy with wine/26.3.0.39832/ntdll.so (source: wine/README.md)
# Both apps use the same bottles. Quit CrossOver before you open the copy, and play Evolve from the copy.
# Run it again to rebuild the copy, for example after updating CrossOver (it refuses other versions).
# Set CROSSOVER_APP if CrossOver is not in /Applications.
set -e
HERE="$(cd "$(dirname "$0")" && pwd)"
APP="${CROSSOVER_APP:-/Applications/CrossOver.app}"
APP="${APP%/}"
DEST="$(dirname "$APP")/CrossOver-Evolve.app"
VERSION=26.3.0.39832
LIB=Contents/SharedSupport/CrossOver/lib/wine/x86_64-unix/ntdll.so
NEW="$HERE/wine/$VERSION/ntdll.so"
NEW_SHA=de5bbf7e74c8eb285752dc96108169c471320d82ebdfe802b05e90a4f6ee87bb
OLD_SHA=ab32585d767ae631154235861a2e0e8ea61bd09267a2dd341a439e3e8ed071fc
sha() { shasum -a 256 "$1" | cut -d' ' -f1; }

[ -d "$APP" ] || { echo "CrossOver not found at $APP (set CROSSOVER_APP)"; exit 1; }
[ "$APP" != "$DEST" ] || { echo "Point CROSSOVER_APP at your normal CrossOver.app, not the copy"; exit 1; }
have="$(defaults read "$APP/Contents/Info.plist" CFBundleVersion 2>/dev/null || true)"
[ "$have" = "$VERSION" ] || { echo "This fix is built for CrossOver $VERSION; $APP is ${have:-unknown}. Nothing changed."; exit 1; }
[ "$(sha "$APP/$LIB")" = "$OLD_SHA" ] || { echo "$APP has a changed ntdll.so (another fix installed?). Nothing changed."; exit 1; }
[ "$(sha "$NEW")" = "$NEW_SHA" ] || { echo "wine/$VERSION/ntdll.so is not the expected file. Download the repo again."; exit 1; }
if pgrep -f "$DEST/" >/dev/null 2>&1; then echo "CrossOver-Evolve is running. Quit it and its games first."; exit 1; fi

[ -e "$DEST.old" ] && { echo "Delete $DEST.old from the last run first, then run this again."; exit 1; }
TMP="$(dirname "$APP")/.CrossOver-Evolve.app.tmp"
[ -e "$TMP" ] && { echo "Leftover $TMP from an earlier run: delete it, then run this again."; exit 1; }
echo "Copying $APP (this takes a moment)..."
cp -cR "$APP" "$TMP" 2>/dev/null || cp -R "$APP" "$TMP"
cp "$NEW" "$TMP/$LIB.new"
mv "$TMP/$LIB.new" "$TMP/$LIB"
[ "$(sha "$TMP/$LIB")" = "$NEW_SHA" ] || { echo "Copying ntdll.so failed. $TMP is left for you to delete."; exit 1; }
if [ -e "$DEST" ]; then
  [ -f "$DEST/$LIB" ] || { echo "$DEST exists and is not a CrossOver copy. $TMP is left for you to delete."; exit 1; }
  [ -e "$DEST.old" ] && { echo "Delete $DEST.old from the last run first. $TMP is left for you to delete."; exit 1; }
  mv "$DEST" "$DEST.old"
  mv "$TMP" "$DEST"
  echo "Replaced the earlier copy; it is kept as $DEST.old until you delete it."
else
  mv "$TMP" "$DEST"
fi
echo "Made $DEST"
echo "Next:"
echo "  1. Quit CrossOver."
echo "  2. Open CrossOver-Evolve. macOS will block it once: go to System Settings > Privacy & Security,"
echo "     find the message about CrossOver-Evolve under Security, click Open Anyway, and open it again."
echo "  3. Start Evolve from your launcher in CrossOver-Evolve, the same way as before."
