# Heroic Games Launcher

Everything comes from Heroic's own Wine Manager. The Modded Evolve setup crashes on Heroic's Wine-Staging, and the client doesn't open on its Wine-Crossover, so you install with one and play with the other.

Checked up to the game's main menu. A match and online play have not been run this way yet.

1. In Heroic, open **Wine Manager** and install **Wine-Crossover-latest** (Wine-Crossover tab) and **Wine-Staging-macOS-latest** (Wine-Staging-macOS tab).
2. **Library**, **Add Game**. Title: `Modded Evolve`.
3. **Show Wine settings**. Wine version: **Wine Crossover**. Leave the WinePrefix as it is (`~/Games/Heroic/Prefixes/Modded Evolve`).
4. **Run Installer First**, choose the Modded Evolve setup file, install, then close the client when it opens.
5. Open Terminal and run:

   ```
   curl -L https://github.com/Cyphs/EvolveStage2Mac/archive/refs/heads/main.tar.gz | tar xz
   cd EvolveStage2Mac-main
   ./install/install-prefix.sh "$HOME/Games/Heroic/Prefixes/Modded Evolve"
   ```

6. Back in Heroic, **Select Executable**: `drive_c/drshim/PlayEvolve.bat` inside that prefix folder. In the file window, click **Show Options** and set **Format** to **Scripts**, or the file stays greyed out. **Finish**.
7. Open the game's settings (the sliders icon on its tile). On the **Wine** tab set **Crossover/Wine Version** to **Wine Staging** (not the DXMT one) and leave **Auto Install/Update DXVK on Prefix** on.
8. Press Play.

## With one Wine build

`install-prefix.sh` can unpack the setup itself, so Wine-Crossover isn't needed.

1. **Wine Manager**: install **Wine-Staging-macOS-latest**.
2. Open Terminal and run:

   ```sh
   curl -L https://github.com/Cyphs/EvolveStage2Mac/archive/refs/heads/main.tar.gz | tar xz
   cd EvolveStage2Mac-main
   ```

3. In the same window, paste this and type a space after it. Don't press Return yet.

   ```sh
   ./install/install-prefix.sh "$HOME/Games/Heroic/Prefixes/Modded Evolve"
   ```

4. Drag the Modded Evolve setup file from Finder onto the Terminal window. That fills in its location, so the line looks something like this, with your own folder and file name:

   ```sh
   ./install/install-prefix.sh "$HOME/Games/Heroic/Prefixes/Modded Evolve" /Users/yourname/Downloads/ModdedEvolveClient-Setup.exe
   ```

5. Press Return and wait until it says "Next: start the client".
6. In Heroic, **Add Game**. Title: `Modded Evolve`. Under **Show Wine settings**, Wine version: **Wine Staging** (not the DXMT one). **Select Executable**: `drive_c/drshim/PlayEvolve.bat` inside that prefix folder; in the file window, click **Show Options** and set **Format** to **Scripts**. **Finish**.
7. Press Play.

If Play does nothing the first time, quit Heroic and open it again. That goes for both ways.

## Freeze fix (optional)

Heroic's Wine Staging fails the freeze test, so expect the freeze described in [Troubleshooting](Troubleshooting.md#game-freezes). `install-prefix.sh` puts the fix in the prefix and prints its path. To load it, open the game's settings and add an environment variable named `DYLD_INSERT_LIBRARIES` with that path as its value.

Not tried in Heroic itself yet. Started from Terminal, the same Wine Staging build loads it and passes the freeze test.

Heroic can also use a CrossOver you have installed (it shows up in the Wine version list). In that case follow [CrossOver](CrossOver.md) instead.
