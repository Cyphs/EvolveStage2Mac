#!/bin/sh
# Puts the files from bin/ into any Wine prefix that already has Modded Evolve installed
# (for Wine setups other than CrossOver and Sikarugir).
#   ./install-prefix.sh "/path/to/prefix" ["/path/to/wine"] ["/path/to/dxvk/x64"]
# The prefix is the folder that holds drive_c. What it does:
#   - copies bin/* to C:\drshim in the prefix
#   - replaces the prefix's robocopy.exe (a stub in Wine that copies nothing, which makes the client's
#     "Install update" loop for ever) with a working one, keeps the stub as robocopy.wine-stub.exe, and tells the
#     prefix to prefer it
#   - reports an ordinary graphics card to the game, so stock Wine does not make it show
#     "Unsupported video card detected" at every start
#   - with a DXVK folder given: copies its d3d11.dll and d3d10core.dll into the prefix and tells the prefix to use them
# The settings need wine: the one given, else one found in PATH or in Heroic's tools.
set -e
PREFIX="$1"; WINE="$2"; DXVK="$3"
[ -n "$PREFIX" ] || { echo "usage: $0 \"/path/to/prefix\" [\"/path/to/wine\"] [\"/path/to/dxvk/x64\"]"; exit 1; }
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
if [ -n "$DXVK" ]; then
  [ -f "$DXVK/d3d11.dll" ] || { echo "No d3d11.dll in $DXVK (give the x64 folder of DXVK)"; exit 1; }
  cp "$DXVK/d3d11.dll" "$DXVK/d3d10core.dll" "$SYS/"
  echo "Copied DXVK into the prefix"
fi
reg() { WINEPREFIX="$PREFIX" WINEDEBUG=-all "$WINE" reg add "$@" /f >/dev/null 2>&1; }
if [ -n "$WINE" ] && [ -x "$WINE" ] && reg 'HKCU\Software\Wine\DllOverrides' /v robocopy.exe /t REG_SZ /d native,builtin; then
  reg 'HKCU\Software\Wine\Direct3D' /v VideoPciVendorID /t REG_DWORD /d 0x1002
  reg 'HKCU\Software\Wine\Direct3D' /v VideoPciDeviceID /t REG_DWORD /d 0x67df
  if [ -n "$DXVK" ]; then
    reg 'HKCU\Software\Wine\DllOverrides' /v d3d11 /t REG_SZ /d native,builtin
    reg 'HKCU\Software\Wine\DllOverrides' /v d3d10core /t REG_SZ /d native,builtin
  fi
  echo "Settings written using $WINE"
else
  echo "Could not write the settings. Give the path to your wine as the second argument and run this again."
fi
echo "Next: start the client with C:\\drshim\\PlayEvolve.bat every time."
