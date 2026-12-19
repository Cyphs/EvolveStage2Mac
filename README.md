# evolve-mac-drshim

Keeps **Modded Evolve (Stage 2)** running under **CrossOver on Apple Silicon Macs**.

On a Mac the game gets to the main menu and then closes itself about 15 seconds later (`[Error] Runaway thread` in `Game.log`). With these three files loaded it stays open.

Unofficial and AI-assisted. I'm not on the Modded Evolve team. Nothing in the game or the mod is modified, patched or decrypted. Use at your own risk.

Tested on an M4 Mac mini, macOS 27.0, CrossOver 26.3.0, Modded Evolve client 0.2.113, game Patch-1.3-Hotfix-11.

| | |
| --- | --- |
| Main menu, local test mode | Stays up, about 60 fps, runs of 3 to 4.5 minutes |
| Online: menu | One session got in and stayed up 95 seconds until it was closed from outside (not a crash) |
| Online: lobbies, matches, long sessions | Not tested yet |

## Install

1. Set up Modded Evolve in a CrossOver bottle the normal way.
2. Download this repo (green **Code** button, **Download ZIP**) and unzip it.
3. In CrossOver, right-click the bottle and pick **Open C: Drive**. Make a folder there called `drshim` and copy these three files from `bin/` into it:
   - `drshim.dll`
   - `drwatch.exe`
   - `PlayEvolve.bat`
4. In CrossOver, select the bottle, click **Run Command**, enter `C:\drshim\PlayEvolve.bat`, tick **Save command as a launcher**, and run it.
5. The Modded Evolve client opens. Use it like normal.

Start the game from that launcher every time. If the client is started any other way the files aren't loaded and the game closes at the menu again.

To uninstall, delete the `drshim` folder and the launcher.

## CrossOver settings

| Setting | Value |
| --- | --- |
| Bottle type | Windows 10 64-bit |
| Graphics | DXMT |
| MSync | On |
| DLSS | Off |
| High Resolution Mode | Off |

The menu shutdown happens on every graphics setting, so this isn't part of the fix. With the shim loaded, at the menu:

- DXMT: about 60 fps
- DXVK: about 60 fps
- D3DMetal: about 24 fps in two sessions, but both were logged as minimised, so treat that number as unreliable

Nothing beat DXMT, so that's the one to use.

## Checking it loaded

Two log files appear next to the three files:

- `drwatch.log` gets a line like `Evolve.exe pid=1312 inject=ok` each time the game starts.
- `drshim.log` gets a `SetContext ... Dr7=155` line when the menu is reached, then a `stats` line every 10 seconds with `hits` counting up.

No new line in `drwatch.log`, or `inject=FAILED`, means it didn't load.

## Limits

- Lobbies, matches and long sessions are untested.
- The main thread takes around 18,000 extra exceptions a second. The menu held 60 fps; heavier scenes are unknown.
- A few times a session a step doesn't finish within 200 ms and gets recovered (`WATCHDOG` in `drshim.log`). A breakpoint can be missed in that window. Cause unknown.
- Only relevant to Wine on Rosetta. Windows doesn't need it, and Linux has working debug registers.
- macOS 28 and later: this depends on Rosetta 2, which is what CrossOver uses to run the game on Apple Silicon today. Apple has said Rosetta will be cut back after macOS 27, with a subset kept for older Intel games. If CrossOver keeps using Rosetta, this is still needed. If it moves to a different translator, this may stop being needed or may need changes. Untested either way.

## Technical background

About 8 seconds after the main menu loads, `Evolve.exe` sets four hardware execute breakpoints on its own main thread (x86 debug registers DR0 to DR3) and expects a single-step exception every time one of those addresses runs, roughly 240 times a second.

Rosetta 2 has no debug registers. Wine reports the call as successful but nothing ever fires. The game waits 7.5 seconds on a worker thread that never finishes, logs `Runaway thread`, and shuts down normally.

`drshim.dll` emulates the breakpoints inside the game process:

- It hooks `NtSetContextThread`, `NtGetContextThread`, `NtContinue` and `KiUserExceptionDispatcher` in `ntdll`, so debug registers can be set and read back like on Windows.
- Pages holding an enabled breakpoint are made readable but not executable. Reads are free; execution faults into the shim.
- A fault exactly at a breakpoint address is handed to the game as the single-step exception a real breakpoint would raise.
- Any other instruction on those pages is run under the trap flag and the page is protected again.

No code bytes change, which matters because the game checksums that code.

`drwatch.exe` waits for `Evolve.exe` to start and loads `drshim.dll` into it. `PlayEvolve.bat` starts `drwatch.exe` and then the client.

The write-up for the Modded Evolve developers is in [DEVNOTE.md](DEVNOTE.md).

## Building

```sh
brew install mingw-w64
./build.sh
```

`bin/drshim-diag.dll` is the same thing with extra logging. `bin/drtest2.exe` tests debug registers on its own:

```
drtest2.exe C:\drshim\out.txt                       0 breakpoint hits under Rosetta
drtest2.exe C:\drshim\out.txt C:\drshim\drshim.dll  1 hit, same as Windows
```

## License

MIT, see [LICENSE](LICENSE).
