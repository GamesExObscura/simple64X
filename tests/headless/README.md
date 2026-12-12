# Background core regression checks (Windows)

These test programs never create a window or send OS keyboard/controller input.
They use private config/save paths supplied on the command line. ROMs, PIF images
and runtime plugin binaries are not included in this source test directory.

Build with the matching MSYS2 MinGW64 dependencies used by the project:

```powershell
./build-headless.ps1 -Toolchain C:/msys64/mingw64
```

`-CompilerPrefix` optionally supplies a GCC `-B` directory. It was needed in the
restricted build environment to colocate compiler subprocess DLL dependencies.
Core objects use the project's cached interpreter and `-Ofast -march=x86-64-v3`.

Run the memory/state checks with a bootable asset-free test ROM. `data` is a
directory containing the normal PIF images and `mupen64plus.ini`. `config` must
be a fresh writable test directory, with its parent already present:

```powershell
$env:S64_PROBE_TESTS='1'
./build/core-probe.exe test.z64 C:/path/to/data C:/test/config-4 18 4
./build/core-probe.exe test.z64 C:/path/to/data C:/test/config-8 18 8
./build/core-probe.exe test.z64 C:/path/to/data C:/test/config-63 18 64
Remove-Item Env:S64_PROBE_TESTS
```

The last argument above is the requested mode: any value above 8 enables 63 MiB.
Tests execute after 60 VI frames and return nonzero on an unmet check. The ROM's
own diagnostic suite is separate; inspect its log too. In particular the tested
n64-systemtest StartupTest has an existing COP0 Config mismatch.

To run the real RSP with the framed RDP command sink:

```powershell
$env:S64_PROBE_RSP_ONLY='1'
$env:S64_PROBE_AUTO_INPUT='1' # optional: synthetic A presses for the HL64 menu
./build/core-probe.exe hl64.z64 C:/path/to/data C:/test/hl64 40 8
```

AUTO_INPUT only changes the emulated controller callback. It waits for the
Half-Life boot message, then pulses A up to six times to select the opening map.
No desktop input is sent. Guest assertions/exceptions make this run fail.
The sink checks command boundaries and FullSync interrupts; it does not render
pixels or emulate texture/framebuffer memory effects. FPS is not GPU performance.

For a longer Half-Life soak, also set `S64_PROBE_SOAK=1` and pass a longer duration
(for example `900` seconds). This lowers the process priority, logs a heartbeat
every 30 seconds, checks for missing VI/gameplay progress, and fails on core errors
or guest assertions/exceptions. After game time reaches 300 seconds, it sends a
deterministic pattern of emulated walking, turning, jump and interaction inputs.
This stresses execution; it does not solve navigation or verify puzzle progress.
The final `SOAK RESULT` and process exit status are the authoritative result.
Use fresh, separate config directories when running multiple memory modes.

`run-hl64-soak.ps1 -Rom C:/path/hl64.z64 -Data C:/path/to/data` launches both
memory modes hidden for 900 seconds each, records process memory/handles/window
counts, and collects exit statuses. Pass `-Seconds` or `-Modes` to change those
parameters. Its default executable is `build/core-probe.exe`.

Run `build/rdp-parser-check.exe` to check that triangle payloads cannot generate
spurious FullSync interrupts and that command framing survives split submissions.
`build/rsp-interrupt-check.exe` checks a CPU SIG1 acknowledgement during a pending
plain SP interrupt and preservation of the intentionally deferred BREAK status.
The first case fails against the original RSP event handler.

For normal-state compatibility, `legacy-state-check.exe` dynamically loads a
selected old or new core. Set `S64_TEST_VIDEO` to this build's `headless-video.dll`
and supply a data directory containing `simple64-rsp-parallel.dll`:

```powershell
$env:S64_TEST_VIDEO='C:/path/to/headless-video.dll'
./build/legacy-state-check.exe old-core.dll retail.z64 C:/data C:/test/old new.st old.st
./build/legacy-state-check.exe new-core.dll retail.z64 C:/data C:/test/new old.st new2.st
./build/legacy-state-check.exe old-core.dll retail.z64 C:/data C:/test/reject extended.st unused.st reject
```

The helper verifies load/save completion and at least 60 frames, or explicit load
rejection. GUI/controller tests remain the repository's existing input assignment
checks; run them with `QT_QPA_PLATFORM=offscreen` and a working offscreen Qt plugin.
