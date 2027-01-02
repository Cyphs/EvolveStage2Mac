#!/bin/sh
# Puts the files from bin/ into a Wine prefix (for Wine setups other than CrossOver and Sikarugir).
#   ./install/install-prefix.sh "/path/to/prefix" ["/path/to/wine"] ["/path/to/dxvk/x64"] ["/path/to/Modded Evolve setup.exe"]
# The prefix is the folder that holds drive_c. The other arguments can come in any order. What it does:
#   - with a setup file given: creates the prefix if it is missing and unpacks the client into it with
#     tools/innoextract.exe, without running the setup (stock Wine 11 cannot run it)
#   - copies bin/* to C:\drshim in the prefix
#   - replaces the prefix's robocopy.exe (a stub in Wine that copies nothing, which makes the client's
#     "Install update" loop for ever) with a working one, keeps the stub as robocopy.wine-stub.exe, and tells the
#     prefix to prefer it
#   - reports an ordinary graphics card to the game, so stock Wine does not make it show
#     "Unsupported video card detected" at every start
#   - makes the client (not the game) draw without 3D and without DXVK; its window stays blank on stock Wine otherwise
#   - puts metalsharp/winefix.dylib in C:\drshim (the freeze fix, source: src/winefix.c) and says whether this Wine can load it
#   - with a DXVK folder given: copies its d3d11.dll and d3d10core.dll into the prefix and tells the prefix to use them
# The settings need wine: the one given, else one found in PATH or in Heroic's tools.
set -e
PREFIX="$1"
[ -n "$PREFIX" ] || { echo "usage: $0 \"/path/to/prefix\" [\"/path/to/wine\"] [\"/path/to/dxvk/x64\"] [\"/path/to/setup.exe\"]"; exit 1; }
shift
WINE=""; DXVK=""; SETUP=""
for a in "$@"; do
  case "$a" in
    "") ;;
    *.exe|*.EXE) SETUP="$a" ;;
    *) if [ -d "$a" ]; then DXVK="$a"; else WINE="$a"; fi ;;
  esac
done
HERE="$(cd "$(dirname "$0")/.." && pwd)"
C="$PREFIX/drive_c"
H="$HOME/Library/Application Support/heroic/tools/wine"
[ -n "$WINE" ] || WINE="$(command -v wine || true)"
[ -n "$WINE" ] || { [ -x "$H/Wine-Staging-macOS-latest/Contents/Resources/wine/bin/wine" ] && WINE="$H/Wine-Staging-macOS-latest/Contents/Resources/wine/bin/wine"; } || true
[ -n "$WINE" ] || WINE="$(find "$H" -type f \( -name wine -o -name wine64 \) -path '*/bin/*' 2>/dev/null | head -1)"
run() { WINEPREFIX="$PREFIX" WINEDEBUG=-all "$WINE" "$@"; }
# The version is in the text drshim.dll writes at the top of its log.
version_of() { LC_ALL=C grep -ao 'drshim v[0-9][0-9]*' "$1" 2>/dev/null | head -1; }
# The files only work with the Intel version of Wine. A wine that is a script says nothing about that, so it is let through.
if [ -n "$WINE" ] && [ -x "$WINE" ]; then
  case "$(file -bL "$WINE")" in
    *x86_64*) ;;
    *Mach-O*) echo "$WINE is an arm64 Wine. These files only work with an Intel (x86_64) one. Nothing was changed."
                echo "If you have one, give the path to its wine after the prefix folder."; exit 1 ;;
  esac
fi
if [ -n "$SETUP" ]; then
  [ -f "$SETUP" ] || { echo "No setup file at $SETUP"; exit 1; }
  [ -n "$WINE" ] && [ -x "$WINE" ] || { echo "Unpacking the setup needs wine. Give the path to your wine as well."; exit 1; }
  if [ ! -d "$C/windows/system32" ]; then
    echo "Creating the prefix with $WINE"
    mkdir -p "$PREFIX"; run wineboot -i >/dev/null 2>&1 || true
    WINEPREFIX="$PREFIX" "$(dirname "$WINE")/wineserver" -w >/dev/null 2>&1 || true
    [ -d "$C/windows/system32" ] || { echo "This Wine could not create the prefix. To see why, run:"
      echo "  WINEPREFIX=\"$PREFIX\" \"$WINE\" wineboot -i"; exit 1; }
  fi
  APP="$(run cmd /c 'echo %LOCALAPPDATA%' 2>/dev/null | tr -d '\r' | sed -e 's/^[Cc]://' -e 's,\\,/,g')"
  [ -n "$APP" ] && [ -d "$C$APP" ] || { echo "Could not find the prefix's AppData folder"; exit 1; }
  DEST="$C$APP/Programs/Modded Evolve"
  if [ -e "$DEST/ModdedEvolveLauncher.exe" ]; then
    echo "The client is already in the prefix, not unpacking"
  elif [ -e "$DEST" ]; then
    echo "There is a client folder without ModdedEvolveLauncher.exe in it, maybe from an install that didn't finish:"
    echo "  $DEST"
    echo "Move or delete it, then run this again."; exit 1
  else
    T="$C/drshim-unpack"
    mkdir -p "$T"; cp "$HERE/tools/innoextract.exe" "$T/"; cp "$SETUP" "$T/setup.exe"
    run 'C:\drshim-unpack\innoextract.exe' -s -d 'C:\drshim-unpack\out' 'C:\drshim-unpack\setup.exe' || true
    [ -f "$T/out/app/ModdedEvolveLauncher.exe" ] || { echo "Could not unpack this setup. Install the client the other way (see Instructions)."; exit 1; }
    mkdir -p "$C$APP/Programs"; mv "$T/out/app" "$DEST"
    echo "Unpacked the client into $DEST"
    rm -rf "$T"
  fi
fi
[ -d "$C/windows/system32" ] || { echo "No Wine prefix at $PREFIX (it should hold drive_c)"; exit 1; }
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
# A new file, so a copy that is loaded somewhere is never changed underneath it.
cp "$HERE/metalsharp/winefix.dylib" "$C/drshim/winefix.dylib.new"
mv -f "$C/drshim/winefix.dylib.new" "$C/drshim/winefix.dylib"
echo "Installed $(version_of "$C/drshim/drshim.dll") into $C/drshim${BEFORE:+ (before: $BEFORE)}"
if [ -n "$DXVK" ]; then
  [ -f "$DXVK/d3d11.dll" ] || { echo "No d3d11.dll in $DXVK (give the x64 folder of DXVK)"; exit 1; }
  cp "$DXVK/d3d11.dll" "$DXVK/d3d10core.dll" "$SYS/"
  echo "Copied DXVK into the prefix"
fi
# One setting that can't be written is enough to say so at the end, and the rest would fail too.
FAILED=""
reg() { [ -n "$FAILED" ] || run reg add "$@" /f >/dev/null 2>&1 || FAILED=1; }
if [ -n "$WINE" ] && [ -x "$WINE" ]; then
  reg 'HKCU\Software\Wine\DllOverrides' /v robocopy.exe /t REG_SZ /d native,builtin
  reg 'HKCU\Software\Wine\Direct3D' /v VideoPciVendorID /t REG_DWORD /d 0x1002
  reg 'HKCU\Software\Wine\Direct3D' /v VideoPciDeviceID /t REG_DWORD /d 0x67df
  L='HKCU\Software\Wine\AppDefaults\ModdedEvolveLauncher.exe'
  reg "$L\Direct3D" /v renderer /t REG_SZ /d no3d
  reg "$L\DllOverrides" /v d3d11 /t REG_SZ /d builtin
  reg "$L\DllOverrides" /v d3d10core /t REG_SZ /d builtin
  if [ -n "$DXVK" ]; then
    reg 'HKCU\Software\Wine\DllOverrides' /v d3d11 /t REG_SZ /d native,builtin
    reg 'HKCU\Software\Wine\DllOverrides' /v d3d10core /t REG_SZ /d native,builtin
  fi
else
  FAILED=1
fi
if [ -z "$FAILED" ]; then
  echo "Settings written using $WINE"
else
  echo "Could not write all settings, so the client's window or its Install update may not work."
  echo "Check that your Wine starts, then run this again. If you didn't give a path to wine, add it after the prefix folder."
fi
# The fix prints a line when it loads. A Wine that ignores DYLD_INSERT_LIBRARIES, or is not x86_64, prints none.
FIX="$(cd "$C/drshim" && pwd)/winefix.dylib"
if [ -n "$WINE" ] && [ -x "$WINE" ]; then
  if DYLD_INSERT_LIBRARIES="$FIX" "$WINE" --version 2>&1 | grep -q 'winefix: loaded'; then
    echo "This Wine can load the optional freeze fix: $FIX"
  else
    echo "This Wine can't load the optional freeze fix."
  fi
fi
echo "Next: start the client with C:\\drshim\\PlayEvolve.bat every time."
