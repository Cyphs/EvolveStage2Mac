#!/bin/sh
# Sets up Modded Evolve on MetalSharp Wine (the x86_64 app).
#   ./install/install-metalsharp.sh "/path/to/Modded Evolve setup.exe"
#   ./install/install-metalsharp.sh                                      again later, to update the files or repair the setup
# What it does:
#   - finds MetalSharp-Wine-x86_64.app in Applications (set METALSHARP_APP if it is somewhere else); the app is not changed
#   - runs install-prefix.sh, which makes the prefix, unpacks the client into it without running the setup, and puts the
#     files from bin/ in C:\drshim
#   - puts metalsharp/winefix.dylib in C:\drshim, for two freezes in Wine on macOS (source: src/winefix.c). MetalSharp
#     has both fixes itself since 18.0; 17.0 needs the file
#   - keeps the game visible when you switch to another app, instead of giving it a full screen Space of its own
#   - makes "Play Modded Evolve.command" in the prefix folder, which starts the client with all of this
# The prefix is ~/Games/modded-evolve. Set EVOLVE_PREFIX to use another folder.
set -e
HERE="$(cd "$(dirname "$0")/.." && pwd)"
SETUP="$1"
PREFIX="${EVOLVE_PREFIX:-$HOME/Games/modded-evolve}"
APP="${METALSHARP_APP:-}"
[ -n "$APP" ] || for a in /Applications "$HOME/Applications"; do
  [ -d "$a/MetalSharp-Wine-x86_64.app" ] && { APP="$a/MetalSharp-Wine-x86_64.app"; break; }
done
APP="${APP%/}"
WINE="$APP/Contents/MacOS/wine"
[ -n "$APP" ] && [ -x "$WINE" ] || { echo "MetalSharp-Wine-x86_64.app not found in Applications (set METALSHARP_APP if it is somewhere else)."; exit 1; }
case "$(file -b "$WINE")" in *x86_64*) ;; *) echo "$APP is the arm64 app. This needs MetalSharp-Wine-x86_64.app."; exit 1 ;; esac
arch -x86_64 /usr/bin/true 2>/dev/null || { echo "Rosetta is missing. Install it with: softwareupdate --install-rosetta"; exit 1; }
case "$SETUP" in "") ;; *.exe|*.EXE) ;; *) echo "Give the path to the Modded Evolve setup file (.exe)."; exit 1 ;; esac
[ -n "$SETUP" ] || [ -d "$PREFIX/drive_c/drshim" ] || { echo "usage: $0 \"/path/to/Modded Evolve setup.exe\""; exit 1; }
VERSION="$(defaults read "$APP/Contents/Info.plist" CFBundleShortVersionString 2>/dev/null || true)"
case "$VERSION" in 17.0|18.0|18.0.1) ;; *) echo "Note: this was tested with MetalSharp Wine 17.0, 18.0 and 18.0.1, yours is ${VERSION:-unknown}." ;; esac

# MetalSharp wants the same setting for everything that runs in a prefix.
export WINEMSYNC=1
"$HERE/install/install-prefix.sh" "$PREFIX" "$WINE" "$SETUP"
PREFIX="$(cd "$PREFIX" && pwd)"
[ -n "$(find "$PREFIX/drive_c/users" -maxdepth 6 -name ModdedEvolveLauncher.exe -path '*/Programs/*' 2>/dev/null | head -1)" ] || {
  echo "The client isn't in the prefix. Run this again with the path to the setup file."; exit 1; }

# A new file, so a copy that is loaded somewhere is never changed underneath it.
cp "$HERE/metalsharp/winefix.dylib" "$PREFIX/drive_c/drshim/winefix.dylib.new"
mv -f "$PREFIX/drive_c/drshim/winefix.dylib.new" "$PREFIX/drive_c/drshim/winefix.dylib"

WINEPREFIX="$PREFIX" WINEDEBUG=-all "$WINE" reg add 'HKCU\Software\Wine\AppDefaults\Evolve.exe\Mac Driver' /v NativeFullscreen /t REG_SZ /d n /f >/dev/null 2>&1 ||
  echo "Could not write the full screen setting. The game will use a Space of its own."
WINEPREFIX="$PREFIX" "$APP/Contents/bin/wineserver" -w 2>/dev/null || true

q() { printf "'%s'" "$(printf '%s' "$1" | sed "s/'/'\\\\''/g")"; }
PLAY="$PREFIX/Play Modded Evolve.command"
{
  echo '#!/bin/sh'
  echo '# Starts Modded Evolve on MetalSharp Wine. Made by install-metalsharp.sh; run that again instead of editing this.'
  echo "export WINEPREFIX=$(q "$PREFIX")"
  echo "WINE=$(q "$WINE")"
  cat <<'PLAYEND'
FIX="$WINEPREFIX/drive_c/drshim/winefix.dylib"
LOG="$WINEPREFIX/play.log"
[ -x "$WINE" ] || { echo "MetalSharp Wine is not at $WINE any more. Run install-metalsharp.sh again."; exit 1; }
[ -f "$FIX" ] || { echo "$FIX is missing. Run install-metalsharp.sh again."; exit 1; }
# GRAPHICS_BACKEND=dxmt is Mullion. The x86_64 app's default is much slower in this game.
export WINEMSYNC=1 GRAPHICS_BACKEND=dxmt WINEDEBUG=fixme-all,err+all
# Settings for the client's .NET.
export DOTNET_EnableWriteXorExecute=0 DOTNET_TieredCompilation=0 DOTNET_gcConcurrent=0
trap '' HUP
DYLD_INSERT_LIBRARIES="$FIX" "$WINE" cmd /c 'C:\drshim\PlayEvolve.bat' >"$LOG" 2>&1 </dev/null &
echo "Starting the Evolve client. It can take a minute or two to show. You can close this window."
PLAYEND
} > "$PLAY.new"
chmod +x "$PLAY.new"; mv -f "$PLAY.new" "$PLAY"
echo
echo "Done. Start the client with this every time:"
echo "  $PLAY"
