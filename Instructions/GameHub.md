# GameHub

Written for GameHub for Mac 0.8.613. GameHub has announced a full rebuild, so these steps may change.

One match was played in GameHub with these files, on a base M4 Mac mini. The steps as written were checked up to the game starting.

1. Put GameHub in **Applications** and open it. Signing in isn't needed.
2. Download this repo (Code, Download ZIP) and unzip it somewhere it can stay. GameHub runs the files from that folder.
3. **My Games**, **Add Game**, **Local Game**, and choose `bin/PlayEvolve.exe` from the unzipped folder.
4. Press **Play** once. A notice says the client isn't installed yet. Click OK.
5. On the game's page, click the three dots next to Play, then **Game Settings**, **Container**, **Install App**. Choose the Modded Evolve setup file, install, and close the client when it opens.
6. **Install App** again, and choose `bin/GameHubSetup.bat`.
7. Press **Play**.

The log files from [Troubleshooting](Troubleshooting.md) appear in the `bin` folder instead of `C:\drshim`.

Leave **Compat**, **Compatibility layer** on `wine-proton_11.0`. The game closes during startup on the arm64 one.

The game runs here as described. Only the optional freeze fix isn't included for GameHub yet, so it can still freeze ([Troubleshooting](Troubleshooting.md#game-freezes)).
