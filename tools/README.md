# tools

`innoextract.exe` unpacks the Modded Evolve setup without running it. `install-prefix.sh` runs it inside Wine when you give it the setup file.

It is [innoextract](https://github.com/dscharrer/innoextract) built for Windows from [pull request 210](https://github.com/dscharrer/innoextract/pull/210) (commit `376a13e`, which adds Inno Setup 6.5 to 7.0.2), with `innoextract-fix.patch` on top. Without the patch it never finishes on a setup that has no per-file hashes. Licence: `innoextract-LICENSE.txt`.

Built with mingw-w64 and linked statically against Boost 1.92, zlib 1.3.1, bzip2 1.0.8 and liblzma 5.8.5.
