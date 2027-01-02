# EvolveStage2Mac

Keeps **Modded Evolve (Stage 2)** running on **Apple Silicon Macs**, under CrossOver, the free Sikarugir, MetalSharp Wine, GameHub, Heroic Games Launcher or Wine set up by hand.

TLDR:

- The game closes itself while starting up because it needs hardware breakpoints, which don't work under Rosetta. A small DLL loaded with the game does their job instead.
- **Install update** loops because the client's updater uses `robocopy`, a Windows copy tool that's only a placeholder in Wine. This adds one that works.
- Most freezes (the picture stops, the music keeps playing) come from a bug in Wine on macOS. The freeze fix corrects it: included with MetalSharp Wine and Sikarugir, optional for CrossOver, Heroic and Wine set up by hand.

Unofficial and AI-assisted. I'm not on the Modded Evolve team. Nothing in the game or the mod is modified, patched or decrypted. Use at your own risk.

**Modded Evolve isn't officially supported on macOS. Please don't send its team tickets or logs for crashes or other problems on a Mac.** Report them in this repo's [GitHub issues](https://github.com/Cyphs/EvolveStage2Mac/issues), in the [Discord thread](https://discord.com/channels/1383735208045445160/1575945749521498153/1583743694799118486) or in a DM to InternalErrorX on Discord. Say which install method you used and its version (for example CrossOver 26.3), your Mac and your macOS version.

## Install

Pick the one you use. If you don't have any yet, CrossOver is the most tested, and Sikarugir and MetalSharp Wine are free and include the freeze fix.

- [CrossOver](Instructions/CrossOver.md)
- [Sikarugir](Instructions/Sikarugir.md), a free alternative to CrossOver
- [MetalSharp Wine](Instructions/MetalSharp.md), also free
- [GameHub](Instructions/GameHub.md)
- [Heroic Games Launcher](Instructions/Heroic.md)
- [Wine set up by hand](Instructions/Wine.md)

Then start the client the way your setup's page says, every time. Started any other way, the files aren't loaded and the game closes during startup again.

Freezes, crashes, checking it loaded, PlayStation controllers, the Test Environment client and uninstalling: [Troubleshooting](Instructions/Troubleshooting.md).

## Limits

- You may still get freezes or crashes. The files from December 25, 2026 fix one crash that could happen at any time, often after changing the resolution or window mode. If the game still closes, [do this](Instructions/Troubleshooting.md#game-still-crashes). The freeze fix isn't included for GameHub yet ([details](DEVNOTE.md#the-wine-freeze)). Everything else works there.
- With older copies of these files the game starts to stutter for about half a second every few minutes after a while. v20 went through 80 minutes without it in CrossOver and on MetalSharp Wine, but both were played by a script. Longer sessions may still bring it back. Restarting the game clears it ([what to do](Instructions/Troubleshooting.md#short-stutters-every-few-minutes)).
- Leave DLSS, FSR and frame generation off in the game's options (new in client 0.2.124). FSR doesn't work in CrossOver, and with older copies of these files it closes the game ([what to do](Instructions/Troubleshooting.md#game-closes-after-turning-on-fsr)). The other two haven't been tried.
- This depends on Rosetta 2, which Apple is cutting back after macOS 27. Native ARM versions of Wine aren't supported yet ([what was tried](DEVNOTE.md#native-arm-wine)). CrossOver 27, planned for spring 2027, is one of those, so [stay on 26.3](Instructions/CrossOver.md).

## Getting a newer version of these files

The client doesn't update the files from this repo. When there's a new version here:

1. Close the game and the client.
2. Open Terminal and download it again, over the old copy:

   ```sh
   cd ~
   curl -L https://github.com/Cyphs/EvolveStage2Mac/archive/refs/heads/main.tar.gz | tar xz
   cd EvolveStage2Mac-main
   ```

3. Run the install command from your setup's page again, without the setup file. On Sikarugir, also leave out `--from-crossover` and the bottle name. The script says which version it installed and which one was there before.
4. Start the game the same way as before.

GameHub has no install command. [Download the ZIP](https://github.com/Cyphs/EvolveStage2Mac/archive/refs/heads/main.zip) and replace the `bin` folder inside the old folder with the new `bin`.

Your game and settings stay as they are. The separate CrossOver freeze fix only needs its script run again if you made it before v0.8 (December 21, 2026).

## Tested

Base M4 Mac mini and M5 MacBook Pro (16 GB) on macOS 27, mostly in CrossOver 26.3. On the Mac mini it's very playable at 1080p on medium settings ([settings](Instructions/CrossOver.md#settings)). The other setups have been tested less; each one's page says how far. More in the [developer notes](DEVNOTE.md#what-is-verified-and-what-is-not).

## More

What causes each problem, how the files deal with it, and what would fix it, for the mod's developers, Wine developers and anyone digging in: [DEVNOTE.md](DEVNOTE.md).

To build from source: `brew install mingw-w64`, then `./src/build.sh`. It makes the `.dll` and `.exe` files in `bin/` and `tests/`, and `metalsharp/winefix.dylib` (needs Apple's command line tools). The `.bat` files are written by hand. The patched Wine files in `wine/` are built separately; their source is in [wine/README.md](wine/README.md).

MIT license, see [LICENSE](LICENSE), except the Wine files in `wine/`, the Wine patches in `patches/` and `winefix` (`src/winefix.c`, `metalsharp/`), which are LGPL 2.1 like Wine ([wine/COPYING.LIB](wine/COPYING.LIB)), and innoextract in `tools/`, which has [its own](tools/innoextract-LICENSE.txt).
