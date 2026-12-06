# AptNavNG

Airport ground map plugin for X-Plane 12: a modern successor to [Airport Navigator](https://forums.x-plane.org/files/file/34155-airport-navigator/).

### Normal Map
![preview1](2026-12-02_19-14.png)
### Enlarged Map
![preview2](2026-12-02_19-15.png)


## Layout

| Folder       | Contents                                                                  |
|--------------|---------------------------------------------------------------------------|
| `libaptdat/` | Pure C++20 library (no X-Plane SDK): scenery packs, airport index, apt.dat parser |
| `libaptmap/` | Map geometry in local metres (triangulated pavements, lines, labels), camera, Dear ImGui map renderer |
| `plugin/`    | X-Plane plugin (`.xpl`): window, commands, datarefs, settings              |
| `viewer/`    | `aptnav-viewer` desktop map viewer (GLFW + OpenGL 3 + Dear ImGui)          |
| `tools/`     | `aptdat-dump` CLI for testing the library without X-Plane                  |
| `tests/`     | Catch2 unit tests                                                          |
| `cmake/`     | X-Plane SDK lookup, third-party deps (pinned), warnings, version header    |

Third-party code, fetched at configure time: Dear ImGui 1.92.5 (MIT), earcut.hpp 2.2.4 (ISC)
and GLFW 3.4 (zlib; only if no system GLFW ≥ 3.3) pinned by SHA256; Catch2 3.7.1 (BSL, tests)
pinned by git tag.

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

Libraries + tools + tests only (no SDK, no GUI): `cmake --preset lib-only`.

The plugin is written to `build/<preset>/AptNavNG/lin_x64/AptNavNG.xpl`
(`win_x64` / `mac_x64` on the other platforms). Install it into X-Plane:

```bash
cmake --install build/debug --prefix "$HOME/X-Plane 12/Resources/plugins"
```

Cross-compiling plugin and viewer for Windows on Linux (MinGW-w64, posix threads;
Debian/Ubuntu: `g++-mingw-w64-x86-64-posix`):

```bash
cmake --preset windows
cmake --build --preset windows
```

Results: `build/windows/AptNavNG/win_x64/AptNavNG.xpl` and
`build/windows/viewer/aptnav-viewer.exe` (no extra DLLs needed).

## Plugin

A borderless map window that shows the airport the user aircraft is at. It
ignores the mouse (pure overlay); everything is controlled through commands and
the settings window.

- **Aircraft**: the user aircraft (red) and other aircraft (multiplayer / AI)
  from the TCAS target datarefs `sim/cockpit2/tcas/targets/...`; positions are
  read every frame. On the ground (weight on wheels set and at most 50 m above
  the airport elevation; some traffic sources never clear the on-ground flag)
  they are blue, in the air (any height) a lighter cyan-blue, drawn above those
  on the ground. Layer "Multiplayer" switches them off. Resting the mouse on
  another aircraft for 1 s shows its callsign and type (TCAS `flight_id` /
  `icao_type`; the mode-S id if the traffic source sets neither). The map still
  lets clicks through: the mouse position is polled, and once X-Plane reports
  the cursor over the map, a window covering it hides the label.
- **Parking positions** (layer "Parking"; arrows below 4 m/px, dots up to
  8 m/px, e.g. the enlarged map of a large airport), coloured by
  operation type: airline green, cargo violet, GA magenta, military red,
  not given light blue (also their names and the hover label text and border). Resting the
  mouse on one for 1 s shows its name and, where the scenery gives them (row
  1301), the ICAO size class and the operation type (GA, Airline, Cargo, Mil),
  e.g. `113B` / `D, Airline`. An unnamed position shows its type.

- **Airport detection** (once per second): the airport whose area contains the
  aircraft (boundary, else the outline of its pavements/runways/taxiways), else
  the nearest one within 1 NM. When the aircraft leaves that range airborne, the
  map closes; it only reopens when you open it, or when the aircraft lands at an
  airport (setting *Show automatically after landing*, on by default; a
  touchdown counts after at least 5 s in the air). Setting *Auto show map*
  picks the size: *Normal* (default), *Enlarged* or *Last used* (as the map was
  when it closed; normal after an X-Plane start, the enlarged state is not saved).
- **Plugins menu → AptNavNG**: *Show airport map* (checked while the map is
  shown), *Enlarged map* (checked while enlarged), *Taxi Route*, *Settings...*
- **Taxi Route window**: opening it shows the enlarged map (also when the map
  is hidden); closing it returns to the normal map, unless the map was already
  enlarged or its size was toggled meanwhile. Destinations in groups: *Runway* first (each runway
  end, e.g. 08L, with length and width; the target is its threshold), then the
  parking positions by operation type (GA, Airline, Cargo, Mil, then those
  without one), in natural name order (A2 before A10), with size class and
  type. A click selects one as the destination (again or *Clear* to deselect);
  the map marks it with a ring and its name at any zoom. A new airport clears it.
  **Plan route** computes the shortest suitable route from the aircraft to it
  (stand to runway for departure, runway exit to stand after landing)
  along the airport's taxi route network (apt.dat 1201/1202: one-way edges
  respected, runway edges count 5x their length so they are only crossed or
  used when there is no other way), or, without a network, along the taxi
  lines (centrelines and parking lead-in lines; line ends within 6 m of another
  line join it). The route is drawn on the map in magenta; the window lists the
  taxiways along it and its length. Not more than 300 m between the aircraft or
  the destination and the taxiways (both are connected to every taxiway within
  40 m of the nearest one, so a stand next to its one-way exit lane is still
  reached over its entry lane). With a network, the guide lines within 400 m of
  start and destination are added too (1.2x cost, so the network wins where
  both run side by side), joined where a line point is within 5 m of an edge,
  where a line crosses one, and between dead ends (of lines or of the network)
  and the other up to 50 m away; a line running along a network edge (within
  8 m) counts as that taxiway (its name, runway cost and one-way direction),
  so a manual route treats it like the taxiway: the
  last stretch to a stand follows its lead-in line instead of a straight leg
  from the nearest taxiway (that straight leg remains only as the fallback). Aircraft size: the ICAO class from the
  wingspan (TCAS wake data `wing_span_m`, slot 0; A < 15 m ... F); taxiways of
  a smaller width class (`taxiway_X` in the network) are avoided, and if there
  is no route without them they are used and listed as too narrow; a parking
  position for a smaller class gives a warning. No check with an unknown
  wingspan or along taxi lines (no widths). Away from a parking position (more
  than 20 m; at a stand the aircraft may be pushed back) the route leaves ahead
  of the aircraft (its true heading): starting behind it counts as 1000 m more,
  so it turns around only if the way ahead is that much longer ("The route
  starts behind the aircraft (turn around first)"). The route is not updated as the
  aircraft moves (plan again), and a new destination clears it.
- **Settings window**: sections *Map window*, *Transparency* and *Layers*
  open and close; the window height follows the content (top edge fixed, at
  most the screen height, then it scrolls), so only its width can be dragged.
- **Enlarged map**: switches between the normal window (its size, view and
  zoom) and an enlarged one that always shows the whole airport, north up. Its
  size adapts to the airport: the coarsest scale at which at most 5 % of the
  taxiway names are hidden by overlaps is measured once per airport (the same
  label layout as drawing, with all name layers on whatever the settings;
  logged as "taxiway labels readable at ... m/px"; 2 m/px if the airport has
  no taxiway names), and the window is made large
  enough to show the airport at that scale (pavements, runways, taxi routes,
  parking; not the airport boundary, which is cut off at the window edge
  where it reaches further), with the normal window's aspect
  ratio, at least the normal size and at most *Enlarged size max* (default
  80 % of the screen). It keeps the normal window's place on screen (edge,
  centre) and is not saved: X-Plane starts with the normal map. The toggle also
  opens a hidden map.
- **Map window**: rounded corners (6 px; the map is clipped to them with a
  stencil mask).
- **Settings** (global, saved to `Output/preferences/AptNavNG.ini`): auto show
  after landing (and its map size), window size, enlarged size max, snap margin (a change moves a snapped window at once), background transparency, surface & label transparency
  (0 % = solid; stored as `*_opacity` in the file), whole
  airport or follow aircraft (with zoom), heading up, map layers: separate sets for the normal
  and the enlarged map (`layer_*` / `enlarged_layer_*`; "Layers of" selects which set the
  settings window edits).

Commands (assign keys in X-Plane's keyboard settings):

| Command                                   | Action                                    |
|-------------------------------------------|-------------------------------------------|
| `aptnavng/toggle_map`                     | Show/hide the map                         |
| `aptnavng/toggle_size`                    | Normal / enlarged map                     |
| `aptnavng/taxi_route`                     | Open/close the Taxi Route window          |
| `aptnavng/settings`                       | Open/close the settings window            |
| `aptnavng/snap_top_left` / `_top_middle` / `_top_right` | Snap the map to the top edge of the screen |
| `aptnavng/snap_middle_left` / `_centre` / `_middle_right` | Snap the map to the left edge / centre / right edge |
| `aptnavng/snap_bottom_left` / `_bottom_middle` / `_bottom_right` | Snap the map to the bottom edge |

Drawing cost: painted lines are flattened every 2 m; for zoomed-out views each
line also has simplified copies (Douglas-Peucker, 0.5 / 1.5 / 4 m, built at
load in 1-3 ms) and the coarsest one within half a pixel is drawn. Enlarged
map (1536x1152, `map-bench`-style measurement): EDDF 0.69 -> 0.42 ms per frame,
LFPG 1.15 -> 0.77 ms.

### Testing without X-Plane (Linux)

`xplm-harness` loads the built `.xpl`, provides the XPLM functions it uses on
top of a real OpenGL context and runs a scripted session (indexing, airport
detection, rendering, snap commands, enlarged map, settings window (height
fitted to the sections opened by simulated clicks), auto-close,
auto show after landing, traffic and parking hover labels, taxi route window, settings saved), writing screenshots to the work directory:

```bash
build/debug/tests/xplm_harness/xplm-harness build/debug/AptNavNG/lin_x64/AptNavNG.xpl \
    "$HOME/X-Plane 12" /tmp/aptnav-harness 48.3537 11.7861 80
```

The last three arguments (aircraft latitude, longitude, heading) are optional;
the default is EDDM.

Preview of the settings window (default settings) as a PNG, no tests run:

```bash
build/debug/tests/xplm_harness/xplm-harness --preview /tmp/aptnav-settings.png \
    build/release/AptNavNG/lin_x64/AptNavNG.xpl "$HOME/X-Plane 12" /tmp/aptnav-harness
```

## aptnav-viewer

Desktop map viewer for developing the map without starting X-Plane.

```bash
build/debug/viewer/aptnav-viewer --root "$HOME/X-Plane 12" EDDM
```

The X-Plane folder can be changed at the top of the side panel: a list of the installations
X-Plane's installer recorded (`x-plane_install_12.txt` / `_11.txt`) that still exist, plus
`X-Plane*` folders in the home folder; "Browse..." opens a folder browser for any other
X-Plane folder (X-Plane folders are marked; Select takes the folder you are in). The choice is re-indexed
in the background (the shown airport is reopened from it) and remembered for the next start
(`~/.config/aptnav-viewer.ini`; `%APPDATA%` on Windows, `~/Library/Preferences` on macOS).

Search by ICAO or name in the side panel; Enter opens the airport whose ident or ICAO code
matches exactly. Mouse: drag to pan, wheel to zoom, right-drag to rotate;
resting on a parking position for 1 s shows its label (as in the plugin); with the taxi network
shown, resting on one of its segments shows its name and the largest wingspan its width class
allows (e.g. "C (36 m)"; runway segments: the runway; "one-way" if so). One-way segments carry
an arrowhead in the middle pointing the allowed way (also in the plugin's "Taxi network" layer).
Painted lines are two layers: "Taxi lines" (taxiway markings: apt.dat line types 1-14, 19,
51-64, and the red / orange / blue / green lines 30-42, 80-92, drawn in their colours) and "Other lines" (road markings
20-25, 70-75 and unknown types; viewer only, the plugin never draws them and offers only "Taxi
lines"; older plugin settings "layer_lines" are read as it).
Layer "Edge lights" (viewer only, not in the plugin): taxiway edge lights as blue (apt.dat light
code 102) or red (106) dots every 30 m along the lit lines and pavement edges, finer than 4 m/px. The top-left corner
of the map shows the apt.dat the airport was loaded from (relative to the X-Plane folder;
just "Global Scenery" for the default airports).
Taxi route (side panel): pick *From* and *To* among the runway ends and parking
positions (grouped as in the plugin), optionally the aircraft size class, then
*Plan route*: the same planner as the plugin; the route is drawn in magenta, both
ends are marked, and the taxiways, length and warnings are listed. *From* can also be
*Position on the map...*: the next click on the map places the aircraft there, dragging
from it sets its heading (drawn as the aircraft; *Heading* in the panel adjusts or clears it,
Esc cancels). With a heading the route leaves ahead of the aircraft where possible, as in the plugin.
Keys: `F` fit, `N` north up, `+`/`-` zoom, arrows pan. Fit leaves the airport boundary out
while the Boundary layer is off (as does the plugin's whole-airport view). The map refits when the window resizes,
until you zoom or pan (rotating keeps it).

| Option              | Meaning                                                         |
|---------------------|-----------------------------------------------------------------|
| `--root DIR`        | X-Plane folder (default: the one last chosen in the viewer, else `$APTNAV_XPLANE_ROOT`, else `~/X-Plane 12`) |
| `--heading DEG`     | True heading shown at the top (0 = north up)                    |
| `--mpp M`           | Initial zoom in metres per pixel (default: fit airport)         |
| `--taxi-network`    | Show the taxi routing network                                   |
| `--size WxH`        | Window size (default 1400x900)                                  |
| `--screenshot FILE` | Render in a hidden window, save FILE (binary PPM) and exit      |
| `--route FROM,TO[,C]` | Plan a taxi route once the airport is shown (runway end / parking names, optional class A-F), e.g. `08R,606,C` |
| `--start LAT,LON[,HDG]` | Route start anywhere, with the aircraft's true heading; `start` as FROM in `--route` / `--manual` uses it, e.g. `--start 48.3522,11.7745,270 --route start,26R` |
| `--mouse X,Y`       | With `--screenshot`: mouse rests at window point X,Y; waits for hover labels |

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
| `APTNAV_BUILD_VIEWER`  | ON                 | Build `aptnav-viewer` (needs OpenGL)          |
| `APTNAV_BUILD_TESTS`   | ON                 | Build unit tests                              |
| `APTNAV_PLUGIN_NAME`   | AptNavNG           | Plugin folder and binary name                 |
| `APTNAV_PLUGIN_SIG`    | aptnavng.plugin    | Unique plugin signature                       |
| `XPLANE_XPLM_API`      | 410                | Highest XPLM API level used (400 = XP 12.0)   |
| `APTNAV_WARNINGS_AS_ERRORS` | OFF           | `-Werror` / `/WX`                             |
