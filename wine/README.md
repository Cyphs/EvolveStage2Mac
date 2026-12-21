# Patched ntdll.so for CrossOver 26.3

`26.3.0.39832/ntdll.so` is CrossOver 26.3.0.39832's Intel-side `ntdll.so` (`lib/wine/x86_64-unix/ntdll.so`), rebuilt with four patches. `install-crossover-fix.sh` puts it into a copy of your CrossOver. Nothing else in CrossOver is changed.

What the patches fix: the freeze where the picture stops and the audio keeps going (seen mostly in the Practice Range) and threads dying at `_sigtramp` while being suspended. Details in [DEVNOTE.md](../DEVNOTE.md#for-wine-and-wrapper-developers).

## Source

Wine is under the LGPL 2.1. This file is built from:

1. CodeWeavers' source for CrossOver 26.3.0 (`crossover-sources-26.3.0.tar.gz` from https://www.codeweavers.com/crossover/source).
2. These patches from `patches/`, applied in this order with `patch -p1`:
   1. `0003-finewine-0014-sigtramp-retry.patch`, unchanged from FineWine (https://github.com/stoicswe/FineWine/pull/177)
   2. `0004-ntdll-sigtramp-retry-any-fault.patch`
   3. `0002-ntdll-use-_longjmp-macos.patch`
   4. `0001-ntdll-redeliver-usr1-macos.patch`

It was built with MacGameFix's `engine/build.sh` (https://github.com/MathiasKowoll/MacGameFix), which builds CrossOver's Wine modules from that source.

SHA-256 of `26.3.0.39832/ntdll.so`:
`de5bbf7e74c8eb285752dc96108169c471320d82ebdfe802b05e90a4f6ee87bb`

SHA-256 of CodeWeavers' original, which the install script checks for before it changes anything:
`ab32585d767ae631154235861a2e0e8ea61bd09267a2dd341a439e3e8ed071fc`
