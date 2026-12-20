# Wine set up by hand

For people who already run Wine from Terminal. Stock Wine can't run the Modded Evolve setup, and the older Wine that can run it can't run the client, so you install with one build and play with another.

Checked up to the game's main menu. A match and online play have not been run this way yet.

You need Rosetta (`softwareupdate --install-rosetta`) and three downloads:

- [Wine-Crossover 23.7.1](https://github.com/Heroic-Games-Launcher/wine-crossover/releases), for the setup
- [Wine Staging](https://github.com/Gcenx/macOS_Wine_builds/releases) 11.23 or later, for playing
- [DXVK for macOS](https://github.com/Gcenx/DXVK-macOS/releases) (the `repack` file, not `builtin`)

DXMT and D3DMetal don't work on stock Wine; they need a Wine built from CrossOver's sources.

```
export WINEPREFIX="$HOME/evolve-prefix"
CX="/path/to/Wine-Crossover/Contents/Resources/wine/bin/wine64"
WINE="/path/to/Wine Staging.app/Contents/Resources/wine/bin/wine"

"$CX" "/path/to/Modded Evolve setup file.exe"
```

Install, close the client if it opens, then from this repo's folder:

```
"$(dirname "$CX")/wineserver" -w
"$WINE" wineboot -u
./install-prefix.sh "$WINEPREFIX" "$WINE" "/path/to/dxvk/x64"
```

The first line waits until the first Wine has fully closed. Start the client with this every time:

```
"$WINE" cmd /c 'C:\drshim\PlayEvolve.bat'
```

## With one Wine build

`install-prefix.sh` can unpack the setup itself, so Wine-Crossover isn't needed. A client update hasn't been through this way yet.

```
export WINEPREFIX="$HOME/evolve-prefix"
WINE="/path/to/Wine Staging.app/Contents/Resources/wine/bin/wine"
./install-prefix.sh "$WINEPREFIX" "$WINE" "/path/to/dxvk/x64" "/path/to/Modded Evolve setup file.exe"
"$WINE" cmd /c 'C:\drshim\PlayEvolve.bat'
```
