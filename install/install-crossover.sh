#!/bin/sh
# Puts the files from bin/ into a CrossOver bottle that already has Modded Evolve installed.
#   ./install/install-crossover.sh "Bottle Name"
# What it does:
#   - copies bin/* to C:\drshim in the bottle
#   - replaces the bottle's robocopy.exe (a stub in CrossOver's Wine that copies nothing, which makes the client's
#     "Install update" loop for ever) with a working one, keeps the stub as robocopy.wine-stub.exe, and tells the
#     bottle to prefer it
# Set CROSSOVER_APP or CX_BOTTLE_PATH if CrossOver or the bottles are not in the usual places.
set -e
BOTTLE="$1"
[ -n "$BOTTLE" ] || { echo "usage: $0 \"Bottle Name\""; exit 1; }
HERE="$(cd "$(dirname "$0")/.." && pwd)"
APP="${CROSSOVER_APP:-/Applications/CrossOver.app}"
BOTTLES="${CX_BOTTLE_PATH:-$HOME/Library/Application Support/CrossOver/Bottles}"
WINE="$APP/Contents/SharedSupport/CrossOver/bin/wine"
C="$BOTTLES/$BOTTLE/drive_c"
[ -x "$WINE" ] || { echo "CrossOver not found at $APP (set CROSSOVER_APP)"; exit 1; }
[ -d "$C" ] || { echo "Bottle not found: $BOTTLES/$BOTTLE (set CX_BOTTLE_PATH)"; exit 1; }
# The files only work with the Intel version of Wine.
[ -d "$APP/Contents/SharedSupport/CrossOver/lib/wine/x86_64-unix" ] || {
  echo "$APP has no Intel (x86_64) Wine, and these files only work with that. Use CrossOver 26.3. Nothing was changed."; exit 1; }
CXV="$(defaults read "$APP/Contents/Info.plist" CFBundleVersion 2>/dev/null || true)"
case "$CXV" in 26.3.*) ;; *) echo "Note: this was tested with CrossOver 26.3, yours is ${CXV:-unknown}." ;; esac
# The version is in the text drshim.dll writes at the top of its log.
version_of() { LC_ALL=C grep -ao 'drshim v[0-9][0-9]*' "$1" 2>/dev/null | head -1; }
# A Wine process that runs the client, the game or a watcher. Other programs that only mention those names don't count.
evolve_running() {
  for p in $(pgrep -f 'ModdedEvolveLauncher\.exe|Evolve\.exe|drwatch\.exe' 2>/dev/null); do
    ps -p "$p" -o comm= 2>/dev/null | grep -qiE 'wine|\.exe' && return 0
  done
  return 1
}
if evolve_running; then echo "Modded Evolve is running. Close the game and the client first, then run this again."; exit 1; fi
BEFORE="$(version_of "$C/drshim/drshim.dll")"
mkdir -p "$C/drshim"
cp "$HERE"/bin/* "$C/drshim/"
SYS="$C/windows/system32"
if [ -f "$SYS/robocopy.exe" ] && ! cmp -s "$SYS/robocopy.exe" "$HERE/bin/robocopy.exe" && [ ! -f "$C/drshim/robocopy.wine-stub.exe" ]; then
  cp "$SYS/robocopy.exe" "$C/drshim/robocopy.wine-stub.exe"
fi
cp "$HERE/bin/robocopy.exe" "$SYS/robocopy.exe"
CX_BOTTLE_PATH="$BOTTLES" "$WINE" --bottle "$BOTTLE" --cx-app reg.exe add 'HKCU\Software\Wine\DllOverrides' /v robocopy.exe /t REG_SZ /d native,builtin /f >/dev/null 2>&1 || {
  echo "The files are in $C/drshim, but the robocopy setting could not be written, so the client's Install update may loop."
  echo "Check that CrossOver opens and the bottle starts, then run this again."; exit 1; }
echo "Installed $(version_of "$C/drshim/drshim.dll") into $C/drshim${BEFORE:+ (before: $BEFORE)}"
echo "Next: in CrossOver, select the bottle, Run Command, enter C:\\drshim\\PlayEvolve.bat, tick Save command as a launcher."
