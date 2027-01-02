# Developer notes

What goes wrong with Modded Evolve Stage 2 under Wine on Apple Silicon Macs, what was found, and what would fix it. Grouped by who can act on it:

- [For the Modded Evolve developers](#for-the-modded-evolve-developers): three problems your side could fix, and the tickets sent from the test machine.
- [For Wine and wrapper developers](#for-wine-and-wrapper-developers): three bugs in Wine on macOS, with patches, and how other Wine builds behave.
- [For anyone digging into this themselves](#for-anyone-digging-into-this-themselves): how it was tested, and what to watch out for.

Environment: CrossOver 26.3.0 (Wine on Rosetta 2), macOS 27.0 to 27.3, M4 and M5, client 0.2.113 to 0.3.3, Patch-1.3-Hotfix-11 to Patch 1.4.1 Hotfix 10.

## For the Modded Evolve developers

Three things stop Stage 2 from being playable under CrossOver on Apple Silicon. Each has a cause that was reproduced and a workaround in this repo; each would be simpler to deal with on your side. The freeze where the picture stops and the audio keeps going, seen mostly in the Practice Range, is a fourth problem, but it's in Wine, not in your code (last part of this section).

### Tickets sent from the test machine

- TICKET-24WGCV (`80000004 @ Evolve.exe+0x3b9c000`): caused by an experimental build of the shim that let one of its own single-step exceptions reach the game. Not yours. Sorry for the noise.
- TICKET-XNV5Y7 and TICKET-TQ9M4E (`exit-code 1`): a frozen game closed by hand while your client was still open. Ignore.
- TICKET-3FEWE8 (`exit-code -2147483391`, i.e. 0x80000101 raised from native code on the main thread two seconds after joining the Practice Range): happened once and still unexplained. Wine's message was not recorded, and it isn't the kind of error the next ones gave.
- TICKET-A3S8DD (`c0000005 @ Evolve.exe+0xe07800`): seven minutes into the Practice Range, as the game lost focus. Same cause as the next four; it read `0x1428d70c0`.
- TICKET-5HFKG3, TICKET-RNT6E5 (both `c0000005 @ Evolve.exe+0x2eb700`), TICKET-GAQZX6 and TICKET-ZANFJF (both `c0000005 @ Evolve.exe+0x26d...`): not yours. A read of the game's own `.data` failed on the page at `0x1428d7000`, because Wine makes a page unreadable for a moment while something writes to it ([explained below](#writeprocessmemory-makes-the-page-unreadable-for-a-moment)). The dumps show reads of `0x1428d707c` at `Evolve.exe+0x2eb787`, `0x1428d7018` at `+0x26d782` and `0x1428d701c` at `+0x26d54e`. Worked around in the shim since v16.
- TICKET-QYQ5RX (`exit-code 1`): closed by hand while testing. Ignore.

### 1. The game closes itself during startup

1. During startup, before the main menu is shown, the main thread of `Evolve.exe` calls `SetThreadContext` on itself with
   `Dr0=0x141a082fc Dr1=0x14187ae7c Dr2=0x1410f0f58 Dr3=0x1416935ac Dr7=0x155` (four execute breakpoints).
   Call chain: `Evolve.exe+0x10f0076 <- +0x10f0aee <- +0x6048`.
2. Wine logs `Setting debug registers is not supported under Rosetta, faking success`. The registers read back as 0 and never fire.
3. The main thread waits 7.5 s on a worker thread (start thunk `Evolve.exe+0x250050`, body `+0x16e0f9d`), logs `[Error] Runaway thread`, and runs a normal engine shutdown. `QUIT_FAST_EXIT` only shortens that shutdown; it is not the cause.

On a working system those four addresses are hit about 240 times per second at the menu (4 per frame), and each hit must arrive as `EXCEPTION_SINGLE_STEP` with the matching `Dr6` bit.

Ruled out: graphics backend, MSync, CPU topology, Low Power Mode, the mod's own `SetThreadContext` users, the quick exit, and the Linux-client DLL overrides.

**If you control the code that sets these breakpoints:** letting it use another mechanism when debug registers are unavailable removes the need for everything below. Detection: set a debug register on a scratch thread and read it back; 0 means unavailable.

**Otherwise, emulation** (`src/drshim.c`, MIT). Since your hook DLL is already in the process, the same logic could live there.

- Hook `NtSetContextThread` / `NtGetContextThread` / `NtContinue` to keep a per-thread shadow of DR0-3, DR6, DR7.
- Hook `KiUserExceptionDispatcher` to see exceptions before any handler.
- Mark every page containing an enabled execute breakpoint `PAGE_READONLY`. Wine on Rosetta enforces no-execute on such pages; a fault costs about 25 µs.
- Execute fault exactly at a breakpoint the thread owns: rewrite the record to `EXCEPTION_SINGLE_STEP`, set `Dr6`, fill the DR fields, dispatch normally. Honour the resume flag.
- Any other execute fault on those pages: run the code from a private copy, one basic block at a time, ending each block before a breakpoint address. Single-stepping it with the trap flag instead also works but costs 22,000 traps a second and holds gameplay to about 30 fps; with block copies it is 6,000 to 7,500 a second and 50 to 60 fps at 1080p on a base M4.

Things that went wrong on the way:

- **Do not patch the code** (int3 at the addresses). The code around the breakpoints checksums itself and the game jumps to garbage within seconds.
- **Do not use `PAGE_NOACCESS`.** The worker thread (`+0x16e0f9d -> +0x3bdc18a`) regularly reads all four breakpoint pages, about 15,500 reads per pass.
- **One-shot `PAGE_GUARD` is not enough.** It misses hits; the game later clears the registers and still ends in `Runaway thread`.
- **The game rewrites code on a breakpoint page at every level load** (8 bytes at `Evolve.exe+0x16937f5`, written from `0x1442772ed` / `0x143b9c3c3`). Copied blocks must be dropped when those pages are written or re-protected, or stale code runs.
- The four pages are small islands the surrounding code jumps into for a single call or jump (`ff 90 a8 07 00 00; 90; e9 ..`, `48 87 2c 24 c3`, `ff 64 24 f8`). Calls made from a copied block need a return address that leads back into the copy, and the real one must be put back before an exception or a stack walk sees it.

### 2. The main thread dies when the client suspends it

Your `GameStallRecorder` suspends the game's main thread from the client process to record where it is (`DIAG_STALL` lines). Under Wine a suspend is delivered to the thread as a signal. If it lands while that thread is taking one of the execute faults from part 1, Wine reports `err:virtual:virtual_setup_exception nested exception on signal stack` (fault address `_sigtramp`) and aborts the thread. The process stays up with no main thread, exit code 0, nothing in `Game.log`.

- Reproduced on demand: suspending the main thread about 150 times a second from another process kills it after roughly 250 to 1,200 suspends. `src/tstress.c` does this.
- In a normal session the recorder suspended the main thread 176 times in under seven minutes, in bursts of up to 65 a minute around level loads, level exits and focus changes. The suspend counts in Wine's server log match the `DIAG_STALL` counts minute for minute.
- `MODDED_EVOLVE_OVERLAY=0` does not stop the recorder.
- From reading the shim's code, not seen in a log: a `DIAG_STALL` sample can show an address outside `Evolve.exe`. The main thread may be running the shim's copy of the game's code at that moment.

This only exists because of the emulation in part 1, so it is not your bug. Two ways it could go away on your side: skip the stall recorder's thread sampling when the game runs under Wine on macOS (your `diagnostics-switches.json` looks like the place), or fix part 1 so there are no faults to collide with.

The workaround here: `drgate.dll`, loaded into the client, hooks `NtSuspendThread`; before the main thread is suspended it is asked, through a shared section, to wait at a safe point in ordinary code. The recorder keeps working. `NtFlushProcessWriteBuffers` and in-process suspends are covered the same way by `drshim.dll`.

### 3. "Install update" loops

`apply-update.cmd` copies the staged update with `robocopy "%ME_SRC%" "%ME_DST%" /E /R:5 /W:1 /NFL /NDL /NJH /NJS`. In Wine `robocopy.exe` is a stub that copies nothing and returns 16, still so in Wine's current source on 2026-12-22 ([bug 43653](https://bugs.winehq.org/show_bug.cgi?id=43653)). `xcopy` and `copy` work. The client restarts on the old version, logs `SELF_UPDATE_APPLY_FAILED code=16`, and offers the update again; with `required=True` the player cannot get past it.

A fallback to `xcopy /E /Y` or a copy done by the client itself when `robocopy` fails would fix it for every Wine user. The workaround here is a small real `robocopy.exe` placed in the bottle (`src/robocopy.c`). It knows `/E`, `/S`, `/MIR` (without deleting anything), `/R` and `/W`. Options that would change which files are copied, like `/XF` or `/XD`, end with 16 and copy nothing, so a changed command shows up as a failed update and not as half of one.

### FSR closes the game

Client 0.2.124 (2026-12-24) added DLSS, FSR and frame generation. With CrossOver 26.3 and its own DXMT, turning on FSR closed the game two times out of two. The game exits with code 3 when FSR is applied, and the hook log ends with `by=exit-process from=msvcrt.dll,d3d11.dll,s2upscale.dll`.

- `s2txaa_open` in `s2upscale.dll` calls `CreateDeviceContextState`, then `SwapDeviceContextState`. In CrossOver's DXMT the first succeeds and the second isn't implemented and ends the process: `d3d11_context_impl.cpp:SwapDeviceContextState is not implemented.` A small program that calls `s2txaa_open` with a stand-in for TXAA exits with code 3 the same way.
- On D3DMetal `CreateDeviceContextState` returns `E_NOTIMPL`, so `s2txaa_open` returns -102 and nothing crashes. In the game on D3DMetal, FSR was turned on in the main menu and the Practice Range ran for about a minute and a half without a crash, with FSR not running (one session).
- The workaround here: since v13, `drshim.dll` makes DXMT's `CreateDeviceContextState` return `E_NOTIMPL` too, by replacing its entry in DXMT's device table in memory. It does this when `s2upscale.dll` loads, which in the runs checked was when FSR was turned on, and only if DXMT lacks the second call. `DRSHIM_NOFSRGUARD=1` turns it off.
- In the game, FSR was turned on in the main menu in two sessions without a crash. In the second, the Practice Range ran for about two minutes with it left on, with two restarts. The client logged `TXAA not opened: ... (no context state); DLSS and FSR cannot run on this PC`.
- In the small program, the current build stopped the crash on CrossOver's DXMT every time, also with other threads loading DLLs, and with `drshim.dll` loaded after `s2upscale.dll`. It left D3DMetal, CrossOver's DXVK and DXMT 0.81 alone. On MetalSharp Wine the program hung with and without the shim, and on GameHub's Wine it didn't start, so those two are untested, and it wasn't run on Sikarugir. The DXMT files of all three do contain the call, so the shim should leave them alone.
- This only stops the crash. The FSR code also uses a Direct3D 12 device and fences that look shared with Direct3D 11. In the same test bottles, `D3D12CreateDevice` failed on DXMT's adapter (`E_NOINTERFACE`), and D3DMetal can't share a Direct3D 11 fence (`E_NOTIMPL`).
- DXMT 0.81 implements `SwapDeviceContextState`. With 0.81 in a copy of CrossOver 26.3, FSR could be turned on in the main menu without the game closing, and the Practice Range loaded after that (one run). FSR hasn't been seen drawing there: it needs Anti-Aliasing set to TXAA, which it wasn't, and `D3D12CreateDevice` still fails the same way on 0.81. CrossOver's DXVK passes the small program too, but the game hasn't been run on it since FSR was added. This repo doesn't supply a newer DXMT, since it would only stop the crash.
- The setting is `up.mode` (2 is FSR, 0 is off). The client saves it through its online service, and no local copy was found.

### The menu stays at "Checking your account"

Since client 0.2.124 (2026-12-24), the main menu can stay at "Checking your account. Try again in a moment." and Play does nothing. The client log then says `settings: no mailbox confirmed in 120 s (0 candidate(s) watched)`.

- To find the place in the game's memory where it leaves the account data, `legacy_stage_helper` asks `K32QueryWorkingSetEx` which pages are in memory and skips the others. On macOS, CrossOver's and Sikarugir's Wine answer that none are, without an error: they read `/proc/self/pagemap`, which only exists on Linux. In a small test, 0 of 256 pages just written were reported as present. MetalSharp Wine reports all 256.
- An account that already has everything unlocked can still play, so it's easy to miss. The failed search was in the logs of such an account in CrossOver too.
- The workaround: since v14, `drshim.dll` checks at start-up whether Wine reports a page it has just written as absent. If so, it makes that one question fail, and the helper reads the memory directly instead. In Sikarugir (two Macs) and CrossOver the search then succeeded within 12 seconds. `DRSHIM_NOWSFIX=1` turns it off.
- Pressing Play in the first seconds in the menu can still show the message once.

### The game closes half a minute into a level

After the client went from 0.2.125 to 0.2.133 (2026-12-27), the game closed 27 to 30 seconds after the monster tutorial began loading, two times out of two, with `c000001d @ 0x1446e41a7`.

- That address is in memory just behind `Evolve.exe`, which is empty in the main menu. During a level it holds what looks like a rewritten copy of the game's drawing functions, and the instruction there is `0F 1F F8`, a long NOP in its register form.
- PC processors run that as a NOP. Rosetta raises an illegal instruction fault for `0F 1F C0` to `0F 1F FF`, in a plain macOS program too. It accepts the memory form (`0F 1F 00` and similar), which is the one compilers use.
- Where the code comes from is a guess: both times the game closed in the same second that `legacy_stage_helper` logged `per second: clock changed, sound changed; ...`. The bytes aren't in the client's DLLs, so it would be put together while the game runs.
- The workaround: since v17, `drshim.dll` goes on after such an instruction. In memory that belongs to no file it also switches the instruction to the memory form (one byte, same length), so it fails only once. `Evolve.exe` and the DLLs aren't written to. `DRSHIM_NONOPFIX=1` turns it off.
- With the workaround the shim logged two such instructions, at `0x1446e41a7` and `0x1446e41f3`, and the game ran for 28 minutes with five tutorial loads. That was a test build with other changes. v17 itself skipped the same two, 28 seconds after the tutorial began loading, and the game stayed open until it was closed normally 11 minutes later (one session, in Sikarugir). v16 wasn't tried in a level with this client.

### The client can ask for the name twice

On a new setup the client can show the name prompt twice. When the second one is saved after the first has gone through, the log says `NAME_CHANGED_AFTER_REFUSAL - restart required`, and Play does nothing until the client is restarted. The client doesn't tell the player that.

- It isn't limited to one setup. The logs we kept show it on MetalSharp Wine with client 0.2.120 and 0.2.124: the name was saved twice in all three first runs, and two of them ended with that line. The one first run logged in CrossOver, with 0.2.113, asked once.
- The cause isn't known. The client asks at startup (`NAME_REQUIRED`), and the relay turns the player away for having no name in the same second (`RELAY_PASS outcome=name-refused`), so each might open a prompt. But the CrossOver run logged both lines too and asked once.
- It happens inside the client, so the repo only documents the restart.

### The Wine freeze

Sessions that loaded the Practice Range kept freezing, on restarts, Esc and alt-tab: the picture stops, the audio keeps going. It's a bug in Wine on macOS, explained under [For Wine and wrapper developers](#the-freeze-longjmp-on-macos-unblocks-signals-in-every-thread), and it also happens under Sikarugir. Nothing in the cause is specific to the range; my guess is that the range just sets it off most often, so it could show up elsewhere. Tutorials and solo modes haven't frozen since `drgate` was added, though that's a few hours of play, not proof.

- Your client's suspends aren't the trigger: it froze with them blocked.
- Snapshots of a frozen game need care: some seconds after `FREEZE_DETECTED` your client suspends the game's threads to capture them, and they then show up stopped in Wine's SIGUSR1 handler too.
- What sets it off is a fault inside one of Wine's guarded system calls, about 1,800 a second in one traced range session, almost all from one thread. I don't know which code makes those calls; it could be the game, your hook DLL in the game, or my DLLs. A guess: reads of the process's own memory through `ReadProcessMemory` at unmapped addresses.
- The fix changes CrossOver's own `ntdll.so`, so it can't ship as a mod file. FineWine includes it ([#208](https://github.com/stoicswe/FineWine/pull/208)); MacGameFix won't ship it for 26.3 ([#430](https://github.com/MathiasKowoll/MacGameFix/issues/430)).

### Short stutters every few minutes

Pauses of about half a second, a few minutes apart, once the game has been open for a while. They come when Rosetta clears its memory for translated code. With v19 of `drshim.dll` a mixed session played by hand outgrew the area after 42 minutes. In v20 less stays behind, and it levelled off in scripted tests of 50 and 80 minutes in CrossOver, and stayed within the area for 80 minutes on MetalSharp Wine. It hasn't been played by hand yet.

What happens, as far as tests from the outside can show:

- Rosetta keeps about 1.2 KB for each piece of code that has ever run, and a clear doesn't remove it. A small native macOS program that runs 300,000 small functions once shows the same, without Wine.
- While Rosetta's area for this is 512 MB, a clear causes no pause you'd notice. As more stays behind, the clears come closer together, until the area grows. With v17 the pauses were about 0.4 s at 1 GB and 0.95 s at 1.5 GB.
- Two things fill the area faster: every execute fault on a non-executable page, which is how `drshim.dll` does its breakpoints, and writing to a 4 KB page with code that has already run.
- What's kept for a page goes away when the page is made writable. Setting the same protection again does it too, if the page was already writable.
- They show up in `Game.log` as `long frame detected, lastFrameTime=`. The `worst=` value in the `S2PERF` lines misses them.

What the shim does:

- Since v19 a thread walks through all code in the game's process, 16 KB at a time, and sets its protection again so that Rosetta lets go of what it kept. Nothing is written to the code, and it stays executable. One round takes about 80 seconds, then it starts over. `DRSHIM_SWEEP=0` turns it off.
- Since v18 there are far fewer faults. The copied code keeps running through the ordinary code around a breakpoint's page. Fifteen more pages that lead back to the breakpoints' pages are run from copies too, and when a jump keeps ending in a fault, the code it came from is copied as well. The fifteen pages are fixed addresses, so that part and the learning are only on for the `Evolve.exe` build they were found in. Other builds get the rest.
- Since v20 copies are used again. The game changes the protection of a breakpoint's page twice per level load without changing the code, and v19 threw all copies away each time and made about 20,000 new ones. Now an old copy is taken back if the original bytes, the breakpoints and the closed pages are the same as when it was made.
- v20 also keeps its note of where a thread left the copies per thread, and returns from functions on closed pages go straight back into a copy. Together that leaves fewer faults.
- Since v19 a breakpoint reached from copied code is an `int3` in the copy instead of a fault, and after the game's handler for it the copy goes on directly.

Solo > Hunt vs AI on a Mac mini (M4), played by a script, one session each:

| | v17 | v18 | v18 | v19 | v19 |
|---|---|---|---|---|---|
| Wine | CrossOver | CrossOver | Sikarugir | CrossOver | Sikarugir |
| signed in | no | no | yes | no | yes |
| length | 40 min | 45 min | 55 min | 60 min | 66 min |
| Rosetta's area | 1 GB after 21 min, 1.5 GB after 35 | 512 MB | over 512 MB after 41 min | 512 MB | 512 MB |
| pauses over 0.3 s during play | 7 | 0 | 1 | 0 | 0 |

A test build close to v19 also ran for two hours in CrossOver without a pause. Without the walk, but with the rest of v19, the area reached 1 GB after 52 minutes there, and two pauses of about 0.35 s followed. In that run, what stays behind rose for about half an hour and then levelled off. Longer sessions haven't been tried. In Sikarugir there's also a stop of about 0.3 s at the end of each match, just before the ending scene, with v18 and v19 alike. That one isn't from these clears as far as I can tell.

v19 and v20 in the same scripted run on 2026-12-31: CrossOver, 50 minutes, 32 level loads of two monster tutorials and the hunter tutorial, a few seconds in each:

| | v19 | v20 |
|---|---|---|
| faults per 30 s, median | 20,800 | 17,300 |
| copies made | 660,000 | 34,000 |
| 16 KB blocks Rosetta holds for its notes | rising to 40,000-42,000 | level at 26,000-30,000 for the last 20 minutes |
| pauses over 0.3 s during play | 1 (0.33 s) | 0 |
| Rosetta's area | 512 MB | 512 MB |

An 80-minute run with v20 that was closer to real play (the same three tutorials, about three and a half minutes in each, and three hunts against the AI) had no pause over 0.3 s either. Rosetta's area stayed at 512 MB, and its notes at 20,000 to 27,000 blocks for the last 45 minutes.

On MetalSharp Wine 18.0.1, v20 ran for 80 minutes on 2027-01-01, offline and played by a script, with client 0.3.0: twelve tutorials and three hunts against the AI. Rosetta's area stayed at 512 MB, no frame during play took longer than 0.13 s, and the median was 59.9 fps. Its notes were at 22,000 to 27,000 blocks at the end. The session by hand that outgrew the area there was with v19 (below), so the two can't be compared directly.

Three other ideas made no difference in the game: releasing code in steps of 1 MB instead of 16 KB, walking through it five times as fast, and running an instruction that crosses into a closed page from a copy instead of stepping over it.

Two sessions with v19 were played by hand on 2026-12-30, both signed in, with tutorials and a hunt against the AI:

- Sikarugir, 39 minutes: 512 MB throughout.
- MetalSharp Wine 18.0.1, 47 minutes, also with the Practice Range: over 512 MB after 42 minutes, just as the hunt ended, and 1 GB about four minutes later. A short stutter was felt around the clear at 1 GB. `Game.log` has no long frame there.

In both, more stayed behind after each clear than in the scripted sessions, and there were more faults: a median of about 16,000 (Sikarugir) and 17,000 (MetalSharp Wine) per 30 seconds, against 12,000 in the scripted Sikarugir session. Two places in `Evolve.exe`, `+2a77e4` and `+10f0f5c`, had about 5,000 to 6,000 of them, against 1,000. My guess is that those faults and the larger variety of code in a mixed session both add to it. It isn't known whether MetalSharp Wine plays a part, since the Sikarugir session ended before 42 minutes.

A step of the walk normally takes about 0.03 ms. In about a third of the rounds one step took 50 to 160 ms, probably because it met a clear. The game isn't held up by the shim's own lock during that time.

Copied code is never removed while the game runs, because a thread could still return into it. When the list of copies is three quarters full, the learning stops and the faults go up again until the game is restarted. From how fast it filled in tests, that should take about 8 hours of play or about 70 level loads with v19. v20 fills it more slowly (1% after 32 level loads, against 31%).

Still open: when the game's main thread is suspended hundreds of times a second (`DRSHIM_STRESS`, in CrossOver without `winefix`), that thread can die, and the game freezes. With `FlushProcessWriteBuffers` called as often on top (`DRSHIM_STRESS2`) it happened in 3 of 3 runs with v17, 7 of 9 with v18 and 2 of 3 with v19. With `DRSHIM_STRESS` alone it was 1 of 2 with v18 and 1 of 3 with v19. In normal play there are only a few of these calls a minute.

### Performance notes

- On Hotfix-11 the game's own perf line reported about 9.5 ms per tick for the mod's Lua, nearly all of it `FreeCamTick`. Hotfix-12 fixed that: 0.27 ms per tick, and the monster tutorial went from 55 to 56 fps to sitting on the 60 fps cap I set in the video settings in most windows on a base M4 at 1080p.
- Graphics backends on a base M4, same level at 1920x1200, on Hotfix-11: DXMT 45 to 61 fps, D3DMetal 49 to 58, DXVK 34 to 44 with heavy stutter.

## For Wine and wrapper developers

### The freeze: longjmp on macOS unblocks signals in every thread

Test builds of CrossOver 26.3's own Wine (its published source plus logging), running the game in the Practice Range:

- Wine blocks the suspend signal (SIGUSR1) around every server call and around its own internal locks. In this game it arrives there anyway: dozens to a few hundred times per range session, mostly while a thread waits in `read()` for wineserver's reply.
- Wine's suspend handler then makes its own server call on the same connection. Snapshots of frozen games show threads stuck for good in that handler, interrupted in the middle of a server call. The ones I checked were taken before the Modded Evolve client's own capture (its `FREEZE_DETECTED` log line), which suspends threads too; the evidence is where they were interrupted, not that they're stopped. In some runs one of them held the fd-cache lock, and every other thread that needed it waited too. My reading of the snapshots, not caught directly: the two replies get mixed up, and the handler waits for a wake-up that never comes.
- The `wine client error: read: Bad address` lines seen in some freezes were in the same place, a thread reading a server reply. Why its reply pointer was 0 is still unknown.

Why the block doesn't hold:

- On macOS, `longjmp()` restores the signal mask with `sigprocmask()` ([libplatform `setjmp.s`](https://github.com/apple-oss-distributions/libplatform/blob/libplatform-375.120.2/src/setjmp/x86_64/setjmp.s#L106-L114)), and the macOS kernel applies that to every thread in the process, not just the caller ([xnu `set_procsigmask`](https://github.com/apple-oss-distributions/xnu/blob/xnu-12377.121.6/bsd/kern/kern_sig.c#L603-L616)).
- Wine uses `longjmp()` to recover when a system call it makes touches a bad address inside a guarded copy. Each time, every thread's mask is reset to the caller's, which normally has SIGUSR1 unblocked, including threads in the middle of a server call.
- Something in the game process goes through that path a lot: in one traced range session, 191,633 times in about 105 seconds, almost all from one thread. I don't know which code does it; it could be the game, the mod's hook DLL in the game, or my DLLs.
- A small test program ([`src/sigmask.c`](src/sigmask.c), native macOS) confirms the mechanism on macOS 27.3, under Rosetta and natively: when another thread calls `longjmp()` or `sigprocmask()`, a thread that has SIGUSR1 blocked receives it anyway. With `_longjmp()`, which leaves the mask alone, it doesn't.
- Others have met it: OpenJDK uses `_setjmp` and `_longjmp` on macOS for this reason ([imageioJPEG.c](https://github.com/openjdk/jdk/blob/master/src/java.desktop/share/native/libjavajpeg/imageioJPEG.c)), and Gnulib's developers describe the same kernel behaviour ([bug-gnulib, April 2026](https://go.mail-archive.com/bug-gnulib@gnu.org/msg52268.html)).
- So it's not Rosetta and not specific to this game. The freeze also happens under Sikarugir, and a Unity game under Sikarugir shows what looks like the same stuck chain ([Sikarugir #274](https://github.com/Sikarugir-App/Sikarugir/issues/274)).

It isn't only CrossOver: upstream Wine has the same `setjmp`-based `__TRY` (`include/wine/unixlib.h`) and the same `longjmp` in `handle_syscall_fault`, still so on 2026-12-22.

To reproduce it in the game: CrossOver 26.3 with MSync on, Modded Evolve with this repo's files, then restart the Practice Range level over and over, with Esc and alt-tab mixed in. It usually freezes within 2 to 6 restarts. `sample` the `wine` process within seconds of the freeze. `WINEDEBUG=+seh` (in CrossOver, `CX_DEBUGMSG=+seh`) shows the trigger as `handle_syscall_fault ... returning to handler` lines.

Two small changes to `ntdll.so`, against CrossOver 26.3:

- [patches/0002-ntdll-use-_longjmp-macos.patch](patches/0002-ntdll-use-_longjmp-macos.patch): one line each for x86_64 and arm64, `_longjmp` instead of `longjmp`. It removes the cause.
- [patches/0001-ntdll-redeliver-usr1-macos.patch](patches/0001-ntdll-redeliver-usr1-macos.patch), about 30 lines, written before the cause was known. Wine counts, per thread, where it has these signals blocked. If SIGUSR1 arrives there anyway, the handler blocks it again and sends it to the thread once more, so it's delivered as soon as Wine unblocks it. It treats the symptom, and guards against anything else that changes the mask.

Results on one Mac (M4, macOS 27.3, CrossOver 26.3.0.39832), MSync on, range restarts with Esc, alt-tab and unfocused stretches:

- Test builds without either change: seven range sessions froze, each within about 7 minutes of launch. One more, with heavy tracing on, didn't.
- 0001 (with the `_sigtramp` retry below): four sessions, no freeze. 26 minutes of hard play; well over 30 restarts; about 13 minutes with a DualSense over Bluetooth, controller working; one more on a build without logging.
- 0002 alone, on otherwise stock 26.3: one session of well over 30 restarts, no freeze.
- Both together, with the `_sigtramp` retry: one session of over 30 restarts, long unfocused stretches and the window moved to another monitor, no freeze.
- Both together, with FineWine's updated `_sigtramp` retry (the v0.6 build): one session of 38 restarts, no freeze.
- That's seven sessions on one machine, not proof. Every run had `drshim` loaded.

This replaces some earlier ideas. Rosetta isn't the cause, as I first guessed. MSync is unclear: the earlier runs I counted as MSync off probably weren't, because the bottle's `cxbottle.conf` sets `WINEMSYNC` to 1 and that overrides the environment variable.

For players on CrossOver 26.3.0.39832, `install-crossover-fix.sh` makes a copy of CrossOver with an `ntdll.so` built from these patches plus FineWine's `_sigtramp` retry and the MSync fix, both below ([wine/README.md](wine/README.md) has the source and build).

MacGameFix reproduced the cause but doesn't patch CrossOver 26.3 or `ntdll.so` in bottles ([MacGameFix #430](https://github.com/MathiasKowoll/MacGameFix/issues/430)). FineWine added the `_longjmp` change ([FineWine #208](https://github.com/stoicswe/FineWine/pull/208)) and ships it from [3.5.3](https://github.com/stoicswe/FineWine/releases/tag/3.5.3), which hasn't been tried here. CodeWeavers filed it as a bug with their developers on 2026-12-22.

### Threads die at _sigtramp while being suspended

A test program on unmodified CrossOver 26.3, with no game and no DLLs, makes threads die when they take execute faults while being suspended (`src/rtest.c`: 16 threads take execute faults that a vectored handler returns from, while another thread suspends them and reads their context). Wine prints `nested exception on signal stack` at `_sigtramp`. Those faults arrive while Wine is delivering the suspend signal (SIGBUS, trap 14). This one has only been seen under Rosetta. Retrying any fault at `_sigtramp` stops it. FineWine's first retry (0014) only covered invalid-instruction faults; its updated one covers any fault ([FineWine #206](https://github.com/stoicswe/FineWine/pull/206)), and that's the one in the build here (`patches/0006`; `0004` was this repo's earlier version). It's likely what killed the game's main thread in [part 2](#2-the-main-thread-dies-when-the-client-suspends-it) before `drgate` routed suspends to safe points.

MacGameFix's notes give the mechanism ([engine/README.md](https://github.com/MathiasKowoll/MacGameFix/blob/main/engine/README.md)): under Rosetta the fault's signal is delivered on top of the suspend signal's frame, with `_sigtramp`'s entry as its context. Their patches also cover SIGTRAP and SIGFPE arriving that way. The retry here covers SIGSEGV, SIGBUS and SIGILL.

### A deadlock in MSync

Found on 2026-12-21 while testing the freeze fix. It's a separate bug, in stock CrossOver 26.3 too. `get_shm_slow()` in `msync.c` takes a lock without blocking SIGUSR1. If a thread is suspended while it holds that lock, and the thread that suspended it calls `GetThreadContext`, that call ends up waiting for the same lock, so the suspended thread is never resumed. Only the first use of a page of MSync's object table goes through there, so it's rare.

[patches/0007-ntdll-msync-block-signals-shm-lock.patch](patches/0007-ntdll-msync-block-signals-shm-lock.patch) blocks the signals around the lock, as Wine does for its other locks. `src/mslock.c` shows the bug without the game:

| CrossOver 26.3.0.39832 | Result |
|---|---|
| stock | hangs (2 of 2) |
| with the freeze fix only | hangs (2 of 2); not without `GetThreadContext` or with MSync off (1 run each) |
| with 0007 as well | finishes (5 of 5) |

I haven't seen it freeze Evolve: none of the saved samples of a frozen game show this lock. With 0007 the game ran one offline session of 13 minutes and one of about 7 minutes with the normal client, both with range restarts and no freeze.

### WriteProcessMemory makes the page unreadable for a moment

When a program writes to its own data with `WriteProcessMemory`, most of the Wine builds tried here set the whole page to no access while they copy. A thread that reads the page in that moment gets an access violation. As far as I know, Windows doesn't do this (not tested).

Evolve writes this way to a page of its `.data` that other threads read, so now and then it closes with `c0000005` there. It was seen in CrossOver and Sikarugir, several times within seconds of changing the resolution or window mode, but also in the middle of a level. My guess is that it's only timing: the write and the read have to meet, and a display change shifts when things run.

`src/writetest.c` shows it without the game: one thread writes, three read, for 4 seconds.

| Wine | failed reads | with `drshim.dll` v16 |
|---|---|---|
| CrossOver 26.3, unmodified | 155,331 | 0 |
| CrossOver 26.3 with the `ntdll.so` from this repo | 151,453 | 0 |
| Sikarugir `WS12WineSikarugir11.0_2` | 131,380 | 0 |
| MetalSharp Wine 17.0, x86_64 | 150,181 | 0 |
| Wine Staging 11.23 (from Heroic) | 0 | 0 |

Wine Staging doesn't have the problem. Whether that comes from the newer Wine or from Staging's own patches isn't checked.

Since v16 the shim does two things. Small writes by the game to its own plain data are copied directly, so the page stays readable. If a read still fails on a closed page of `Evolve.exe`, the shim waits up to 200 ms for it to open and tries again; a real fault still reaches the game. That second part is what caught it in the game: `false fault: reading 1428d7018 at 14026d782, page was closed for a moment, trying again` in `drshim.log`, and the session went on for more than half an hour. On MetalSharp Wine it caught one in the monster tutorial, ten seconds after evolving and six minutes after the last pause menu, and the game went on. `DRSHIM_NOWRITEFIX=1` and `DRSHIM_NOFALSEFIX=1` turn them off. With only the second part on, the test program still loses reads, because it writes without a pause.

### Crashes still unexplained

- `c0000005` at `Evolve.exe+0xced720`, reading `0x57`: reported once, in Sikarugir, in the monster tutorial as the rock throw objective appeared. That address looks like a missing object, not a closed page, so v16 wouldn't stop it. The same step went fine in the other sessions so far.
- TICKET-3FEWE8, [above](#tickets-sent-from-the-test-machine).

### Debug registers under Rosetta

The game relies on four hardware execute breakpoints ([part 1](#1-the-game-closes-itself-during-startup)). Under Rosetta, CrossOver's Wine logs `Setting debug registers is not supported under Rosetta, faking success`: the registers read back as 0 and never fire. Wine on Rosetta does enforce no-execute on `PAGE_READONLY` pages, which is what `drshim.dll` builds its emulation on. Stock Wine and Wine Staging refuse the context instead (next part).

Two Wine builds emulate these breakpoints inside `ntdll.so`: MacGameFix's engine (patch 0017) and MetalSharp's x86_64 Wine (patch 0102). Both run the rest of a breakpoint's page one instruction at a time. Evolve still closed itself with each, and I haven't found out why. Since 18.0, MetalSharp's also fire when another thread set them, and the game still closes. In `drtest3.exe` they stop firing there once the code page has been written to or its protection has changed.

### Other Wine builds

Tried on 2026-12-20 with client 0.2.113 on macOS 27 under Rosetta, offline, up to the main menu.

- Wine 11.0 stable and Wine Staging 11.23 (Gcenx builds, also Heroic's Wine-Staging): the Modded Evolve setup crashes before its first window. With the client already in the prefix, the client and the game run with DXVK. DXMT cannot draw, because these builds do not export the `winemac.drv` functions it needs.
- These builds refuse `NtSetContextThread` and `NtContinue` when the context carries debug registers (`Setting debug registers is not supported under Rosetta`); CrossOver's Wine accepts and ignores them. So after the game's handler accepted an emulated breakpoint the thread could not resume, and the game exited with `0x80000004`. `drshim.dll` v11 asks once at start-up and, on a Wine that refuses, takes the flag off before Wine sees a context. Its log says which case it found.
- Wine-Crossover 23.7.1 (Wine 8.0.1, Heroic): the setup works; the client fails with a .NET `CryptographicException` and an access violation. A prefix installed with it runs under Wine Staging after `wineboot -u`.
- Game Porting Toolkit 3.0-3 (Wine 7.7, Heroic and Gcenx): the setup works; the client hangs at start-up with a stack overflow and no window.
- The setup is a 32-bit Inno Setup 6.7 program; on Wine 11 it stops with `Exception frame is not in stack limits` (Staging 11.6, 11.13 and 11.23, stable 11.0). `install-prefix.sh` can unpack it instead with `tools/innoextract.exe`; the result is the same files minus the uninstaller, and the client and game run from them.
- The client's window stays blank on Wine Staging 11.23, with DXVK and with wined3d (`GL_INVALID_FRAMEBUFFER_OPERATION` from `glClear`). With `renderer=no3d` and built-in `d3d11` and `d3d10core` set for `ModdedEvolveLauncher.exe` only, it draws. `install-prefix.sh` sets that; the game still uses DXVK. A client update (0.2.113 to 0.2.120) went through on a prefix set up this way.
- In Sikarugir with two screens, the game showed "Unsupported video card detected" with vendor and device `0x0000` on two starts, each after a session with resolution changes and with the client left open. Wine had lost the main screen, so the game found the graphics card but no display. Restarting the whole wrapper cleared it.
- Stock Wine reports a made-up old graphics card and CryEngine shows "Unsupported video card detected". `install-prefix.sh` sets `VideoPciVendorID` and `VideoPciDeviceID` under `HKCU\Software\Wine\Direct3D` to stop that.

### MetalSharp Wine

Tried on 2026-12-22 with MetalSharp Wine 17.0 (Wine 12.0-rc1), the x86_64 app, on the Mac mini.

- As released it has two of the bugs above: `fztest.exe` freezes within 2 seconds, and `rtest.c` changed to use four suspending threads loses 3 to 5 threads per run at `_sigtramp`. The second one also stopped the game once, about 3 minutes into the Practice Range. `mslock.exe` finished (one run).
- `metalsharp/winefix.dylib` (`src/winefix.c`) fixes both without changing the app. It is loaded with `DYLD_INSERT_LIBRARIES`, points `setjmp` and `longjmp` at `_setjmp` and `_longjmp`, and wraps Wine's fault handlers to retry at `_sigtramp`. With it `fztest.exe` passes and `rtest` lost no threads. In the game the retry hasn't been needed yet, so that half is only proven by the test.
- The same file loads into the Gcenx build of Wine Staging 11.23 (also Heroic's Wine-Staging), which is signed without the hardened runtime. `install-prefix.sh` copies it into the prefix and reports whether the Wine it was given loads it. Only the tests were run there (`fztest`, `drtest2`, `drtest3`), not the game.
- It also loads into Sikarugir's engine `WS12WineSikarugir11.0_2`. `install-sikarugir.sh` has the wrapper load it through Sikarugir's `CLI Custom Commands` setting. `fztest.exe` freezes within 2 seconds there without it and passes with it. Only the tests and the client were run with it, not the game.
- The game still needs `drshim.dll`: without it, it closed itself after 30 to 40 seconds with "Runaway thread".
- The x86_64 app draws Direct3D through OpenGL by default (`GRAPHICS_BACKEND=wine`), at about 39 fps in the range. With `dxmt` (Mullion, a DXMT fork) it was about 59, capped at 60.
- It gives a game as large as the screen a macOS Space of its own, so the game disappears when you switch apps. `NativeFullscreen=n` for `Evolve.exe` stops that.

Version 18.0, tried on 2026-12-30, offline, with client 0.2.136 and `drshim.dll` v19:

- MetalSharp fixed both freeze bugs after [#364](https://github.com/metalsharp/MetalSharp-Wine/issues/364) and [#365](https://github.com/metalsharp/MetalSharp-Wine/issues/365). Without `winefix.dylib`, `fztest.exe` passes (unmodified 17.0 froze after a second), `rtest` with four suspending threads lost no threads (16 on 17.0), and four matches against the AI, about 27 minutes played by a script, ran at about 58 fps without a freeze.
- The installer still adds `winefix.dylib`, because 17.0 needs it. With it, 18.0 was only started up to the title screen.
- Without `drshim.dll` the game still closed itself, after 29 seconds, with "Runaway thread".

Version 18.0.1, tried the same day in the same way: in the x86_64 app's Wine it only adds Direct3D 9 on Mullion and goes back to the scrolling from before 18.0. The same test programs pass without `winefix.dylib`. With the installer's files, one match of 12 minutes ran at about 59 fps without a freeze.

### Native ARM Wine

Rosetta is cut back after macOS 27: from macOS 28 it stays only for ["certain older, unmaintained games"](https://support.apple.com/en-us/102527), and Apple hasn't said whether Wine counts. Native ARM builds of Wine use FEX to translate the game instead. GameHub's gets close with a test version of the shim, offline only so far, but it can still freeze (below). The DLLs in `bin/` don't support ARM Wine: `drshim.dll` doesn't recognise their `ntdll`, logs `nothing installed` and does nothing.

Tried offline on an M4 Mac mini, macOS 27.3:

| Build | Without the shim | With a test version of the shim |
|---|---|---|
| FineWine 3.5.2 (Wine 12.0-rc1), 2026-12-21 | `Runaway thread` after about 55 s | reaches the menu and the Practice Range |
| GameHub 0.8.613, `wine-proton-arm64_11.0` with FEX-1106, 2026-12-20 and 21 | exits after about 50 s | playable offline in the Practice Range, with one .NET setting changed (below) |
| the same with Cross86 | the client crashes at start | breakpoint tests fail, so the game wasn't tried |

CrossOver's ARM preview hasn't been tried. CrossOver 27 is [planned for spring 2027](https://www.codeweavers.com/blog/jschmid/2026/12/31/thanks-well-take-it-from-here-crossover-27) and will run natively on Apple silicon, so the shim will probably need ARM support for it.

MetalSharp Wine's arm64 app reaches the menu without the shim. On 2026-12-30 that took about four minutes with 17.0 and a minute and a half with 18.0. With its default graphics (Mullion) the game crashes when a match starts, or a few seconds later, on both versions. With `GRAPHICS_BACKEND=dxvk` matches ran for the two minutes tried, at 25 to 30 fps, and loading one took 3 to 4 minutes on 18.0, against about 30 seconds on 17.0.

On FineWine:

- Debug registers are stored and read back but never fire (FEX has them turned off for ARM64EC, [FEX #6164](https://github.com/FEX-Emu/FEX/issues/6164)). No-execute pages and single-stepping work, so the same emulation does too. `drtest3` passes with the test version.
- The test version needed two changes. The `ntdll` system call stubs end in `cd 2e c3`, so byte 0x15 is `0xcd` instead of `0xeb`. And the x64 `KiUserExceptionDispatcher` is called like a function: at entry the context is at `rsp+8` and the exception record at `rsp+0xa28`. The second number probably differs between Wine versions, so measure it.
- Hooks placed on the x64 entry points in `ntdll` were enough, also for calls that go through `kernel32`.
- Speed: 60 fps in the menu, but mostly 5 to 20 fps in the Practice Range while shaders were compiling, and about 49 standing still afterwards (estimated from the breakpoint count). Too slow to play. One session ran 34 minutes with no error in the shim's log.
- `FEX_DISKCACHE=1` didn't help start-up: 45 to 46 s without it, 48 to 49 s with a filled cache.
- The [freeze](#the-freeze-longjmp-on-macos-unblocks-signals-in-every-thread) isn't limited to Rosetta. FineWine 3.5.2 freezes within 2 seconds in a test without the game (below). Its fix is in 3.5.3, which hasn't been tried here.

On GameHub's ARM Wine with FEX, the test version needed more:

- The exception record is at `rsp+0x1088`.
- `kernelbase` doesn't go through the x64 entry points in `ntdll`, so `SetThreadContext`, `GetThreadContext`, `SuspendThread` and `VirtualProtect` have to be hooked in `kernelbase` as well.
- `GetThreadContext` drops the debug register flag from `ContextFlags` (asked for `0x10001f`, got `0x10000b`; FineWine keeps it). The game appears to read the context, edit it and write it back, so its breakpoints were never set. Putting the flag back fixes that; `drtest2` and `drtest3` pass with it.
- The client's .NET stops with `Internal CLR error` or an access violation within two minutes (3 of 3 runs), also without `drgate` and with FEX tuning on Compatible. With `DOTNET_EnableWriteXorExecute=0` in its environment (FEX on Compatible) it didn't crash in three runs, the longest 18 minutes. My guess: .NET writes new code through a second mapping of the same memory, and FEX keeps running its old translation. FineWine doesn't need the setting.
- Loading the Practice Range got stuck in the shim. The game writes to a page that holds a breakpoint. Under CrossOver that page is recorded as writable (`0x80`), here as `0x20`, so the shim kept reopening it read-only and the write failed forever. Opening it writable after a write fault fixes it. My guess: FEX write-protects code it has translated.
- Speed: about 53 to 58 fps in the Practice Range, lower when moving around (estimated from the breakpoint count, and about 57 standing still on an fps counter). The game limits itself to 30 fps when it isn't in front.
- One session ran 18 minutes with more than 6 range restarts and no freeze. The freeze is still there, though (next).

The freeze can be tested without the game. This follows the description in [FineWine PR 208](https://github.com/stoicswe/FineWine/pull/208): four threads call `WriteFile` with a bad buffer, four make server calls, two suspend and resume those four.

| Wine | Result |
|---|---|
| CrossOver 26.3, stock | locks up at once |
| CrossOver 26.3 with the `ntdll.so` from this repo | no thread stuck in 18 s |
| GameHub 0.8.613, `wine-proton-arm64_11.0` with FEX-1106 | all four stuck after 2 s |
| FineWine 3.5.2 | all four stuck after 2 s |
| Wine Staging 11.23 (Gcenx build) | all four stuck after 2 s, or the test ended without a result (3 runs) |
| Wine Staging 11.23 with `winefix.dylib` loaded | no thread stuck in 20 s (2 runs) |
| Sikarugir, `WS12WineSikarugir11.0_2` | all four stuck after 2 s (2 runs; a third didn't get that far) |
| the same with `winefix.dylib` loaded | no thread stuck in 8 s (4 runs) |

With good buffers nothing gets stuck on any of them. A harsher version, which also reads the suspended threads' registers, can hang on a build that has only the freeze fix. That's a separate bug, [in MSync](#a-deadlock-in-msync). The test is `src/fztest.c`.

Cross86 can't work with this approach: it doesn't keep debug registers, and code on no-execute pages runs without a fault (`nxtest`: 0 of 200).

## For anyone digging into this themselves

All of this was worked out with AI assistance. If you try the same, with or without AI, these are the things that cost time here:

- Keep the mod's files original, and don't patch or decrypt `Evolve.exe`: parts of it checksum their own code. Everything here works from outside, through DLLs loaded next to it.
- Try a new DLL or Wine build in the Practice Range before taking it online, so a bad build doesn't drop you out of a match.
- Test a Wine change on a copy of `CrossOver.app` with only the changed module swapped (`ntdll.so` here), from the same CrossOver version. macOS blocks the copy the first time; allow it under System Settings › Privacy & Security, "Open Anyway". A copy of the bottle keeps the real one safe.
- CrossOver's `WINEMSYNC` setting in `cxbottle.conf` overrides the environment variable, so check the bottle's file before counting a run as MSync off.
- `CX_DEBUGMSG=err+all` turns on every trace channel: gigabytes of log, and the game slows down enough to hide timing bugs. Name only the channels you need.
- The freeze is chance: each range restart may or may not freeze. On stock CrossOver 26.3 it usually comes within 2 to 6 restarts (once after one); with the fix, 30 to 38 restarts per session passed without one. Count restarts and sessions, and compare with a stock run on the same day. For testing a Wine change, a test without the game is faster: `src/sigmask.c` shows the mask reset directly, and FineWine's Wine test freezes in seconds without the fix ([FineWine #208](https://github.com/stoicswe/FineWine/pull/208)). The cause and the patches: [the freeze](#the-freeze-longjmp-on-macos-unblocks-signals-in-every-thread), [patches/](patches/).
- `sample <pid>` on the frozen `wine` process shows where every thread is stuck. Take it within seconds, before the client's own capture suspends threads.

### Tests in this repo

The programs are in `tests/`.

```
drtest2.exe out.txt               0 breakpoint hits under Rosetta
drtest2.exe out.txt drshim.dll    1 hit, same as Windows
drtest3.exe out.txt drshim.dll    breakpoints across calls, rewritten code and re-protected pages: PASS
nxtest.exe                        whether Wine on Rosetta enforces no-execute on code that already ran
tstress.exe <tid> <seconds> 5               suspends that thread about 150 times a second from another process
tstress.exe <tid> <seconds> 5 drgate.dll    the same, through the gate
```

Six more, as source only: `src/rtest.c`, `src/fztest.c`, `src/mslock.c`, `src/writetest.c` and `src/noptest.c` (Windows, build with mingw) reproduce the `_sigtramp` bug, the freeze, the MSync deadlock, the failed reads during `WriteProcessMemory` and the refused NOP, and `src/sigmask.c` (native macOS) is the signal-mask test. Build and run steps are at the top of each.

## What is verified and what is not

Verified: signed in online, solo modes, sessions up to 20 minutes, a 10-minute match played to the end, level loads and exits, on a base M4 Mac mini and a base M5 MacBook Pro (16 GB each). 50 to 65 fps at 1080p with DXMT. Updates 0.2.113 through 0.2.117 applied through the client's own updater with the replacement `robocopy`.

Several full online matches with other players were played to the end, and exclusive fullscreen works. A DualSense over Bluetooth worked in one 13-minute range session. In tutorials and solo modes the freeze has not recurred in more than a dozen sessions since the gate was added; before, it appeared in roughly every second or third. It still happens in sessions that use the Practice Range on stock CrossOver; with a patched `ntdll.so` it hasn't so far ([the freeze](#the-freeze-longjmp-on-macos-unblocks-signals-in-every-thread)).

That was all in CrossOver. The other setups, all on the Mac mini:

- MetalSharp Wine 17.0 (x86_64): about an hour and a half in the Practice Range with 66 restarts and no freeze, once both fixes were in, and the monster tutorial up to stage 3. No online play.
- MetalSharp Wine 18.0 (x86_64): four offline matches against the AI, about 27 minutes, played by a script, without `winefix.dylib`. With 18.0.1, one of 12 minutes, with `winefix.dylib`. Then 47 minutes with 18.0.1 played by hand, signed in and started with Play in the client: tutorials, Practice Range and a hunt against the AI, no freeze or crash. No online play.
- GameHub 0.8.613: one match.
- Sikarugir: the hunter tutorial, the monster tutorial up to the hunting part, and the Practice Range. No online play.
- `drshim.dll` v16: a 41-minute session in CrossOver with dozens of resolution and window mode changes, and one of about 40 minutes in Sikarugir, both without a crash. On MetalSharp Wine, the monster tutorial for 15 minutes, with one failed read caught. On Heroic's Wine Staging only the test programs were run with it. GameHub hasn't been tried with it.
- `drshim.dll` v19: about an hour of solo Hunt vs AI in CrossOver and in Sikarugir, played by a script. The small test programs passed on both. On MetalSharp Wine 18.0 and 18.0.1, the sessions above. In Sikarugir also 39 minutes played by hand. The other setups haven't been tried with it.
- `drshim.dll` v20: the game in CrossOver (50 and 80 minutes) and on MetalSharp Wine 18.0.1 (80 minutes), all played by a script, see above. The small test programs passed in CrossOver and Sikarugir. No session by hand, no online play, and no game session on any other setup yet.
- Client 0.3.0 with Hotfix 8 and v20, signed in, in CrossOver for about six minutes: the new lobby browser opened seven times, with its filters and refresh, without a crash. Joining or hosting a lobby hasn't been tried.
- Client 0.3.3 with Hotfix 10 and v20, signed in, in CrossOver for 21 minutes: the update installed on the first try. In the lobby browser, refresh, Back with the mouse, making a private lobby and the observer setting all worked. Then an eleven-minute Arena match against the AI, played by a script, without a pause over 0.2 s. Not tried, because they need a second player: joining, public lobbies, and the replay and event log after a lobby match.
- Low Power Mode on the Mac mini, in that match: 31 to 39 fps per half minute with it on, 67 to 86 with it off. The slowest 1% went from 15 to 26 fps up to 46 to 65.
- Heroic and Wine set up by hand: up to the main menu.
