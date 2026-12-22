# evolve-mac-drshim

Keeps **Modded Evolve (Stage 2)** running on **Apple Silicon Macs**, under CrossOver, the free Sikarugir, MetalSharp Wine, GameHub, Heroic Games Launcher or Wine set up by hand.

Fixes:

- The game closing itself while starting up (`[Error] Runaway thread` in `Game.log`).
- The client's **Install update** button offering the same update again every time.
- Most freezes where the picture stops while the music keeps playing.

Unofficial and AI-assisted. I'm not on the Modded Evolve team. Nothing in the game or the mod is modified, patched or decrypted. Use at your own risk.

## Install

Pick the one you use:

- [CrossOver](Instructions/CrossOver.md)
- [Sikarugir](Instructions/Sikarugir.md), a free alternative to CrossOver
- [MetalSharp Wine](Instructions/MetalSharp.md), also free, with the freeze fix included
- [GameHub](Instructions/GameHub.md)
- [Heroic Games Launcher](Instructions/Heroic.md)
- [Wine set up by hand](Instructions/Wine.md)

Then start the client with `C:\drshim\PlayEvolve.bat` every time (in GameHub, its Play button; with MetalSharp Wine, `Play Modded Evolve.command`). Started any other way, the files aren't loaded and the game closes during startup again.

Freezes, checking it loaded, PlayStation controllers, the Test Environment client and uninstalling: [Troubleshooting](Instructions/Troubleshooting.md).

## Limits

- You may still get freezes or crashes. The freezes seen so far were mostly in the Practice Range, but they come from a bug in Wine on macOS (not Rosetta) that probably isn't limited to it. On CrossOver 26.3 an optional patched copy of CrossOver fixes them in the sessions tested so far ([how](Instructions/CrossOver.md#freeze-fix-optional)). The MetalSharp Wine setup includes the fix. Other setups need it in their Wine: FineWine has merged it ([#208](https://github.com/stoicswe/FineWine/pull/208)), MacGameFix won't add it for CrossOver 26.3 ([#430](https://github.com/MathiasKowoll/MacGameFix/issues/430)), and CodeWeavers has the report ([details](DEVNOTE.md#the-wine-freeze)).
- This depends on Rosetta 2, which Apple is cutting back after macOS 27. Native ARM versions of Wine aren't supported yet ([what was tried](DEVNOTE.md#native-arm-wine)).

## Tested

Base M4 Mac mini and M5 MacBook Pro (16 GB), macOS 27, CrossOver 26.3 and Sikarugir. On the Mac mini at 1920x1080 with DXMT and medium settings it's very playable, though the frame rate varies by map. Both capped at 60 fps with vsync on and uncapped with vsync off work, so try each and see which you prefer. MetalSharp Wine 17.0 (x86_64) was checked in the Practice Range on the Mac mini. GameHub 0.8.613 was checked with one match on the Mac mini. Heroic and Wine set up by hand were only checked up to the main menu.

## More

What causes each problem, how the files deal with it, and what would fix it, for the mod's developers, Wine developers and anyone digging in: [DEVNOTE.md](DEVNOTE.md).

To build from source: `brew install mingw-w64`, then `./build.sh`. The files in `bin/` are what that produces. The patched Wine files in `wine/` are built separately; their source is in [wine/README.md](wine/README.md).

MIT license, see [LICENSE](LICENSE), except the Wine files in `wine/`, the Wine patches in `patches/` and `winefix` (`src/winefix.c`, `metalsharp/`), which are LGPL 2.1 like Wine ([wine/COPYING.LIB](wine/COPYING.LIB)), and innoextract in `tools/`, which has [its own](tools/innoextract-LICENSE.txt).
