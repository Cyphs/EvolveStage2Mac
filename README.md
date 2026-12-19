# evolve-mac-drshim

A small compatibility shim that lets **Modded Evolve (Stage 2)** stay running under **CrossOver on Apple Silicon Macs**.

Without it, the game reaches the main menu and then shuts itself down about 15 seconds later (`[Error] Runaway thread` in `Game.log`). With it, the game stays at the menu at a normal frame rate.

> This is an unofficial community workaround. It was built with AI assistance by someone who is not on the Modded Evolve team. It does not modify, patch or decrypt any game or mod file. Use it at your own risk.

## Status

| What | Result |
| --- | --- |
| Main menu, local test mode (`--stage2-smoke`) | Works. Several runs of 3 to 4.5 minutes at about 60 fps |
| Online play, lobbies, matches, long sessions | Not verified yet |

Tested on: M4 Mac mini, macOS 27.0, CrossOver 26.3.0, Modded Evolve client 0.2.113, game Patch-1.3-Hotfix-11.

## Quick start

1. Install Modded Evolve in a CrossOver bottle as usual (see the bottle settings below).
2. Download this repository (green **Code** button, then **Download ZIP**) and unzip it.
3. Copy the three files from `bin/` into a new folder on the bottle's C: drive, for example `C:\drshim`:
   - `drshim.dll`
   - `drwatch.exe`
   - `PlayEvolve.bat`

   In CrossOver, right-click the bottle and choose **Open C: Drive** to get there in Finder.
4. In CrossOver, select the bottle, choose **Run Command**, and run `C:\drshim\PlayEvolve.bat`.
   Tick **Save command as a launcher** if you want an icon for next time.
5. The Modded Evolve client opens. Use it exactly as you normally would.

Always start the game through `PlayEvolve.bat` (or make sure `drwatch.exe` is already running). If you start the client some other way, the shim is not loaded and the game will close at the menu as before.

To remove it, delete the folder. Nothing else is changed.

## CrossOver bottle settings

These are the settings the working setup uses:

| Setting | Value |
| --- | --- |
| Bottle type | Windows 10 64-bit |
| MSync | On |
| Graphics backend | DXMT |
| ESync, DXVK, D3DMetal | Off / not used |
| Library overrides | None needed |

The failure itself does not depend on the graphics backend or MSync, but this is the combination that was tested.

## How to tell it is working

- `drwatch.log` (next to `drwatch.exe`) gets a line like `Evolve.exe pid=1312 inject=ok` each time the game starts.
- `drshim.log` (next to `drshim.dll`) gets a `SetContext ... Dr7=155` line when the game reaches the menu, then a `stats` line every 10 seconds with `hits` going up.
- The game does not close itself at the menu.

If `drwatch.log` says `inject=FAILED`, or there is no new line, the shim was not loaded.

## What the problem is

About 8 seconds after the main menu loads, `Evolve.exe` sets four hardware execute breakpoints on its own main thread (x86 debug registers DR0 to DR3) and expects to receive a single-step exception each time one of those addresses runs. That happens about 240 times a second.

Apple's Rosetta 2 does not support x86 debug registers. Wine reports success for the call but the breakpoints never fire. The game then waits 7.5 seconds for a worker thread that never finishes, logs `Runaway thread`, and performs a normal shutdown.

## How the shim works

`drshim.dll` emulates those breakpoints inside the game process:

- It hooks `NtSetContextThread`, `NtGetContextThread`, `NtContinue` and `KiUserExceptionDispatcher` in `ntdll`, so the game can set and read back debug registers as on Windows.
- Each page that holds an enabled breakpoint is made readable but not executable. Reading the page costs nothing. Executing on it faults into the shim.
- If the faulting thread is exactly at a breakpoint address, the fault is delivered to the game as the single-step exception a real breakpoint would have produced.
- Otherwise the instruction is run under the CPU trap flag and the page is protected again.

No code bytes are changed, which matters because the game checksums that code.

`drwatch.exe` only waits for `Evolve.exe` to start and loads `drshim.dll` into it.

## Known limits

- Only the main menu in local test mode has been verified so far.
- The main thread takes roughly 18,000 extra exceptions per second while breakpoints are active. Frame rate held at 60 fps at the menu; heavier scenes are untested.
- A few times per session a single-step does not complete within 200 ms and the shim recovers (`WATCHDOG` in `drshim.log`). A breakpoint can be missed during that window. The cause is not known.
- This is specific to Wine on Rosetta. It is not needed on Windows, and Linux has working debug registers.

## Building from source

```sh
brew install mingw-w64
./build.sh
```

`bin/drshim-diag.dll` is the same shim with extra logging (step histogram, main-thread stack samples).

`bin/drtest2.exe` checks debug-register behaviour on its own. Run it in the bottle with an output file, and optionally the shim:

```
drtest2.exe C:\drshim\out.txt                       (no shim: 0 breakpoint hits under Rosetta)
drtest2.exe C:\drshim\out.txt C:\drshim\drshim.dll  (with shim: 1 hit, same as Windows)
```

## For the Modded Evolve developers

See [DEVNOTE.md](DEVNOTE.md) for the technical write-up and what a built-in fix could look like.

## License

MIT. See [LICENSE](LICENSE).
