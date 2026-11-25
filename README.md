# AptNavNG

Airport ground map plugin for X-Plane 12: a modern successor to apt-nav.

## Layout

| Folder       | Contents                                                                  |
|--------------|---------------------------------------------------------------------------|
| `libaptdat/` | Pure C++20 library (no X-Plane SDK): scenery packs, airport index, apt.dat parser, geometry |
| `plugin/`    | X-Plane plugin (`.xpl`): window, commands, datarefs, settings              |
| `tools/`     | `aptdat-dump` CLI for testing the library without X-Plane                  |
| `tests/`     | Catch2 unit tests for libaptdat                                            |
| `cmake/`     | X-Plane SDK lookup, warnings, version header                               |

## Build

Requires CMake ≥ 3.24, Ninja and a C++20 compiler (GCC 13, Clang 16, MSVC 2022, Xcode 15).

```bash
cmake --preset debug          # downloads X-Plane SDK 4.3.0 and Catch2 on first run
cmake --build --preset debug
ctest --preset debug
```

Using a local SDK instead of downloading:

```bash
cmake --preset debug -DXPLANE_SDK_URL=$HOME/Downloads/XPSDK430.zip   # zip
cmake --preset debug -DXPLANE_SDK_DIR=/path/to/SDK                   # extracted
```

Library + tools + tests only (no SDK needed): `cmake --preset lib-only`.

The plugin is written to `build/<preset>/AptNavNG/lin_x64/AptNavNG.xpl`
(`win_x64` / `mac_x64` on the other platforms). Install it into X-Plane:

```bash
cmake --install build/debug --prefix "$HOME/X-Plane 12/Resources/plugins"
```

## aptdat-dump

```bash
build/debug/tools/aptdat-dump "$HOME/X-Plane 12"          # scenery packs + index statistics
build/debug/tools/aptdat-dump "$HOME/X-Plane 12" EDDM     # index entry + parsed airport summary
build/debug/tools/aptdat-dump "$HOME/X-Plane 12" --all    # parse every airport (stress test)
```

## Options

| Variable               | Default            | Meaning                                       |
|------------------------|--------------------|-----------------------------------------------|
| `APTNAV_BUILD_PLUGIN`  | ON                 | Build the `.xpl`                              |
| `APTNAV_BUILD_TOOLS`   | ON                 | Build `aptdat-dump`                           |
| `APTNAV_BUILD_TESTS`   | ON                 | Build unit tests                              |
| `APTNAV_PLUGIN_NAME`   | AptNavNG           | Plugin folder and binary name                 |
| `APTNAV_PLUGIN_SIG`    | aptnavng.plugin    | Unique plugin signature                       |
| `XPLANE_XPLM_API`      | 410                | Highest XPLM API level used (400 = XP 12.0)   |
| `APTNAV_WARNINGS_AS_ERRORS` | OFF           | `-Werror` / `/WX`                             |
