# Masters of Albion: inspector

A mod DLL (`inspector.dll`) for the mod loader of Masters of Albion (the project `mod_loader`). It is the inspector of
the research mod of Masters of Albion Reforged (`tools/research_mod`: the inspector server, the type dumper and the
generic queries), moved into its own DLL. That repository stays as it is.

The inspector is a TCP server on **127.0.0.1 only** (port 47900, as in the research mod). It reads one JSON request on
each line and writes one JSON answer on each line, with the same protocol as the research mod:

```
-> {"id": 1, "query": "sky.state", "params": {}}
<- {"id": 1, "ok": true, "result": {...}}
<- {"id": 1, "ok": false, "error": "..."}
```

At the start it writes `%TEMP%\moa-inspector\<pid>.json` (`pid`, `port`, `buildGuid`, `game`), the file that the
tools of the research mod read to find the port, and it removes the file when the game quits.

## Security

The socket binds to the loopback address (`127.0.0.1`) and no other address, with `SO_EXCLUSIVEADDRUSE`, so only
programs on this computer can connect. There is no password: each program of the user on this computer can call the
queries, also `objects.call`, which calls managed methods of the game. The inspector is **on by default**, as the
inspector of the research mod was. Turn it off with `"inspector": {"enabled": false}` in mods.json or with the field
"Inspector on" in the menu Inspector (after a restart of the game), or remove the DLL from the folder `mods`.

## Queries

The inspector answers its own queries, and the queries of the loader and of the other mods through the loader. The
state of each mod stays in its own DLL: each mod adds its queries to the loader (`addQuery` of the interface in common),
the inspector lists them (`listQueries`) and calls them (`callQuery`). The loader runs a query of a mod on the main
thread; the inspector waits not more than 5 seconds for it, as the research mod did. `ping` and `queries.list` give
the names of all queries that work now.

| Query | DLL | Notes |
|---|---|---|
| `ping` | inspector | Also gives `server` and `version` |
| `queries.list` | inspector | New: the name, the help text and the mod of each query |
| `dump.run` | inspector | Writes `types.jsonl`, `methods.tsv` and `summary.json` |
| `types.find`, `type.describe` | inspector | |
| `objects.call` | inspector | Main thread. For research and tests only |
| `mods.status`, `mods.list`, `mods.settings`, `mods.reload` | mod_loader | `mods.list` also gives the mod DLLs (`dlls`) |
| `maps.status`, `objects.status`, `hooks.status` | mod_loader | `hooks.status` lists the hooks of the loader |
| `overlay.pin`, `overlay.edit`, `overlay.probe` | mod_loader | `overlay.edit` also turns a mod DLL on or off (`dll`) |
| `camera.state`, `camera.events` | improved_camera | |
| `sky.state`, `sky.show`, `sky.skybox`, `sky.debug`, `sky.theme`, `moon.state` | better_skybox | |

Queries of the research mod that are **not** in the projects:

- `autotest.run`, `autotest.status`, `autotest.pickup`, `autotest.stop`: the camera tests with the virtual input in
  the game. The virtual input and its input hooks are research code; in `improved_camera` the scenario runner is only
  in the unit tests. The inspector has no autotest code.
- `hooks.remove` (the removal of all hooks of the research mod while the game runs).
- `maps.probe`, `objects.spawn`, `objects.weapon`, `objects.bounds`, `objects.look`: research parts of the map
  override and of the objects that `mod_loader` does not have.

The research mod had no queries for the game state, the frame time or `game.quit`; the tools quit the game with
`objects.call` on `UnityEngine.Application.Quit`, and that works here too.

## The tools of the research mod

- `tools/research_mod/inspect.py`: works. It finds the port in `%TEMP%\moa-inspector` and sends one query.
- `sky_check.py`, `camera_tests.py`, `map_override_check.py`: each query that they send has the same name, parameters
  and answer here, except the `autotest.*` queries (not in the projects) and `maps.probe` (not in `mod_loader`). The
  tools as a whole do not run with the loader: they install and start the game with the `install.py` of the research
  mod (which works with the `version.dll` of the research mod), they wait for the log of the research mod (`runs\research-mod-*.log`), and the camera
  and sky checks use `autotest.run`. A tool that only sends queries to a running game works.
- In `mods.status`, a status keeps its own name (for example `camera`) and gets the name of its mod as `mod`, so the
  check of `camera_tests.py` for the camera status works.

## Settings

The object `inspector` of mods.json. Each change works after a restart of the game.

| Key | Default | What it does |
|---|---|---|
| `enabled` | `true` | Listen on 127.0.0.1 |
| `port` | `47900` | The TCP port. The environment variable `MOA_INSPECT_PORT` replaces it, as in the research mod |
| `dumpAtStart` | `false` | Write the dump at the start if the folder of this build has no dump. The research mod always did |
| `dumpFolder` | `""` | The folder of the dumps. Empty: `%MOA_NOTES_ROOT%\dump` if that variable is set, else `%LOCALAPPDATA%\MastersOfAlbionReforged\dump` |

Each build gets the folder `<dumpFolder>\<build guid>`. The inspector refuses a dump folder in a game folder. For the
dumps of the research notes, set `"dumpFolder": "D:/masters_of_albion/dump"` (the research mod wrote there).

The menu Inspector of the menu bar has the fields `enabled`, `port` and `dumpAtStart`, and a readout with the port and
the count of the requests.

## How it uses the loader

The DLL exports `MoaModApiVersion`, `MoaModGetInfo` (id `inspector`), `MoaModInit` and `MoaModShutdown`
(`src/game/ModMain.cpp`). In `MoaModInit` it finds the IL2CPP exports itself (common
`moa_mod_game`), registers the settings section `inspector`, its fields, a readout and a status reader. The server
starts with the first settings, after the inits of all mods. A loader with no queries (the first loader of version 1)
gives only the queries of the inspector. Each query thread attaches to IL2CPP only while it answers, because IL2CPP
waits at shutdown for each attached thread.

## Build

Requirements: Visual Studio with the C++ tools, and the vcpkg checkout of Masters of Albion Reforged.

```bat
git -c protocol.file.allow=always submodule update --init
tools\preset.bat x64-release
```

The result is `build\x64-release\inspector.dll`. It imports only `KERNEL32.dll` and `WS2_32.dll` (static C runtime).
Dependencies: vcpkg in manifest mode (`vcpkg.json`: nlohmann-json, spdlog, GoogleTest) with the triplet
`x64-windows-static`. The presets use `VCPKG_ROOT` = `D:/masters_of_albion/masters_of_albion_reforged/vcpkg` (the
vcpkg checkout of the reforged repository; this repository has no vcpkg submodule), the binary cache
`D:/masters_of_albion/cache/vcpkg-archives` and the downloads `D:/masters_of_albion/cache/vcpkg-downloads`.

## Folders and include lines

Each library has one folder: `src/core` (`moa_inspector_core`), `src/net` (`moa_inspector_net`) and `src/game`
(`inspector.dll`). The targets put `src` on the include path, and common puts `external/common/src` there. An include
line thus names the library folder and the file, for example `#include <core/Protocol.h>`, `#include <net/Server.h>`
or `#include <mod_sdk/ModHost.h>`. The folders of common have other names (for example `mod_core`, `mod_game`), so
an include path never finds two files. The C++ namespaces do not follow the folders.

## The link to common

`external/common` is a git submodule with the URL `D:/masters_of_albion/projects/common` (an absolute local path).
Git 2.43 refuses local file submodules by default, so each submodule command needs `-c protocol.file.allow=always`.
`CMakeLists.txt` includes it with `add_subdirectory(external/common)`.

## Build and test on Linux

The result is the same Windows DLL. The compiler is clang-cl, and Wine runs the tests. The README of `common` lists the
tools that the build needs.

```
tools/preset.sh linux-release all
```

## Tests

`ctest --preset x64-release` runs the GoogleTest tests: the protocol (the lines, the requests, the answers, the port
and the port file), the table of the queries with a fake loader, the wait for the main thread, the settings, and the
server with real connections on 127.0.0.1.

## Install (not done by the build)

The DLL goes into `<Steam game>\mods\`, next to the loader `version.dll` in the game folder. The loader and the mods
must be built with the common of this version, so that the loader gives the queries of the mods. Only the user starts
the install, with the install tool of `mod_loader`:

```bat
python ..\mod_loader\tools\install.py mods add build\x64-release\inspector.dll
```

The research mod is also a `version.dll` with an inspector on the same port, so only one of them can be in the game.
