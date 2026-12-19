# Note for the Modded Evolve developers

Stage 2 closes itself at the main menu under CrossOver on Apple Silicon. This is the cause and a working fix you could fold into your hook layer. Related crash ticket from the same machine: TICKET-24WGCV.

## Cause

Environment: CrossOver 26.3.0, macOS 27.0, M4, client 0.2.113, Patch-1.3-Hotfix-11.

1. About 8 s after the main menu loads, the main thread of `Evolve.exe` calls `SetThreadContext` on itself with
   `Dr0=0x141a082fc Dr1=0x14187ae7c Dr2=0x1410f0f58 Dr3=0x1416935ac Dr7=0x155` (four execute breakpoints).
   Call chain: `Evolve.exe+0x10f0076 <- +0x10f0aee <- +0x6048`.
2. Wine logs `Setting debug registers is not supported under Rosetta, faking success`. The registers read back as 0 and never fire.
3. The main thread waits 7.5 s on a worker thread (start thunk `Evolve.exe+0x250050`, body `+0x16e0f9d`), logs `[Error] Runaway thread`, and runs a normal engine shutdown. `QUIT_FAST_EXIT` only shortens that shutdown; it is not the cause.

On a working system those four addresses are hit about 240 times per second at the menu (4 per frame), and each hit must arrive as `EXCEPTION_SINGLE_STEP` with the matching `Dr6` bit.

Ruled out: graphics backend, MSync, CPU topology, Low Power Mode, the mod's own `SetThreadContext` users, the quick exit, and the Linux-client DLL overrides.

## Fix: emulate the breakpoints in-process

`src/drshim.c` (about 300 lines, MIT) does this as an injected DLL. Since your hook DLL is already in the process, the same logic could live there and switch on only when needed.

Detection: set a debug register on a scratch thread and read it back. If it reads 0, hardware breakpoints are unavailable. (Or check for `wine_get_version` in `ntdll` plus a translated process.)

Mechanism:

- Hook `NtSetContextThread` / `NtGetContextThread` to keep a per-thread shadow of DR0-3, DR6, DR7 and return it on reads.
- Hook `NtContinue` so debug registers carried in a `CONTEXT` are tracked too.
- Hook `KiUserExceptionDispatcher` to see exceptions before any handler.
- Mark every page containing an enabled execute breakpoint `PAGE_READONLY`.
- On an execute fault on such a page:
  - thread owns a breakpoint at exactly `Rip`: rewrite the record to `EXCEPTION_SINGLE_STEP`, set `Dr6`, fill the DR fields, and let it dispatch normally. Honour the resume flag so the instruction can run after the handler returns.
  - otherwise: restore the page protection, set the trap flag, continue; on the resulting single-step, protect the page again. A thread that is the only breakpoint owner can keep stepping until it leaves the breakpoint pages.

## Things that went wrong on the way (so you can skip them)

- **Do not patch the code** (int3 at the addresses). The code around the breakpoints checksums itself and the game jumps to garbage within seconds.
- **Do not use `PAGE_NOACCESS`.** The worker thread (`+0x16e0f9d -> +0x3bdc18a`) regularly reads all four breakpoint pages, about 15,500 reads per pass. With `PAGE_READONLY` those reads are free. Wine on Rosetta does enforce no-execute on read-only pages.
- **Never suspend a thread that is in the middle of a trap-flag step.** A suspend signal arriving in that window makes Wine abort the thread (`err:virtual:virtual_setup_exception nested exception on signal stack`). The process keeps running with a dead main thread, which looks like a freeze.
- **One-shot `PAGE_GUARD` is not enough.** It misses hits; the game later clears the registers and still ends in `Runaway thread`.
- If a step is abandoned by a timeout, a later fault can arrive with the trap flag still set by the shim. Do not mistake it for the game's own trap flag, or a stray single-step reaches the game unhandled (exit code `0x80000004`).

## What is verified and what is not

Verified: with the shim, `--stage2-smoke ... host --keep` reaches the menu and stays there for runs of 3 to 4.5 minutes at about 60 fps, around 18,000 emulation exceptions per second on the main thread, no `Runaway thread`.

Not verified: online play, lobbies, loading a match, long sessions. A few `WATCHDOG` recoveries per run (a step whose trap did not arrive within 200 ms) have an unknown cause.

A lighter option, if you control it: if the code that sets these breakpoints can be told to use a different mechanism when debug registers are unavailable, none of this emulation is needed.
