#!/bin/sh
# Puts the files from bin/ into any Wine prefix that already has Modded Evolve installed
# (Heroic Games Launcher, Wine set up by hand and so on).
#   ./install-prefix.sh "/path/to/prefix" ["/path/to/wine"]
# The prefix is the folder that holds drive_c. What it does:
#   - copies bin/* to C:\drshim in the prefix
#   - replaces the prefix's robocopy.exe (a stub in Wine that copies nothing, which makes the client's
#     "Install update" loop for ever) with a working one, keeps the stub as robocopy.wine-stub.exe, and tells the
#     prefix to prefer it. That last part needs wine: the one given, else one found in PATH or in Heroic's tools.
set -e
PREFIX="$1"; WINE="$2"
[ -n "$PREFIX" ] || { echo "usage: $0 \"/path/to/prefix\" [\"/path/to/wine\"]"; exit 1; }
HERE="$(cd "$(dirname "$0")" && pwd)"
C="$PREFIX/drive_c"
[ -d "$C/windows/system32" ] || { echo "No Wine prefix at $PREFIX (it should hold drive_c)"; exit 1; }
mkdir -p "$C/drshim"
cp "$HERE"/bin/* "$C/drshim/"
SYS="$C/windows/system32"
if [ -f "$SYS/robocopy.exe" ] && ! cmp -s "$SYS/robocopy.exe" "$HERE/bin/robocopy.exe" && [ ! -f "$C/drshim/robocopy.wine-stub.exe" ]; then
  cp "$SYS/robocopy.exe" "$C/drshim/robocopy.wine-stub.exe"
fi
cp "$HERE/bin/robocopy.exe" "$SYS/robocopy.exe"
echo "Installed into $C/drshim"
[ -n "$WINE" ] || WINE="$(command -v wine || true)"
[ -n "$WINE" ] || WINE="$(find "$HOME/Library/Application Support/heroic/tools/wine" -type f \( -name wine -o -name wine64 \) -path '*/bin/*' 2>/dev/null | head -1)"
if [ -n "$WINE" ] && [ -x "$WINE" ] && WINEPREFIX="$PREFIX" WINEDEBUG=-all "$WINE" reg add 'HKCU\Software\Wine\DllOverrides' /v robocopy.exe /t REG_SZ /d native,builtin /f >/dev/null 2>&1; then
  echo "Set robocopy.exe to native,builtin using $WINE"
else
  echo "Could not set the robocopy override. Run this with your wine, or add robocopy.exe as native,builtin in winecfg, Libraries:"
  echo "  WINEPREFIX=\"$PREFIX\" wine reg add 'HKCU\\Software\\Wine\\DllOverrides' /v robocopy.exe /t REG_SZ /d native,builtin /f"
fi
echo "Next: start the client with C:\\drshim\\PlayEvolve.bat every time."
