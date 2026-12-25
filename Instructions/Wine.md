# Wine set up by hand

For people who already run Wine from Terminal. Stock Wine can't run the Modded Evolve setup, and the older Wine that can run it can't run the client, so you install with one build and play with another.

Checked up to the game's main menu. A match and online play have not been run this way yet.

You need Rosetta (`softwareupdate --install-rosetta`) and three downloads:

- [Wine-Crossover 23.7.1](https://github.com/Heroic-Games-Launcher/wine-crossover/releases), for the setup
- [Wine Staging](https://github.com/Gcenx/macOS_Wine_builds/releases) 11.23 or later, for playing
- [DXVK for macOS](https://github.com/Gcenx/DXVK-macOS/releases) (the `repack` file, not `builtin`)

DXMT and D3DMetal don't work on stock Wine; they need a Wine built from CrossOver's sources.

Run everything in one Terminal window. The later commands use what the first lines set, so after opening a new window, run the `export WINEPREFIX`, `CX` and `WINE` lines again.

```
export WINEPREFIX="$HOME/evolve-prefix"
CX="/path/to/Wine-Crossover/Contents/Resources/wine/bin/wine64"
WINE="/path/to/Wine Staging.app/Contents/Resources/wine/bin/wine"

"$CX" "/path/to/Modded Evolve setup file.exe"
```

Install, close the client if it opens, then download this repo and run the script:

```
curl -L https://github.com/Cyphs/EvolveStage2Mac/archive/refs/heads/main.tar.gz | tar xz
cd EvolveStage2Mac-main
"$(dirname "$CX")/wineserver" -w
"$WINE" wineboot -u
./install/install-prefix.sh "$WINEPREFIX" "$WINE" "/path/to/dxvk/x64"
```

The `wineserver` line waits until the first Wine has fully closed. To update this repo's files later, follow [these steps](../README.md#getting-a-newer-version-of-these-files). For the install command, set `WINEPREFIX` and `WINE` again and run only the last line. Start the client with this every time:

```
DYLD_INSERT_LIBRARIES="$WINEPREFIX/drive_c/drshim/winefix.dylib" "$WINE" cmd /c 'C:\drshim\PlayEvolve.bat'
```

`DYLD_INSERT_LIBRARIES` loads the freeze fix ([Troubleshooting](Troubleshooting.md#game-freezes)) into Wine, which then prints `winefix: loaded` lines in Terminal. On Wine Staging 11.23 the freeze test fails within 2 seconds without it and passes with it. The game hasn't been played with it on this Wine.

## With one Wine build

`install-prefix.sh` can unpack the setup itself, so Wine-Crossover isn't needed.

```
export WINEPREFIX="$HOME/evolve-prefix"
WINE="/path/to/Wine Staging.app/Contents/Resources/wine/bin/wine"
curl -L https://github.com/Cyphs/EvolveStage2Mac/archive/refs/heads/main.tar.gz | tar xz
cd EvolveStage2Mac-main
./install/install-prefix.sh "$WINEPREFIX" "$WINE" "/path/to/dxvk/x64" "/path/to/Modded Evolve setup file.exe"
DYLD_INSERT_LIBRARIES="$WINEPREFIX/drive_c/drshim/winefix.dylib" "$WINE" cmd /c 'C:\drshim\PlayEvolve.bat'
```
