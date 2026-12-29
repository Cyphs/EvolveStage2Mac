# Sikarugir

If you'd prefer a free alternative to CrossOver, [Sikarugir](https://github.com/Sikarugir-App/Sikarugir) wraps a Windows program in a Mac app, and the same files work in it. On the base M4 Mac mini (macOS 27.3, engine `WS12WineSikarugir11.0_2`, default settings) the hunter tutorial runs at about 60 fps at 1080p, capped at 60, on medium or low settings. The install script also adds the freeze fix ([Troubleshooting](Troubleshooting.md#game-freezes)). With it, the freeze test passes on this engine, and a 55-minute session against AI ran without a freeze. Online play is not tried yet. macOS warns that these wrappers will stop opening in macOS 28.

1. Install Sikarugir Creator as its README describes.
2. In Sikarugir Creator, download the template and the engine `WS12WineSikarugir11.0_2`, then click **Create**.
3. Open Terminal and download this repo. Run the commands below in the same window:

   ```sh
   curl -L https://github.com/Cyphs/EvolveStage2Mac/archive/refs/heads/main.tar.gz | tar xz
   cd EvolveStage2Mac-main
   ```

**New install:** open the new wrapper, click **Install Software**, then **Choose Setup Executable**, and pick the Modded Evolve setup file. When the setup is done, close the client and click **OK** on the wrapper's "Choose Executable" question. Then, in the Terminal window:

1. Type `./install/install-sikarugir.sh` and a space. Don't press Return yet.
2. Drag the wrapper app from Finder onto the Terminal window. That fills in its location, so the line looks something like this, with your own folder and app name:

   ```sh
   ./install/install-sikarugir.sh /Users/yourname/Applications/Sikarugir/Evolve.app
   ```

3. Press Return. It can take a minute or so, and says "Freeze fix added" when that part is in.

If you type the location yourself, put a `\` before each space in it, like `Modded\ Evolve.app`.

Open the wrapper app to play. If the wrapper doesn't open again right after you close the client, give it a moment.

**Coming from CrossOver:** leave the wrapper empty and run this. You can drag the wrapper in here too, in place of the quoted path:

```sh
./install/install-sikarugir.sh "/path/to/Your Wrapper.app" --from-crossover "Your Bottle Name"
```

This copies the client, the game and your account out of the bottle, and it works even if CrossOver itself no longer starts. Play by opening `Play Modded Evolve.command`, which the script puts next to the wrapper. Opening the wrapper app directly will ask you to recover the account.

If you saved your private ID (client, friends panel, **Reveal / Copy / Save**), you can skip the copy: do a new install and use **Recover Account**.

Not tried yet: Sikarugir's own [DXVK](https://github.com/Sikarugir-App/dxvk) in place of the default DXMT.
