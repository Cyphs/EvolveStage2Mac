# Sikarugir

[Sikarugir](https://github.com/Sikarugir-App/Sikarugir) is free and wraps a Windows program in a Mac app. The freeze fix is included.

1. Install Sikarugir Creator as its README describes.
2. In Sikarugir Creator, download the template and the engine `WS12WineSikarugir11.0_2`, then click **Create**.
3. Open the new wrapper app, click **Install Software**, then **Choose Setup Executable**, and pick the Modded Evolve setup file.
4. When the setup is done, close the client and click **OK** on the wrapper's "Choose Executable" question.
5. Open Terminal, paste this and press Return:

   ```sh
   cd ~ && curl -L https://github.com/Cyphs/EvolveStage2Mac/archive/refs/heads/main.tar.gz | tar xz && ./EvolveStage2Mac-main/install.sh
   ```

   It finds your wrapper and asks before it changes anything. It can take a minute or so, and says "Freeze fix added" when that part is in.
6. Open the wrapper app to play, every time. If it doesn't open again right after you close the client, give it a moment.

If your wrapper isn't found, [name it yourself](#naming-the-wrapper-yourself).

## Coming from CrossOver

This copies the client, the game and your account out of your CrossOver bottle. It works even if CrossOver itself no longer starts.

1. Do steps 1 and 2 above and leave the wrapper empty.
2. Download these files in Terminal:

   ```sh
   cd ~ && curl -L https://github.com/Cyphs/EvolveStage2Mac/archive/refs/heads/main.tar.gz | tar xz && cd EvolveStage2Mac-main
   ```

3. In the same window, run this with your own wrapper and bottle name. You can drag the wrapper in from Finder in place of the quoted path.

   ```sh
   ./install/install-sikarugir.sh "/path/to/Your Wrapper.app" --from-crossover "Your Bottle Name"
   ```

4. Play by opening `Play Modded Evolve.command`, which appears next to the wrapper. Opening the wrapper app itself will ask you to recover the account.

If you saved your private ID (client, friends panel, **Reveal / Copy / Save**), you can skip all this: do a new install and use **Recover Account**.

## Naming the wrapper yourself

In the `EvolveStage2Mac-main` folder (`cd ~/EvolveStage2Mac-main`), type `./install/install-sikarugir.sh` and a space, and don't press Return yet. Drag the wrapper app from Finder onto the Terminal window. That fills in its location, so the line looks something like this, with your own folder and app name:

```sh
./install/install-sikarugir.sh /Users/yourname/Applications/Sikarugir/Evolve.app
```

Then press Return. If you type the location yourself, put a `\` before each space in it, like `Modded\ Evolve.app`.

## Tested

On the base M4 Mac mini (macOS 27.3, default settings) the hunter tutorial runs at about 60 fps at 1080p, capped at 60, on medium or low settings. A 55-minute session against the AI ran without a freeze. Online play and Sikarugir's own [DXVK](https://github.com/Sikarugir-App/dxvk) haven't been tried. macOS warns that these wrappers will stop opening in macOS 28.
