# CrossOver

**Stay on CrossOver 26.3.** CrossOver 27 is [planned for spring 2027](https://www.codeweavers.com/blog/jschmid/2026/12/31/thanks-well-take-it-from-here-crossover-27) and runs natively on Apple silicon. These files only work with the Intel version of Wine, and the install script stops if it's missing. You can [keep using CrossOver 26](https://www.codeweavers.com/blog/mjohnson/2026/6/11/whats-in-and-whats-out-for-crossover-27) after 27 is out, so skip that update when it's offered.

1. Set up Modded Evolve in a CrossOver bottle the normal way.
2. Open Terminal and download this repo. It goes into `EvolveStage2Mac-main` in your home folder:

   ```sh
   curl -L https://github.com/Cyphs/EvolveStage2Mac/archive/refs/heads/main.tar.gz | tar xz
   cd EvolveStage2Mac-main
   ```

3. In the same window, run this with your bottle's name:

   ```sh
   ./install/install-crossover.sh "Your Bottle Name"
   ```

4. In CrossOver, select the bottle, click **Run Command**, enter `C:\drshim\PlayEvolve.bat`, tick **Save command as a launcher**, and run it.
5. The Modded Evolve client opens. Use it like normal.

Start the game from that launcher every time. Started any other way, the files aren't loaded and the game closes during startup again.

If macOS asks whether the launcher may run in the background, choose **Allow**; with **Don't Allow** the client hangs when it starts.

## Freeze fix (optional)

The game can freeze (picture stops, music keeps playing), most often seen in the Practice Range, because of a bug in CrossOver's Wine. This makes a patched copy of CrossOver that fixes it. Your normal CrossOver isn't changed, and both use the same bottles. Only for CrossOver 26.3.0.39832; the script checks and refuses any other version.

1. Quit CrossOver.
2. In Terminal, in the `EvolveStage2Mac-main` folder (`cd ~/EvolveStage2Mac-main`):

   ```sh
   ./install/install-crossover-fix.sh
   ```

   It makes `CrossOver-Evolve.app` next to your CrossOver (set `CROSSOVER_APP` if CrossOver isn't in `/Applications`).
3. Open CrossOver-Evolve. The first time, macOS says it's damaged and should be moved to the Trash. It isn't damaged; macOS says that because a file in it was changed. Click **Cancel**, go to System Settings › Privacy & Security, scroll to Security and click **Open Anyway** next to the message about CrossOver-Evolve. Click **Open** and enter your Mac password.
4. Start Evolve from your launcher in CrossOver-Evolve, as before. Don't run CrossOver and CrossOver-Evolve at the same time.

If you made it before v0.8 (December 21, 2026), run the script again to get the current `ntdll.so` (delete `CrossOver-Evolve.app.old` afterwards). To undo it, delete `CrossOver-Evolve.app`. If CrossOver-Evolve offers to update itself, skip it: the update would replace the fixed file. The fix is built for one CrossOver version, so after you update your normal CrossOver, the script refuses until there's a build for the new version. What's in the patch and its source: [wine/README.md](../wine/README.md).

`install-crossover.sh` copies `bin/` to `C:\drshim` in the bottle and replaces the bottle's `robocopy.exe`, which in CrossOver is a stub that copies nothing (the cause of the update loop). If CrossOver or your bottles are somewhere unusual, set `CROSSOVER_APP` or `CX_BOTTLE_PATH` first.

## Settings

Windows 10 64-bit bottle, Graphics **DXMT**, MSync on, DLSS off, High Resolution Mode off. On the base M4 Mac mini, 1080p on medium settings in the game is very playable.

Graphics backends compared on the base M4 Mac mini, same level, 1920x1200, about three minutes each (on Hotfix-11):

| Backend | Average fps | Slowest 1% of frames | |
| --- | --- | --- | --- |
| DXMT | 45 to 61, mostly 51 to 58 | 19 to 36 fps | felt smoothest |
| D3DMetal | 49 to 58 | 27 to 35 fps | close to DXMT |
| DXVK | 34 to 44 | 8 to 25 fps | choppy, menus slowed down too |

These were measured with the game capped at 60 fps and vsync on. Uncapped with vsync off also works and can go much higher, depending on the map and video settings. Try both and see which you prefer.

The problems this repo deals with happen on every backend.
