# MetalSharp Wine

[MetalSharp Wine](https://github.com/metalsharp/MetalSharp-Wine) is free. Use its x86_64 app; the arm64 one isn't supported yet. Written for version 17.0, and only played in the Practice Range so far, on a base M4 Mac mini.

1. Download the x86_64 zip from its [latest release](https://github.com/metalsharp/MetalSharp-Wine/releases/latest), unzip it and put the app in **Applications**. It needs Rosetta (`softwareupdate --install-rosetta`).
2. Open Terminal and download this repo. It goes into `EvolveStage2Mac-main` in your home folder:

   ```sh
   curl -L https://github.com/Cyphs/EvolveStage2Mac/archive/refs/heads/main.tar.gz | tar xz
   cd EvolveStage2Mac-main
   ```

3. In the same window, run this with the path to your setup file. Type it up to the first quote, then drag the setup file into the Terminal window to fill in the path:

   ```sh
   ./install/install-metalsharp.sh "/path/to/Modded Evolve setup file.exe"
   ```

4. In your home folder, open `Games/modded-evolve` and double-click `Play Modded Evolve.command`. The client can take a minute or two to show. Start it this way every time.

If you already have the game, choose its folder in the client. Your Mac's files are on the `Z:` drive. The first Play after that takes longer because the client checks the whole game.

If Play does nothing after you pick your name, close the client and open it again ([why](Troubleshooting.md#play-does-nothing-on-the-first-run)).

The freeze fix is included, and MetalSharp's app isn't changed.

To update, follow [these steps](../README.md#getting-a-newer-version-of-these-files); the install command is `./install/install-metalsharp.sh` without the setup file. To uninstall, delete the `modded-evolve` folder, which also deletes the game if the client downloaded it there.
