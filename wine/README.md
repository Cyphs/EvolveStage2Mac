# Patched ntdll.so for CrossOver 26.3

`26.3.0.39832/ntdll.so` is CrossOver 26.3.0.39832's Intel-side `ntdll.so` (`lib/wine/x86_64-unix/ntdll.so`), rebuilt with four patches. `install-crossover-fix.sh` puts it into a copy of your CrossOver. Nothing else in CrossOver is changed.

What the patches fix: the freeze where the picture stops and the audio keeps going (seen mostly in the Practice Range), threads dying at `_sigtramp` while being suspended, and a deadlock in MSync. Details in [DEVNOTE.md](../DEVNOTE.md#for-wine-and-wrapper-developers).

## Source

Wine is under the LGPL 2.1 ([COPYING.LIB](COPYING.LIB)), and so are the files here and the patches. This file is built from:

1. CodeWeavers' source for CrossOver 26.3.0 (`crossover-sources-26.3.0.tar.gz` from https://www.codeweavers.com/crossover/source).
2. These patches from `patches/`, applied in this order with `patch -p1`:
   1. `0006-finewine-0014-sigtramp-retry-v2.patch`, unchanged from FineWine (https://github.com/stoicswe/FineWine/pull/206)
   2. `0002-ntdll-use-_longjmp-macos.patch`
   3. `0001-ntdll-redeliver-usr1-macos.patch`
   4. `0007-ntdll-msync-block-signals-shm-lock.patch` (new in v0.8)

Up to v0.5 the file was built with FineWine's first 0014 and `0004` (`0003` and `0004` in `patches/`) in place of `0006`. FineWine's updated 0014 covers the same faults and retries within 1 ms instead of 100 ms, which under heavy suspending could give up too early.

It was built with MacGameFix's `engine/build.sh`, at the last commit that still supported CrossOver 26.3 ([`23a2748`](https://github.com/MathiasKowoll/MacGameFix/tree/23a2748f1c26695a87d3f7c997b5c6adf030a6da/engine)), with the patches above in place of its own `wine-11.0` series and that series' `build.conf`.

SHA-256 of `26.3.0.39832/ntdll.so`:
`988a98126eff1506548951ecbb1166204956e032f8c0b6fd769b9ec67bc48275`

SHA-256 of CodeWeavers' original, which the install script checks for before it changes anything:
`ab32585d767ae631154235861a2e0e8ea61bd09267a2dd341a439e3e8ed071fc`

## Test Environment client: crypt32

`26.3.0.39832/test-client/` has `crypt32.dll` and `crypt32.so` for the Modded Evolve Test Environment client, whose Play button fails under CrossOver 26.3 while it makes its local certificate ([Troubleshooting](../Instructions/Troubleshooting.md#test-environment-client)). `install-crossover-fix.sh --test-client` puts them, with the `ntdll.so` above, into a copy named `CrossOver-EvolveTest.app`. `CrossOver-Evolve.app` doesn't get them.

They're built from the same CodeWeavers source with `patches/0005-crypt32-ncrypt-keys-pfx-export.patch` (what it changes is at the top of the patch), as `lib/wine/x86_64-windows/crypt32.dll` and `lib/wine/x86_64-unix/crypt32.so`. Tested with that client only: it makes and reloads its certificate and starts the game.

These two weren't built with MacGameFix's script but with Wine's own `configure` (`--host=x86_64-apple-darwin --enable-archs=x86_64 --without-gnutls`, other optional libraries off too) and llvm-mingw. `SONAME_LIBGNUTLS` was then set to `libgnutls.30.dylib` in `include/config.h`, with declarations for `gnutls/pkcs12.h` and `gnutls/crypto.h` on the include path (GnuTLS 3.8's own headers have them), so `crypt32.so` loads the GnuTLS that comes with CrossOver.

SHA-256:
- `test-client/crypt32.dll`: `33696430e14d8e7a72754d1749267b9415987a0d0bee1bf8cf8b8d35934b623f` (CodeWeavers' original: `c45a99a3ac159b51192c76ba693a5214767c84c84c623646e6aac9b29973db98`)
- `test-client/crypt32.so`: `35c3b5de947db68dfe12bc603d6341c86279b7ba04a3a1255e6f260fc107073f` (CodeWeavers' original: `6f13094d768fa0f751d26c8656fe9a20e53493ae6e6a4c6ca2024198726fc2db`)
