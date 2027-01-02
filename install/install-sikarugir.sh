#!/bin/sh
# Puts the files from bin/ into a Sikarugir wrapper.
#
#   ./install/install-sikarugir.sh "/path/to/Wrapper.app"
#       for a wrapper that already has Modded Evolve installed in it
#
#   ./install/install-sikarugir.sh "/path/to/Wrapper.app" --from-crossover "Bottle Name"
#       for an empty wrapper: also copies the client, the game and your account from a CrossOver bottle
#       (works even if CrossOver itself no longer runs; set CX_BOTTLE_PATH if the bottles are not in the usual place)
#
# What it does:
#   - copies bin/* to C:\drshim in the wrapper
#   - replaces the wrapper's robocopy.exe with a working one (keeps the old one as robocopy.wine-stub.exe)
#   - makes the wrapper start C:\drshim\PlayEvolve.bat
#   - puts metalsharp/winefix.dylib in C:\drshim (the freeze fix, source: src/winefix.c) and has the wrapper load it, with
#     Sikarugir's own "CLI Custom Commands" setting; left alone if that setting already holds something else
set -e
APP="$1"
[ -n "$APP" ] || { echo "usage: $0 \"/path/to/Wrapper.app\" [--from-crossover \"Bottle Name\"]"; exit 1; }
HERE="$(cd "$(dirname "$0")/.." && pwd)"
APP="$(cd "$APP" && pwd)"
C="$APP/Contents/SharedSupport/prefix/drive_c"
LAUNCH="$APP/Contents/MacOS/wineskinlauncher"
[ -d "$C" ] && [ -x "$LAUNCH" ] || { echo "Not a Sikarugir wrapper: $APP"; exit 1; }
U="$C/users/Sikarugir"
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

BOTTLE=""; CMD=""
if [ "$2" = "--from-crossover" ]; then
  BOTTLE="$3"
  [ -n "$BOTTLE" ] || { echo "--from-crossover needs the bottle's name"; exit 1; }
  BOTTLES="${CX_BOTTLE_PATH:-$HOME/Library/Application Support/CrossOver/Bottles}"
  BC="$BOTTLES/$BOTTLE/drive_c"
  BL="$BC/users/crossover/AppData/Local"
  [ -d "$BL/Programs/Modded Evolve" ] || { echo "No Modded Evolve client found in bottle: $BOTTLES/$BOTTLE (set CX_BOTTLE_PATH)"; exit 1; }
  L="$U/AppData/Local"
  mkdir -p "$L/Programs"
  for d in "Programs/Modded Evolve" ModdedEvolve ModdedEvolveLauncher; do
    [ -e "$BL/$d" ] || continue
    [ -e "$L/$d" ] && mv "$L/$d" "$L/$d.before-copy-$(date +%s)"
    echo "Copying $d"
    cp -c -R "$BL/$d" "$L/$d"
  done
  [ -f "$BL/dedicated-route.txt" ] && cp "$BL/dedicated-route.txt" "$L/"
  # the game, at the same place on C: as in the bottle
  GP="$BL/ModdedEvolveLauncher/gamepath-stage2.txt"
  if [ -f "$GP" ]; then
    REL="$(tr -d '\r\n' < "$GP" | sed -e 's/^[A-Za-z]://' -e 's/\\/\//g' -e 's/^\///')"
    GAME="$(dirname "$(dirname "$(dirname "$REL")")")"
    if [ -d "$BC/$GAME" ] && [ ! -e "$C/$GAME" ]; then
      echo "Copying the game ($GAME); this can take a while on a different disk"
      mkdir -p "$(dirname "$C/$GAME")"
      cp -c -R "$BC/$GAME" "$C/$GAME"
    fi
  fi
  # the account files are only readable under the same Windows user name as in CrossOver
  [ -e "$C/users/crossover" ] || ln -s Sikarugir "$C/users/crossover"
  NAME="$(basename "$APP")"
  CMD="$(dirname "$APP")/Play Modded Evolve.command"
  printf '#!/bin/sh\n# Starts the wrapper with the Windows user name "crossover", so the account copied from CrossOver stays readable.\nHERE="$(cd "$(dirname "$0")" && pwd)"\nexport USER=crossover LOGNAME=crossover\nnohup "$HERE/%s/Contents/MacOS/wineskinlauncher" >/dev/null 2>&1 &\n' "$NAME" > "$CMD"
  chmod +x "$CMD"
fi

# Don't take over a wrapper made for something else.
[ -n "$(find "$C/users/" -maxdepth 6 -name ModdedEvolveLauncher.exe -path '*/Programs/*' 2>/dev/null | head -1)" ] || {
  echo "The Modded Evolve client isn't in this wrapper: $APP"
  echo "Install it there first, or add --from-crossover \"Bottle Name\". Nothing was changed."; exit 1; }

BEFORE="$(version_of "$C/drshim/drshim.dll")"
mkdir -p "$C/drshim"
cp "$HERE"/bin/* "$C/drshim/"
SYS="$C/windows/system32"
if [ -f "$SYS/robocopy.exe" ] && ! cmp -s "$SYS/robocopy.exe" "$HERE/bin/robocopy.exe" && [ ! -f "$C/drshim/robocopy.wine-stub.exe" ]; then
  cp "$SYS/robocopy.exe" "$C/drshim/robocopy.wine-stub.exe"
fi
cp "$HERE/bin/robocopy.exe" "$SYS/robocopy.exe"

# tell the wrapper to prefer that robocopy.exe
rm -f "$C/drshim/setup.done"
printf '@echo off\r\nreg.exe add "HKCU\\Software\\Wine\\DllOverrides" /v robocopy.exe /t REG_SZ /d native,builtin /f\r\necho done > C:\\drshim\\setup.done\r\n' > "$C/drshim/setup.bat"
"$LAUNCH" WSS-installer "$C/drshim/setup.bat" >/dev/null 2>&1 &
i=0; while [ ! -f "$C/drshim/setup.done" ] && [ $i -lt 90 ]; do sleep 2; i=$((i+1)); done
[ -f "$C/drshim/setup.done" ] || echo "Warning: could not set the robocopy override; the client's Install update may loop."
"$LAUNCH" WSS-wineserverkill >/dev/null 2>&1 || true
rm -f "$C/drshim/setup.bat" "$C/drshim/setup.done"

/usr/libexec/PlistBuddy -c 'Set :"Program Name and Path" /drshim/PlayEvolve.bat' "$APP/Contents/Info.plist"

# A new file, so a copy that is loaded somewhere is never changed underneath it.
cp "$HERE/metalsharp/winefix.dylib" "$C/drshim/winefix.dylib.new"
mv -f "$C/drshim/winefix.dylib.new" "$C/drshim/winefix.dylib"
KEY='CLI Custom Commands'
FIXCMD='F="$WINEPREFIX/drive_c/drshim/winefix.dylib"; [ -f "$F" ] && export DYLD_INSERT_LIBRARIES="$F"'
OLD="$(/usr/libexec/PlistBuddy -c "Print :\"$KEY\"" "$APP/Contents/Info.plist" 2>/dev/null || true)"
case "$OLD" in
  ""|"$FIXCMD") plutil -replace "$KEY" -string "$FIXCMD" "$APP/Contents/Info.plist"; echo "Freeze fix added" ;;
  *) echo "The wrapper already has its own custom commands, so the freeze fix wasn't added." ;;
esac

echo "Installed $(version_of "$C/drshim/drshim.dll") into $C/drshim${BEFORE:+ (before: $BEFORE)}"
# A wrapper filled from CrossOver earlier has to keep using its .command, also when this is run again without --from-crossover.
[ -n "$CMD" ] || { [ -L "$C/users/crossover" ] && [ -f "$(dirname "$APP")/Play Modded Evolve.command" ] && CMD="$(dirname "$APP")/Play Modded Evolve.command"; } || true
if [ -n "$CMD" ]; then
  echo "Start the game with: $CMD"
else
  echo "Start the game by opening $(basename "$APP")"
fi
