# Troubleshooting

## Checking it loaded

Log files appear in `C:\drshim`:

- `drwatch.log` gets `ModdedEvolveLauncher.exe pid=... inject=ok` when the client starts and `Evolve.exe pid=... inject=ok` when the game starts. No new line, or `inject=FAILED`, means it didn't load.
- `drshim.log` gets a `stats` line every 10 seconds with `hits` counting up once the menu is reached. It starts fresh each time the game starts; the run before is kept as `drshim.prev.log`.

If something goes wrong, those two files and `drgate.log` are what to attach to a report.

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

## Uninstalling

Delete the `drshim` folder on the C: drive and the launcher or start file you made. The original `robocopy.exe` is kept as `drshim\robocopy.wine-stub.exe` if you want to put it back in `windows\system32` first.
