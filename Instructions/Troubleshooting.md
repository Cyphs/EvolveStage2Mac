# Troubleshooting

**First, [get the newest files](../README.md#update) and start the game the way your setup's page says.** That already fixes most of these.

| What you see | |
| --- | --- |
| The picture stops, the music keeps playing | [Game freezes](#game-freezes) |
| The game closes about half a minute after starting | [The fix didn't load](#the-fix-didnt-load) |
| It closes in a match, or after changing the resolution | [Game still crashes](#game-still-crashes) |
| It closes after turning on FSR | [FSR](#game-closes-after-turning-on-fsr) |
| Play does nothing | [First run](#play-does-nothing-on-the-first-run) |
| Stuck on "Checking your account" | [Here](#stuck-on-checking-your-account) |
| Half-second stutters every few minutes | [Stutters](#short-stutters-every-few-minutes) |
| The game is slow all the time | Turn off Low Power Mode on your Mac, then see [Settings](CrossOver.md#settings) |
| macOS warns about `winefix.dylib` | [Here](#macos-blocks-winefixdylib) |
| "Unsupported video card detected" | [Here](#unsupported-video-card-detected) |
| The game ignores your PlayStation controller | [Controllers](#playstation-controllers) |
| You want to remove everything | [Uninstalling](#uninstalling) |

## Game freezes

If the picture stops while the music keeps playing (most often in the Practice Range), that's a bug in Wine on macOS, not in these files. On CrossOver 26.3, the [freeze fix](CrossOver.md#freeze-fix) makes a patched copy of CrossOver that stops it in the sessions tested so far. If you made that copy before v0.8 (December 21, 2026), run `./install/install-crossover-fix.sh` again for the current build. The [MetalSharp Wine](MetalSharp.md) and [Sikarugir](Sikarugir.md) setups include the fix, and [Heroic](Heroic.md#freeze-fix-optional) and [Wine set up by hand](Wine.md) can load it. The game runs on GameHub without it; the fix just isn't included there yet ([details](../DEVNOTE.md#the-wine-freeze)).

## Game closes after turning on FSR

Client 0.2.124 added DLSS, FSR and frame generation. In CrossOver with DXMT, turning on FSR closed the game. The [newest files](../README.md#update) stop that. FSR still doesn't work, it just does nothing. DLSS and frame generation haven't been tried, so leave all three off.

Without the new file, the game remembers the choice but still gets to the main menu. From there, go to the options, then the graphics settings, turn the upscaler off and apply, before loading a level. [What goes wrong](../DEVNOTE.md#fsr-closes-the-game).

## Stuck on "Checking your account"

This started with client 0.2.124 and is fixed in the current `drshim.dll`. [Get the new version](../README.md#update), start the client again and wait about 15 seconds in the main menu before pressing Play. [What goes wrong](../DEVNOTE.md#the-menu-stays-at-checking-your-account).

## Game closes after changing the resolution or window mode

Also fixed in the current `drshim.dll`, so [get the new version](../README.md#update). It could happen at other times too. [What goes wrong](../DEVNOTE.md#writeprocessmemory-makes-the-page-unreadable-for-a-moment).

## Game closes shortly after a level starts

Seen with client 0.2.133: the game closed about half a minute after the monster tutorial began loading, every time. The current `drshim.dll` stops that, so [get the new version](../README.md#update). [What goes wrong](../DEVNOTE.md#the-game-closes-half-a-minute-into-a-level).

## Game still crashes

1. [Get the newest files](../README.md#update), then start the game once. The first line of `drshim.log` ([where it is](#checking-it-loaded)) should say `drshim v20` or higher. An older number means the update didn't reach the game.
2. Close the game, the client and the wrapper app completely, and start again. Leave DLSS, FSR and frame generation off.
3. If it crashes again, [gather the logs](#checking-it-loaded) before starting the game again, because `drshim.log` only keeps the last two runs.
4. [Report it](../README.md#something-wrong) with the zip, the time it happened and what you were doing, for example "changed to windowed mode in the monster tutorial". Say if it happens every time.

The client may send its own crash ticket when the game closes. You don't need to do anything with it.

## Short stutters every few minutes

The game can stop for about half a second every few minutes once it has been open for a while. With files older than v20 it usually comes sooner. [Get the newest files](../README.md#update), then start the game once. The first line of `drshim.log` ([where it is](#checking-it-loaded)) should say `drshim v20` or higher.

With v19 it could come back after about 42 minutes of mixed play. v20 had none in 80 minutes in CrossOver and none in 80 minutes on MetalSharp Wine, but both were played by a script, so it may not prevent it every time. If it happens, restart the game, which clears it. Please [report it](../README.md#something-wrong) with the logs, how long you had been playing, and roughly when it stuttered. A single short stop at the end of a match is something else and was also there with v19.

[What causes it](../DEVNOTE.md#short-stutters-every-few-minutes).

## "Unsupported video card detected"

If the box says `vendor id = 0x0000`, Wine has lost track of your screen. Close the game, the client and the wrapper app completely, then start again. Seen in Sikarugir with two screens, after changing the resolution.

## Play does nothing on the first run

The first time, the client can ask for your name twice. After that, Play may do nothing, and the client doesn't say why. Close the client and start it again the way your setup's page says, then press Play. This can happen with any setup.

## macOS blocks winefix.dylib

This happens if you downloaded the repo with a browser. The file is the freeze fix, and it isn't signed with an Apple developer account. Wine then doesn't start ("wine quit unexpectedly"), or the install script says this Wine can't load the fix.

There can be several messages. Click **Done** on each one about `winefix.dylib` first, because the file stays blocked while one is open, and **Ignore** on "wine quit unexpectedly". Then run the Terminal command from your setup's page, which downloads the files again in a way macOS doesn't block. Allowing the file under System Settings › Privacy & Security only counts for that copy, so macOS asks again after the next browser download.

## The fix didn't load

A message shows up when the files couldn't do their job. Without them the game usually closes by itself about half a minute after it starts.

- **"The Mac fix could not be loaded."** Click **OK**, close the game and the client and start again the way your setup's page says. If it comes back, run the Terminal command from that page again. On GameHub, [download the files again](../README.md#update).
- **"The Mac fix doesn't work with this version of Wine."** You're probably on a native ARM Wine, which isn't supported yet. Use the version your setup's page names. For CrossOver that's 26.3.

Older copies of these files don't show these messages. [Check the logs](#checking-it-loaded) instead.

## Checking it loaded

Log files appear in `C:\drshim` (in GameHub, in the `bin` folder):

- `drwatch.log` gets `ModdedEvolveLauncher.exe pid=... inject=ok` when the client starts and `Evolve.exe pid=... inject=ok` when the game starts. It tries three times. No new line, or only `inject=FAILED`, means it didn't load. `inject=SLOW` means it was still loading after 15 seconds; `drshim.log` shows whether it got there.
- `drshim.log` gets a `stats` line every 10 seconds with `hits` counting up once the menu is reached. It starts fresh each time the game starts; the run before is kept as `drshim.prev.log`.

On MetalSharp Wine, `play.log` in the `modded-evolve` folder gets `winefix: loaded` lines when the freeze fix is in. Wine started from Terminal prints them there.

If something goes wrong, close the game and the client, and let the script gather the logs. In the `EvolveStage2Mac-main` folder in Terminal, type `./tools/collect-logs.sh` and a space, drag in your wrapper app (or the bottle or prefix folder), and press Return. It puts an `evolve-logs` zip on your Desktop, with player names, IDs, internet addresses and your Mac's name replaced. It sends nothing. Have a look through the zip before you share it, in case it missed something. In GameHub, attach `drwatch.log`, `drshim.log` and `drgate.log` yourself.

[Where to report, and what to include](../README.md#something-wrong); please don't send tickets or logs to the Modded Evolve team.

## PlayStation controllers

The game ignores a PlayStation controller out of the box. To have Wine present it as an Xbox-style controller, set `DisableHidraw` to `1` (a DWORD) under `HKLM\System\CurrentControlSet\Services\winebus`, then quit everything in the bottle or prefix and start again. Tested with a DualSense over USB in CrossOver; button prompts show Xbox labels.

CrossOver, with your bottle's name:

```sh
"/Applications/CrossOver.app/Contents/SharedSupport/CrossOver/bin/wine" --bottle "Your Bottle Name" --cx-app reg.exe add 'HKLM\System\CurrentControlSet\Services\winebus' /v DisableHidraw /t REG_DWORD /d 1 /f
```

Any other setup, with its prefix and `wine`:

```sh
WINEPREFIX="/path/to/prefix" wine reg add 'HKLM\System\CurrentControlSet\Services\winebus' /v DisableHidraw /t REG_DWORD /d 1 /f
```

## Test Environment client

The Modded Evolve Test Environment client (0.1.x) does things the normal client doesn't, and under CrossOver 26.3 two of them stop its Play button. If a normal release ever does the same, these fixes apply there too. Tested once, in CrossOver 26.3.0.39832, with the test client in its own bottle and the shim installed with `install-crossover.sh`.

- **Play fails with `CryptographicException`** (in the client's log: `CryptographicException: Success`, from `LocalCertificateAuthority`). Wine's `crypt32` can't do what .NET needs to make and save the client's local certificate. Run `./install/install-crossover-fix.sh --test-client`: it makes `CrossOver-EvolveTest.app`, a copy of CrossOver with the freeze fix and a patched `crypt32` (what's in it: [wine/README.md](../wine/README.md)). Use that copy for the test client.
- **Play fails after installing the Visual C++ 2012 runtime** (in the log: `too_old` and `RUNTIME_2012_INSTALL_FAILED`). The runtime is there, but Wine answers the version check with its own copies of `msvcr110` and `msvcp110`, which have no version. Tell the bottle to use the installed ones, then press Play again:

  ```sh
  W="/Applications/CrossOver-EvolveTest.app/Contents/SharedSupport/CrossOver/bin/wine"
  "$W" --bottle "Your Bottle Name" --cx-app reg.exe add 'HKCU\Software\Wine\DllOverrides' /v msvcr110 /t REG_SZ /d native,builtin /f
  "$W" --bottle "Your Bottle Name" --cx-app reg.exe add 'HKCU\Software\Wine\DllOverrides' /v msvcp110 /t REG_SZ /d native,builtin /f
  ```

- **The game quits after about 30 seconds.** The test client was started without the shim. Start it with `C:\drshim\PlayEvolveTest.bat` instead of `PlayEvolve.bat` (same as the normal one, but it opens the test client).

## Uninstalling

For MetalSharp Wine, see [its page](MetalSharp.md). In GameHub, remove the game there and delete the folder you downloaded. Anywhere else, delete the `drshim` folder on the C: drive and the launcher or start file you made. The original `robocopy.exe` is kept as `drshim\robocopy.wine-stub.exe` if you want to put it back in `windows\system32` first.
