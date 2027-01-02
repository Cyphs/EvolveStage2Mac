# EvolveStage2Mac

Play **Modded Evolve (Stage 2)** on an **Apple Silicon Mac**.

| On a Mac without this | With it |
| --- | --- |
| The game closes about half a minute after you start it | It starts and keeps running |
| **Install update** in the client starts over and over | Updates install |
| The picture freezes while the music keeps playing | Stopped by the freeze fix in every test so far |

The game and the mod stay as they are; nothing in them is changed. This is an unofficial fan project, not made by the Modded Evolve team. Use it at your own risk.

## Install

**1. Pick how you want to run it.** All of them need a Mac with Apple silicon.

| | Cost | Freeze fix | Tested |
| --- | --- | --- | --- |
| [CrossOver 26.3](Instructions/CrossOver.md) | paid, has a trial | one extra step | the most |
| [Sikarugir](Instructions/Sikarugir.md) | free | included | against the AI |
| [MetalSharp Wine](Instructions/MetalSharp.md) | free | included | against the AI |
| [GameHub](Instructions/GameHub.md) | free, no sign-in | not yet | one match |
| [Heroic](Instructions/Heroic.md) | free | extra step | up to the main menu |
| [Wine by hand](Instructions/Wine.md) | free | included in the command | up to the main menu |

Not sure? Take CrossOver if you have it, otherwise Sikarugir or MetalSharp Wine. Its page shows how to get that far; then come back here. GameHub and Wine by hand have their own steps, so stay on their pages.

**2. Open Terminal** (press ⌘ Space, type `Terminal`, press Return), paste this and press Return:

```sh
cd ~ && curl -L https://github.com/Cyphs/EvolveStage2Mac/archive/refs/heads/main.tar.gz | tar xz && ./EvolveStage2Mac-main/install.sh
```

It downloads these files, finds your setup and asks before it changes anything.

**3. Start the game the way it tells you at the end**, every time. Started any other way, the fix isn't loaded and the game closes again.

## Update

Close the game and the client, then run the same command again. It shows which version you had and which one you have now. Your game and settings stay as they are.

The client's own **Install update** is separate: that updates Modded Evolve, not these files. Wine set up by hand has its own [update step](Instructions/Wine.md). For GameHub, [download the ZIP](https://github.com/Cyphs/EvolveStage2Mac/archive/refs/heads/main.zip) and replace the `bin` folder inside the old folder with the new one.

## Something wrong?

Look in [Troubleshooting](Instructions/Troubleshooting.md) first. If that doesn't help, [open an issue](https://github.com/Cyphs/EvolveStage2Mac/issues/new/choose), write in the [Discord thread](https://discord.com/channels/1383735208045445160/1575945749521498153/1583743694799118486), or send InternalErrorX a DM on Discord. Say what you run it with and its version (for example CrossOver 26.3), your Mac and your macOS version.

**Please don't send Mac problems to the Modded Evolve team.** They don't support macOS.

## Good to know

- You may still get a freeze or a crash now and then. [What to do](Instructions/Troubleshooting.md#game-still-crashes).
- Leave DLSS, FSR and frame generation off in the game's options. [Why](Instructions/Troubleshooting.md#game-closes-after-turning-on-fsr).
- After a long session the game may start to stutter for half a second every few minutes. It didn't in two 80-minute tests with the newest files; if it does, restarting the game clears it. [More](Instructions/Troubleshooting.md#short-stutters-every-few-minutes).
- All of these setups need Rosetta 2, which Apple is cutting back after macOS 27. [Native ARM versions of Wine](DEVNOTE.md#native-arm-wine) don't work well enough yet.
- Stay on CrossOver 26.3. Version 27 is planned for spring 2027 and works differently, so these files won't work in it yet. [More](Instructions/CrossOver.md).

Tested on a base M4 Mac mini and an M5 MacBook Pro, both with 16 GB and macOS 27. On the Mac mini it's very playable at 1080p on medium ([settings](Instructions/CrossOver.md#settings)).

## For developers

[DEVNOTE.md](DEVNOTE.md) has what causes each problem, how it's dealt with, what was tested and what wasn't.

To build from source: `brew install mingw-w64`, then `./src/build.sh`. It makes the `.dll` and `.exe` files in `bin/` and `tests/`, and `metalsharp/winefix.dylib` (needs Apple's command line tools). The `.bat` files are written by hand. The patched Wine files in `wine/` are built separately; their source is in [wine/README.md](wine/README.md).

MIT license, see [LICENSE](LICENSE), except the Wine files in `wine/`, the Wine patches in `patches/` and `winefix` (`src/winefix.c`, `metalsharp/`), which are LGPL 2.1 like Wine ([wine/COPYING.LIB](wine/COPYING.LIB)), and innoextract in `tools/`, which has [its own](tools/innoextract-LICENSE.txt).
