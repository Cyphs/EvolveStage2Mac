# MetalSharp Wine

[MetalSharp Wine](https://github.com/metalsharp/MetalSharp-Wine) is free and comes as two apps. This uses the **x86_64** one, which runs on Rosetta. The arm64 app isn't supported here.

On the base M4 Mac mini (macOS 27.3, MetalSharp Wine 17.0) the Practice Range ran at about 59 fps at 1080p, capped at 60, in two sessions of 35 to 45 minutes with 47 restarts in all and no freeze. Other maps and online play are not tried yet.

1. Download `MetalSharp-Wine-<version>-x86_64.zip` from the [latest release](https://github.com/metalsharp/MetalSharp-Wine/releases/latest), unzip it and move the app to your **Applications** folder.
2. If you don't have Rosetta yet, run this in Terminal:

   ```sh
   softwareupdate --install-rosetta
   ```

3. Download this repo (green **Code** button, **Download ZIP**) and unzip it.
4. Open Terminal in the unzipped folder and run, with the path to your Modded Evolve setup file (you can drag the file into the Terminal window):

   ```sh
   ./install-metalsharp.sh "/path/to/Modded Evolve setup.exe"
   ```

   This takes a minute or two. It makes the folder `Games/modded-evolve` in your home folder, with the client in it.
5. Open `Play Modded Evolve.command` in that folder. The client can take a minute or two to show.
6. Use the client like normal. If you already have the game, choose its folder in the client; your Mac's files are on the `Z:` drive. The first time you press Play it checks all the game's files, which can take a few minutes.

Start the client with `Play Modded Evolve.command` every time. Started any other way, the files aren't loaded and the game closes during startup.

## Good to know

- **It's a new install,** so the client asks for a name. If you saved your private ID (client, friends panel, **Reveal / Copy / Save**), use **Recover Account** instead.
- **If Play does nothing** right after you chose your name, close the client and open it again.
- **The freeze fix is included.** `winefix.dylib` is loaded next to Wine when you start it, so MetalSharp's app isn't changed. If macOS blocks it, go to System Settings > Privacy & Security and allow it there.
- **The first few minutes can stutter** while shaders are being built.
- **Updating:** after a new version of this repo, close the client and run `./install-metalsharp.sh` again without the setup file. Do the same if you move MetalSharp's app.
- **Another place:** set `METALSHARP_APP` if the app isn't in Applications, and `EVOLVE_PREFIX` for a different folder than `Games/modded-evolve`.
- **If something goes wrong,** Wine's messages are in `play.log` in the same folder.

To uninstall, delete the `modded-evolve` folder and MetalSharp's app. If you let the client download the game into that folder, it's deleted too.
