# evolve-mac-drshim

Keeps **Modded Evolve (Stage 2)** running under **CrossOver on Apple Silicon Macs**.

Without it, three things go wrong on a Mac:

- The game reaches the main menu and closes itself about 15 seconds later (`[Error] Runaway thread` in `Game.log`).
- Once that is dealt with, the picture can freeze while the music keeps playing, most often when leaving a level or switching apps.
- The client's **Install update** button offers the same update again every time.

Unofficial and AI-assisted. I'm not on the Modded Evolve team. Nothing in the game or the mod is modified, patched or decrypted. Use at your own risk.

## Tested

CrossOver 26.3.0, Modded Evolve client 0.2.114, game Patch-1.3-Hotfix-11, signed in online, solo modes, borderless window, DXMT. Frame rates are the game's own 30-second averages with the game in front.

| Mac | Resolution | Frame rate |
| --- | --- | --- |
| M4 Mac mini, macOS 27.0 | 1920x1080 | 51 to 65 fps |
| M4 Mac mini, macOS 27.0 | 2560x1440 | 50 to 61 fps in one run, 36 to 41 in an earlier one |
| M5 MacBook Pro, macOS 27.0.1 | 1920x1200 | 55 fps (one short session) |

- Longest session: 20 minutes. A full 10-minute match played to the end averaged 49.7 fps across both resolutions.
- The game drops to about 30 fps whenever it is not the front window. That is the game, not this.
- Online matches against other players are not tested.

## Install

1. Set up Modded Evolve in a CrossOver bottle the normal way.
2. Download this repo (green **Code** button, **Download ZIP**) and unzip it.
3. Open Terminal in the unzipped folder and run, with your bottle's name:

   ```sh
   ./install.sh "Your Bottle Name"
   ```

   It copies the files from `bin/` to `C:\drshim` in the bottle and replaces the bottle's `robocopy.exe` (see below).
4. In CrossOver, select the bottle, click **Run Command**, enter `C:\drshim\PlayEvolve.bat`, tick **Save command as a launcher**, and run it.
5. The Modded Evolve client opens. Use it like normal.

Start the game from that launcher every time. If the client is started any other way the files aren't loaded and the game closes at the menu again.

If CrossOver or your bottles are somewhere unusual, set `CROSSOVER_APP` or `CX_BOTTLE_PATH` before running `install.sh`.

To uninstall: delete the `drshim` folder and the launcher, and copy `drshim\robocopy.wine-stub.exe` back over `windows\system32\robocopy.exe` first if you want the bottle exactly as it was.

## CrossOver settings

| Setting | Value |
| --- | --- |
| Bottle type | Windows 10 64-bit |
| Graphics | DXMT |
| MSync | On |
| DLSS | Off |
| High Resolution Mode | Off |

Graphics backends, on the M4 Mac mini with the game in front:

| Backend | 1920x1080 | 2560x1440 |
| --- | --- | --- |
| DXMT | 51 to 65 fps | 50 to 61 fps |
| D3DMetal | 48 to 59 fps | 37 to 56 fps, mostly 38 to 43 |
| DXVK | not measured in a level; about 60 fps at the menu | |

The D3DMetal runs had extra logging switched on, which costs some speed, so the two are closer than the table suggests. Nothing beat DXMT. The menu shutdown and the freeze happen on every backend, so the backend is not part of the fix.

## Controllers

Out of the box a PlayStation controller is ignored by the game, because CrossOver passes Sony controllers through in their own format and the game only listens for Xbox-style ones. To have CrossOver present it as an Xbox-style controller, run this once with your bottle's name, then quit everything in the bottle and start again:

```sh
"/Applications/CrossOver.app/Contents/SharedSupport/CrossOver/bin/wine" --bottle "Your Bottle Name" --cx-app reg.exe add 'HKLM\System\CurrentControlSet\Services\winebus' /v DisableHidraw /t REG_DWORD /d 1 /f
```

Tested with a DualSense over USB: menus and gameplay work. Button prompts show Xbox labels (Cross is A, Circle is B, Square is X, Triangle is Y). Bluetooth and other controllers are not tested. To undo it, run the same command with `delete` in place of `add` and without `/t REG_DWORD /d 1`.

## The files

| File | Purpose |
| --- | --- |
| `drshim.dll` | Loaded into the game. Stops the shutdown at the menu. |
| `drgate.dll` | Loaded into the client. Stops the freeze. |
| `drwatch.exe` | Loads the two DLLs when the client and the game start. |
| `PlayEvolve.bat` | Starts `drwatch.exe` and then the client. |
| `robocopy.exe` | Lets the client's **Install update** finish. |
| `drtest2.exe`, `drtest3.exe`, `tstress.exe`, `nxtest.exe` | Tests, not needed to play. |

## Checking it loaded

Log files appear in `C:\drshim`:

- `drwatch.log` gets `ModdedEvolveLauncher.exe pid=... inject=ok` when the client starts and `Evolve.exe pid=... inject=ok` when the game starts.
- `drshim.log` (started fresh each time the game starts; the run before is kept as `drshim.prev.log`) gets a `SetContext ... Dr7=155` line when the menu is reached, then a `stats` line every 10 seconds with `hits` counting up. The end of that line, `from-client: suspends=N parked=M`, counts the pauses that used to cause the freeze.
- `drgate.log` gets `drgate attached`.

No new line in `drwatch.log`, or `inject=FAILED`, means it didn't load.

## Limits

- The freeze has not come back in the sessions since `drgate.dll` was added (six, on two Macs), where before it showed up in roughly every second or third session. That is encouraging, not proof.
- One crash is unexplained. Twice the game has crashed two seconds into a tutorial level (`c0000005 @ Evolve.exe+0x2eb700`, in a worker thread). The same levels load fine most of the time, including straight after the crash, and I could not make it happen on purpose. I don't know whether this project, the game or the mod is responsible.
- Exclusive fullscreen with app switching is not retested. An early version went to a black screen that way; borderless window is what was used for everything above.
- 2560x1440 on a base M4 is borderline; 1080p is the comfortable setting there.
- Only relevant to Wine on Rosetta. Windows doesn't need it, and Linux has working debug registers.
- macOS 28 and later: this depends on Rosetta 2, which is what CrossOver uses to run the game on Apple Silicon today. Apple has said Rosetta will be cut back after macOS 27, with a subset kept for older Intel games. If CrossOver keeps using Rosetta, this is still needed. If it moves to a different translator, this may stop being needed or may need changes. Untested either way.

## Technical background

**The shutdown.** About 8 seconds after the main menu loads, `Evolve.exe` sets four hardware execute breakpoints on its own main thread (x86 debug registers DR0 to DR3) and expects a single-step exception every time one of those addresses runs, roughly 240 times a second. Rosetta 2 has no debug registers. Wine reports the call as successful but nothing ever fires. The game waits 7.5 seconds on a worker thread that never finishes, logs `Runaway thread`, and shuts down normally.

`drshim.dll` emulates the breakpoints inside the game process:

- It hooks `NtSetContextThread`, `NtGetContextThread`, `NtContinue` and `KiUserExceptionDispatcher` in `ntdll`, so debug registers can be set and read back like on Windows.
- Pages holding an enabled breakpoint are made readable but not executable. Reads are free; execution faults into the shim.
- A fault exactly at a breakpoint address is handed to the game as the single-step exception a real breakpoint would raise.
- Other code on those four pages is run from a private copy, a basic block at a time, so it doesn't fault on every instruction. The copies are thrown away when the game rewrites or re-protects those pages, which it does at every level load.

No code bytes change, which matters because the game checksums that code. About 6,000 to 7,500 faults a second remain, each time the game jumps into one of those pages.

**The freeze.** The client has a stall recorder: whenever a frame takes too long it suspends the game's main thread, records where it is, and resumes it (the `DIAG_STALL` lines in its log). Wine suspends a thread by sending it a signal. If that signal arrives at the instant the thread is taking one of the faults above, Wine sees a fault inside its own signal handling and aborts the thread (`err:virtual:virtual_setup_exception nested exception on signal stack`). The game carries on with no main thread: frozen picture, music still playing. In testing that happened about once per 250 to 300 suspends, and the recorder fires in bursts when a level loads or ends and when switching apps.

`drgate.dll` hooks `NtSuspendThread` in the client. Before the client suspends the game's main thread, it asks that thread, through a small shared memory section, to wait at a safe point. `drshim.dll` does the same for suspends that come from inside the game. The stall recorder keeps working.

**The update loop.** The client applies its own updates with `robocopy`. CrossOver's `robocopy.exe` is a stub that copies nothing, so the update never lands and is offered again. `robocopy.exe` here is a small working replacement (recursive copy with retries, which is all the update script uses), and `install.sh` sets the bottle to prefer it.

The write-up for the Modded Evolve developers is in [DEVNOTE.md](DEVNOTE.md).

## Building and tests

```sh
brew install mingw-w64
./build.sh
```

```
drtest2.exe C:\drshim\out.txt                       0 breakpoint hits under Rosetta
drtest2.exe C:\drshim\out.txt C:\drshim\drshim.dll  1 hit, same as Windows
drtest3.exe C:\drshim\out.txt C:\drshim\drshim.dll  breakpoints across calls, rewritten code and re-protected pages: PASS
tstress.exe <thread id> <seconds> 5                 suspends that thread about 150 times a second from outside
tstress.exe <thread id> <seconds> 5 C:\drshim\drgate.dll   the same, with the gate
```

With the game at the menu, `tstress` against its main thread (the `tid` in the `SetContext` line of `drshim.log`) kills that thread within a few hundred to a thousand suspends without `drgate.dll`, and not at all with it.

## License

MIT, see [LICENSE](LICENSE).
