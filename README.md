# evolve-mac-drshim

Keeps **Modded Evolve (Stage 2)** running under **CrossOver on Apple Silicon Macs**. If you'd prefer a free alternative to CrossOver, it also works with [Sikarugir](#sikarugir-free).

Without it, three things go wrong on a Mac:

- The game closes itself while starting up, before the main menu shows (`[Error] Runaway thread` in `Game.log`).
- Once that is dealt with, the picture can freeze while the music keeps playing, most often when leaving a level or switching apps.
- The client's **Install update** button offers the same update again every time.

Unofficial and AI-assisted. I'm not on the Modded Evolve team. Nothing in the game or the mod is modified, patched or decrypted. Use at your own risk.

## Tested

CrossOver 26.3.0, Modded Evolve client 0.2.114 to 0.2.117, game Patch-1.3-Hotfix-12 to Hotfix-15, signed in online, solo modes and quick play, borderless window, DXMT, game on an external NVMe SSD over USB. Frame rates are the game's own 30-second averages with the game in front.

| Mac | Resolution | Frame rate |
| --- | --- | --- |
| M4 Mac mini (base model, 16 GB), macOS 27.0 | 1920x1080 | 58 to 60 fps most of the time (capped at 60 in the game's video settings; not tried uncapped), dips to 46 |
| M4 Mac mini (base model, 16 GB), macOS 27.0 | 2560x1440 | 50 to 61 fps in one run, 36 to 41 in another (on Hotfix-11) |
| M5 MacBook Pro (base model, 16 GB), macOS 27.0.1 | 1920x1200 | 55 fps (one short session, on Hotfix-11) |

Hotfix-12 brought the mod's own fps fix; rows marked Hotfix-11 were measured before it and should now be better. Longest session 20 minutes; a 10-minute match was played to the end. Two quick play matches with other players were played to the end: 42 fps on one map (Hotfix-14, MSync off), 56 fps on another (Hotfix-15, MSync on). The game drops to about 30 fps whenever it is not the front window; that is the game, not this.

## Install

1. Set up Modded Evolve in a CrossOver bottle the normal way.
2. Download this repo (green **Code** button, **Download ZIP**) and unzip it.
3. Open Terminal in the unzipped folder and run, with your bottle's name:

   ```sh
   ./install.sh "Your Bottle Name"
   ```

4. In CrossOver, select the bottle, click **Run Command**, enter `C:\drshim\PlayEvolve.bat`, tick **Save command as a launcher**, and run it.
5. The Modded Evolve client opens. Use it like normal.

Start the game from that launcher every time. Started any other way, the files aren't loaded and the game closes during startup again.

If macOS asks whether the launcher may run in the background, choose **Allow**; with **Don't Allow** the client hangs when it starts.

`install.sh` copies `bin/` to `C:\drshim` in the bottle and replaces the bottle's `robocopy.exe`, which in CrossOver is a stub that copies nothing (the cause of the update loop). If CrossOver or your bottles are somewhere unusual, set `CROSSOVER_APP` or `CX_BOTTLE_PATH` first.

To uninstall, delete the `drshim` folder and the launcher. The original `robocopy.exe` is kept as `drshim\robocopy.wine-stub.exe` if you want to put it back in `windows\system32` first.

## Sikarugir (free)

If you'd prefer a free alternative to CrossOver, [Sikarugir](https://github.com/Sikarugir-App/Sikarugir) wraps a Windows program in a Mac app, and the same files work in it. On the base M4 Mac mini (macOS 27.3, engine `WS12WineSikarugir11.0_2`, default settings) the hunter tutorial runs at about 60 fps at 1080p, capped at 60, on medium or low settings. The Practice Range freeze listed under Limits happens there too. Online play is not tried yet. macOS warns that these wrappers will stop opening in macOS 28.

1. Install Sikarugir Creator as its README describes.
2. In Sikarugir Creator, download the template and the engine `WS12WineSikarugir11.0_2`, then click **Create**.
3. Download this repo and open Terminal in its folder.

**New install:** open the new wrapper, click **Install Software**, then **Choose Setup Executable**, and pick the Modded Evolve setup file. When the setup is done, close the client and click **OK** on the wrapper's "Choose Executable" question. Then run

```sh
./install-sikarugir.sh "/path/to/Your Wrapper.app"
```

and open the wrapper app to play. After closing the client, give it about a minute before opening the wrapper again.

**Coming from CrossOver:** leave the wrapper empty and run

```sh
./install-sikarugir.sh "/path/to/Your Wrapper.app" --from-crossover "Your Bottle Name"
```

This copies the client, the game and your account out of the bottle, and it works even if CrossOver itself no longer starts. Play by opening `Play Modded Evolve.command`, which the script puts next to the wrapper. Opening the wrapper app directly will ask you to recover the account.

If you saved your private ID (client, friends panel, **Reveal / Copy / Save**), you can skip the copy: do a new install and use **Recover Account**.

## Other Wine setups

For Heroic Games Launcher, Wine set up by hand and so on. In the Wine prefix:

1. Copy `bin/` to `C:\drshim`.
2. Copy `bin/robocopy.exe` over `windows\system32\robocopy.exe`, and add `robocopy.exe` as `native,builtin` under `HKCU\Software\Wine\DllOverrides`.
3. Start the client with `C:\drshim\PlayEvolve.bat` every time.

## CrossOver settings

Windows 10 64-bit bottle, Graphics **DXMT**, MSync on, DLSS off, High Resolution Mode off.

Graphics backends compared on the base M4 Mac mini, same level, 1920x1200, about three minutes each (on Hotfix-11):

| Backend | Average fps | Slowest 1% of frames | |
| --- | --- | --- | --- |
| DXMT | 45 to 61, mostly 51 to 58 | 19 to 36 fps | felt smoothest |
| D3DMetal | 49 to 58 | 27 to 35 fps | close to DXMT |
| DXVK | 34 to 44 | 8 to 25 fps | choppy, menus slowed down too |

The problems this repo deals with happen on every backend.

## Controllers

A PlayStation controller is ignored by the game out of the box. To have CrossOver present it as an Xbox-style controller, run this once with your bottle's name, then quit everything in the bottle and start again:

```sh
"/Applications/CrossOver.app/Contents/SharedSupport/CrossOver/bin/wine" --bottle "Your Bottle Name" --cx-app reg.exe add 'HKLM\System\CurrentControlSet\Services\winebus' /v DisableHidraw /t REG_DWORD /d 1 /f
```

Tested with a DualSense over USB. Button prompts show Xbox labels.

## Checking it loaded

Log files appear in `C:\drshim`:

- `drwatch.log` gets `ModdedEvolveLauncher.exe pid=... inject=ok` when the client starts and `Evolve.exe pid=... inject=ok` when the game starts. No new line, or `inject=FAILED`, means it didn't load.
- `drshim.log` gets a `stats` line every 10 seconds with `hits` counting up once the menu is reached. It starts fresh each time the game starts; the run before is kept as `drshim.prev.log`.

If something goes wrong, those two files and `drgate.log` are what to attach to a report.

## Limits

- The freeze is not gone. In tutorials and solo modes it has not come back in more than a dozen sessions, where before it showed up in roughly every second or third. In sessions that load the Practice Range it still happens often: fifteen times in one night. It can freeze there on a restart, when switching apps during a load, or on Esc. MSync may or may not be behind it and is worth trying both ways: in a few runs each, restarting the level froze within 2 to 5 restarts with MSync on and not in 8 to 11 restarts with it off, but it also froze with MSync off, and I have not measured what turning it off does to frame rate. D3DMetal was no better in one run. The cause is not found yet.
- One crash is unexplained. Four times in about thirty sessions the game crashed failing to read one of its own variables (`c0000005 @ Evolve.exe+0x2eb700`, `+0x26d700`, `+0xe07800`): three times in a tutorial level, once in the Practice Range. I could not make it happen on purpose.
- Exclusive fullscreen with app switching is not retested; borderless window is what was used.
- 2560x1440 on a base M4 is borderline.
- This depends on Rosetta 2. Apple has said Rosetta will be cut back after macOS 27, so macOS 28 may change things. Untested.

## More

What causes each problem, how the files deal with it, and what would fix it on the mod's side: [DEVNOTE.md](DEVNOTE.md).

To build from source: `brew install mingw-w64`, then `./build.sh`. The files in `bin/` are what that produces.

MIT license, see [LICENSE](LICENSE).
