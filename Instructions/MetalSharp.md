# MetalSharp Wine

[MetalSharp Wine](https://github.com/metalsharp/MetalSharp-Wine) is free, and the freeze fix is included.

1. Download the **x86_64** zip from its [latest release](https://github.com/metalsharp/MetalSharp-Wine/releases/latest), unzip it and put the app in **Applications**. The arm64 one isn't supported yet. It needs Rosetta (`softwareupdate --install-rosetta`).
2. Download the Modded Evolve setup file.
3. Open Terminal, paste this and press Return:

   ```sh
   cd ~ && curl -L https://github.com/Cyphs/EvolveStage2Mac/archive/refs/heads/main.tar.gz | tar xz && ./EvolveStage2Mac-main/install.sh
   ```

   It asks for the setup file: say yes to the one it found in Downloads, or drag yours in. Wait until it says "Done", which can take a minute or two.
4. In your home folder, open `Games/modded-evolve` and double-click `Play Modded Evolve.command`. Start it this way every time. The client can take a minute or two to show.

If you already have the game, choose its folder in the client. Your Mac's files are on the `Z:` drive. The first Play after that takes longer because the client checks the whole game.

If Play does nothing after you pick your name, close the client and open it again ([why](Troubleshooting.md#play-does-nothing-on-the-first-run)).

## Updating and removing

- **These files:** run the same command again.
- **MetalSharp Wine:** close the client and the game and replace the app in **Applications**. Your setup stays.
- **Removing it:** delete the `modded-evolve` folder. That also deletes the game if the client downloaded it there.

## Tested

On a base M4 Mac mini, 18.0.1 was played signed in for 47 minutes, with the tutorials, the Practice Range and a hunt against the AI, and ran for 80 minutes played by a script with v20 of these files. 17.0 and 18.0 were tested for shorter. Online play hasn't been tried. MetalSharp has had the same freeze fix itself since 18.0, so there ours is only a backup.
