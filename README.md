# Campus Emergency Evacuation & Rescue Resource Planner (CS221 term project)

Single-file C++11 program. No STL containers or `std::sort`: every mandatory structure is implemented in the file.

## Build and run
```
g++ -std=c++11 -O2 -Wall -Wextra campus_evacuation_planner.cpp -o planner
./planner          # interactive menu
./planner --demo   # 10 mandatory test scenarios with automatic PASS/FAIL
./planner --perf   # performance tests (std::chrono)
./planner --serve  # GUI back end (used by gui/gui_server.py)
```
Code::Blocks / Dev-C++ / Visual Studio: create a console project, add the .cpp file, set the language standard to C++11 or later.

## Menu
| # | Option | # | Option |
|---|---|---|---|
| 1 | Display campus network (locations, links, matrix, shelters, resources) | 10 | Modify shelter capacity / safety |
| 2 | Run BFS and DFS | 11 | View and modify records (incidents, AVL, allocations, searches, event log, consistency check, AVL rotation demo) |
| 3 | Find evacuation routes | 12 | Undo a supported update |
| 4 | Allocate evacuees to shelters | 13 | Generate sorted reports |
| 5 | Register an emergency | 14 | View disconnected zones and unserved evacuees |
| 6 | View and prioritise incidents | 15 | Exit |
| 7 | Dispatch rescue resources | 16 | Demo: 10 mandatory scenarios |
| 8 | Complete rescue tasks / release resources | 17 | Performance tests |
| 9 | Update road conditions | 18 | Reload dataset (emergency / normal) |

## Graphical interface (optional)
Easiest start: Windows, double-click `run_gui.bat`; Linux/macOS, `sh run_gui.sh`.
A browser GUI drives the same C++ program. It needs Python 3 (standard library only); nothing else is installed.
```
python gui/gui_server.py        # Windows: py gui/gui_server.py
```
It builds `planner` with g++ if needed, starts `planner --serve`, and opens http://127.0.0.1:8000/ (next free port if busy; `--no-browser`, `--port N`, `--planner PATH` are available).
- Click two locations: safest route (re-computed automatically when roads change).
- Click a road: set Open / Congested / Blocked / Hazardous. Click a shelter: change capacity or safety.
- Buttons: Allocate everyone, Dispatch next / all, Advance clock, Undo, Reload data. Tabs: incidents, resources, shelters, plans, console (planner's own text), log.
- Run BFS / DFS from the selected location: visit order is shown as numbers on the map.
### 3D view
The page opens in 3D when the browser supports WebGL (otherwise it stays in 2D; the 2D/3D buttons switch at any time). Drag to rotate, right-drag to pan, wheel to zoom, click a building, shelter or road exactly as in 2D. Buttons: Overview, Top, Street, Labels. Cars on a road show load/capacity; barriers mean blocked, cones mean hazardous; incident markers differ by type; tents and a gauge show shelter occupancy.
Trees, benches, lamp posts and the auditorium building are scenery only (not in the C++ data; the auditorium selects Auditorium Lawn). The 3D library is vendored in `gui/vendor/` (three.js 0.160.1, MIT, see `LICENSE-three.txt`), so no internet is needed.

The GUI only draws and sends commands; every algorithm and data structure is in the C++ file. `--serve` protocol: one text command per line in, one JSON line out (`state`, `route A B`, `bfs S`, `dfs S`, `road U V STATUS`, `shelter_cap ID N`, `shelter_safety ID 0|1`, `allocate_all`, `allocate B`, `cancel_alloc ID`, `register TYPE SEV POP LOC`, `update_incident ID SEV POP`, `cancel_incident ID`, `dispatch`, `dispatch_all`, `manual_dispatch INC RES`, `complete ID`, `release ID`, `advance MIN`, `undo`, `reload 1|2`, `check`).

## Files
- `campus_evacuation_planner.cpp` – source code
- `demo_output.txt` – real output of `--demo`
- `perf_output.txt` – real output of three `--perf` runs of v1 (9 Dec; the figures used in the report)
- `perf_output_v2.txt` – three `--perf` runs of the current compact code (19 Dec)
- `archive/campus_evacuation_planner_v1_superseded.cpp` – the original 3,930-line version (same behaviour)
- `gui/gui_server.py`, `gui/viewer.html`, `gui/campus3d.js`, `gui/vendor/`, `gui/screenshots/` – optional browser GUI with 2D and 3D views (see above)
- `PLAN.md` (Appendix A = GUI plan), `DECISIONS.md`, `CHANGELOG.md` – plan, design decisions/assumptions, change log
