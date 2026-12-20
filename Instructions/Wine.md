# Wine set up by hand

For people who already run Wine from Terminal. These steps have not been run with Modded Evolve.

You need Rosetta (`softwareupdate --install-rosetta`) and one of these Wine builds:

- **Wine with DXMT.** `Wine Staging.app` from [Gcenx/macOS_Wine_builds](https://github.com/Gcenx/macOS_Wine_builds/releases); its `wine` is at `Wine Staging.app/Contents/Resources/wine/bin/wine`. Add [DXMT](https://github.com/3Shain/dxmt/releases) as its [installation guide](https://github.com/3Shain/dxmt/wiki/DXMT-Installation-Guide-for-Geeks) describes.
- **Game Porting Toolkit (D3DMetal).** `Game Porting Toolkit.app` from [Gcenx/game-porting-toolkit](https://github.com/Gcenx/game-porting-toolkit/releases); its `wine64` is at `Game Porting Toolkit.app/Contents/Resources/wine/bin/wine64`. D3DMetal is Apple's and comes inside it, under Apple's license.

With `WINE` set to that `wine` or `wine64` and a new folder as the prefix:

```sh
export WINEPREFIX="$HOME/evolve-prefix"
"$WINE" "/path/to/Modded Evolve setup file.exe"
```

Close the client when the setup is done, then from this repo's folder:

```sh
./install-prefix.sh "$WINEPREFIX" "$WINE"
```

Start the client this way every time:

```sh
"$WINE" cmd /c 'C:\drshim\PlayEvolve.bat'
```
