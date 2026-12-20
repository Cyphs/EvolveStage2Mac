# Heroic Games Launcher

Written from Heroic's documentation (2.22). These steps have not been run with Modded Evolve.

1. In Heroic's **Wine Manager**, install **Wine-Staging** and use its **DXMT** variant, or install **Game Porting Toolkit** if you prefer D3DMetal.
2. In the library, click **Add Game** and give it a title, for example `Modded Evolve`.
3. Click **Show Wine settings**, pick that Wine version, and note the **WinePrefix** folder. By default it is `~/Games/Heroic/Prefixes/default/` followed by the title.
4. Click **Run Installer First** and pick the Modded Evolve setup file. When the setup is done, close the client.
5. Download this repo, open Terminal in its folder, and run, with that WinePrefix folder:

   ```sh
   ./install-prefix.sh "$HOME/Games/Heroic/Prefixes/default/Modded Evolve"
   ```

6. Back in **Add Game**, set **Select Executable** to `drive_c/drshim/PlayEvolve.bat` in the prefix and click **Finish**. If it only accepts an `.exe`, pick the client's `ModdedEvolveLauncher.exe`, then set `PlayEvolve.bat` as the alternative EXE under the game's settings, **Advanced**.

Start it from Heroic's library every time. Don't change the Wine version of an existing prefix; Heroic's documentation says that can break it.

Heroic can also use the paid CrossOver. In that case follow [CrossOver](CrossOver.md) with the bottle Heroic uses.
