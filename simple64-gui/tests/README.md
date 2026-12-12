# Expanded RAM menu check

`build-gui-native.ps1` builds the Windows GUI with the installed MSYS2 MinGW64
and Qt6 dependencies. `-CompilerPrefix` and `-QtTools` can select the colocated
compiler/Qt tools required by a restricted environment. The standard GUI CMake
build remains supported.

The Settings menu contains a checkable `Expanded RAM (63 MiB)` action. Checked
selects expanded RAM as the global default; unchecked uses standard RAM. The
selection is saved to the Core configuration and changes are blocked while an
emulation worker is running. Selecting expanded memory also clears the mutually
exclusive 4 MiB option. Existing per-game overrides still take precedence.

`expanded-ram-menu-check.cpp` builds the real generated Settings menu offscreen
and uses the actual core DLL in an isolated configuration. It checks on/off
persistence across core shutdown/startup, the running-game guard, the 4 MiB
selection, and rollback after a failed save. No window is shown and no desktop
input is sent.

Compile it with the project's Qt6 Widgets/Gui/Core dependencies, generated
`ui_mainwindow.h`, `interface/core_commands.cpp`, and the core API include path.
Run with:

```text
expanded-ram-menu-check.exe path/to/libmupen64plus.dll path/to/data [fixture-output-directory]
```

Set `QT_QPA_PLATFORM=offscreen` and `QT_QPA_PLATFORM_PLUGIN_PATH` to a working
offscreen platform plugin directory. The optional last argument exports the
checked/unchecked core configurations as `on/mupen64plus.cfg` and
`off/mupen64plus.cfg`. Running the headless core probe against these configs with
no RAM-size argument confirms the menu's saved setting selects 63 MiB / 8 MiB.
