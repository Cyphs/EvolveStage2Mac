# CrossOver

> [!IMPORTANT]
> Stay on CrossOver 26.3. Version 27 is [planned for spring 2027](https://www.codeweavers.com/blog/jschmid/2026/12/31/thanks-well-take-it-from-here-crossover-27) and works differently, so these files won't work in it yet. You can [keep using 26](https://www.codeweavers.com/blog/mjohnson/2026/6/11/whats-in-and-whats-out-for-crossover-27) after it's out, so skip that update when it's offered.

1. Set up Modded Evolve in a CrossOver bottle the normal way.
2. Quit CrossOver. Open Terminal, paste this and press Return:

   ```sh
   cd ~ && curl -L https://github.com/Cyphs/EvolveStage2Mac/archive/refs/heads/main.tar.gz | tar xz && ./EvolveStage2Mac-main/install.sh
   ```

   It finds your bottle and asks before it changes anything. Say yes to the [freeze fix](#freeze-fix) too.
3. In CrossOver, select the bottle, click **Run Command**, enter `C:\drshim\PlayEvolve.bat`, tick **Save command as a launcher**, and run it.
4. The Modded Evolve client opens. Use it like normal, and start it from that launcher every time.

If macOS asks whether the launcher may run in the background, choose **Allow**. With **Don't Allow** the client hangs when it starts.

## Freeze fix

Without it the game can freeze: the picture stops and the music keeps playing. That's a bug in CrossOver's Wine. The fix is a second app, **CrossOver-Evolve**, which uses the same bottles. Your normal CrossOver isn't changed. It only works with CrossOver 26.3.0.39832.

The command above offers to make it. The first time you open CrossOver-Evolve, macOS says it's damaged and should be moved to the Trash. It isn't; macOS says that because one file in it was changed.

1. Click **Cancel**.
2. Go to System Settings › Privacy & Security, scroll to Security and click **Open Anyway** next to the message about CrossOver-Evolve.
3. Click **Open** and enter your Mac password.

Then play Evolve from CrossOver-Evolve, with the same launcher. Don't run it and your normal CrossOver at the same time, and skip any update it offers, because that would undo the fix.

If yours is from before v0.8 (December 21, 2026), the command above notices and offers to make it again. Delete `CrossOver-Evolve.app.old` afterwards. To undo the fix, delete `CrossOver-Evolve.app`. [What's in the patch](../wine/README.md).

## Settings

Windows 10 64-bit bottle, Graphics **DXMT**, MSync on, DLSS off, High Resolution Mode off. On the base M4 Mac mini, 1080p on medium settings in the game is very playable.

Turn off **Low Power Mode** on your Mac before playing (System Settings › Energy, or Battery on a MacBook). In one match on the Mac mini the game averaged about 35 fps with it on and about 70 with it off.

Graphics backends compared on the base M4 Mac mini, same level, 1920x1200, about three minutes each (on Hotfix-11):

| Backend | Average fps | Slowest 1% of frames | |
| --- | --- | --- | --- |
| DXMT | 45 to 61, mostly 51 to 58 | 19 to 36 fps | felt smoothest |
| D3DMetal | 49 to 58 | 27 to 35 fps | close to DXMT |
| DXVK | 34 to 44 | 8 to 25 fps | choppy, menus slowed down too |

These were measured with the game capped at 60 fps and vsync on. Uncapped with vsync off also works and can go much higher, depending on the map and video settings. Try both and see which you prefer.

The problems this repo deals with happen on every backend.

<details>
<summary>Doing it without the questions, and CrossOver in an unusual place</summary>

In the `EvolveStage2Mac-main` folder:

```sh
./install/install-crossover.sh "Your Bottle Name"
```

```sh
./install/install-crossover-fix.sh
```

The first one copies `bin/` to `C:\drshim` in the bottle and replaces the bottle's `robocopy.exe`, a stub in CrossOver that copies nothing, which is why **Install update** loops. If CrossOver or your bottles are somewhere unusual, set `CROSSOVER_APP` or `CX_BOTTLE_PATH` first; that works for `install.sh` too.

</details>
