# bak_map_kcse.dll - licence notice

`KCSE/Plugins/bak_map_kcse.dll` (the native plugin of "Become a Knight") is **free software under the GNU General
Public License, version 3**.

Why: the plugin includes seven header files of **libKCD2** by JerryYOJ (https://github.com/JerryYOJ/libKCD2, GPLv3):
`KCSE/KCSEAPI.h`, `crysystem/ScriptAnyValue.h`, `crysystem/SUserFunctionDesc.h`, `crysystem/functor.h`,
`Offsets/vtables/IScriptSystem.h`, `Offsets/vtables/IScriptTable.h`, `Offsets/vtables/IFunctionHandler.h`.
A binary built from GPLv3 headers is a covered work, so the whole DLL is distributed under GPLv3.

- Plugin source: Copyright (C) 2026 Hamy111, licensed GPLv3.
- libKCD2 headers: Copyright (C) their authors (JerryYOJ and contributors), GPLv3, unchanged.
- The full licence text is in `libKCD2/LICENSE` (inside `plugin_source/`). You may copy, study, change and
  redistribute the DLL and its source under those terms. There is no warranty.

This notice covers **only** the DLL and the files in `plugin_source/`. The rest of the mod (scripts, quests, models,
textures, voices, text) stays under the mod's own terms in `CREDITS_AND_TERMS.md`; the DLL is separate from it.

## Source (the "Corresponding Source")

The folder `plugin_source/` of this package holds exactly the files that build the DLL, with the layout
`bak_map/` (plugin sources, `build_plugin.bat`, `plugin_stamp.py`, `public_source_files.txt`) and `libKCD2/`
(licence + the seven headers). `public_source_files.txt` lists every file.

## Build

Windows, Visual Studio with the x64 C++ toolchain (MSVC `cl`), run from the `plugin_source/bak_map/` folder:

    cmd.exe /d /c "call build_plugin.bat public"

`build_plugin.bat` sets up the MSVC x64 environment (it expects Visual Studio at the path written in the first lines of
the script - edit that path for your install), compiles the eight sources with `/DBAK_RUNTIME_ONLY=1` and writes
`out/public/bak_map_kcse.dll`. With Python 3 available it also embeds a build stamp
(`BAK_PUBLIC_BUILD_STAMP=<sha1 of the sources>`, from `plugin_stamp.py`); without Python the DLL builds unstamped.
Copy the DLL to `KCSE/Plugins/` to use your own build. The plugin is loaded by the KCSE script extender.
