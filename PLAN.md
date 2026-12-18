# PLAN — Campus Emergency Evacuation & Rescue Resource Planner (CS221 Term Project)

Version 1.0 — 2026-12-09 (core plan, written before implementation). Status 2026-12-09: implemented; all success measures in section 7 met (see CHANGELOG.md).
Amendment 2026-12-19: source compacted to 2,739 lines (v2) at the student's request; scope, requirements and outputs unchanged (identical demo/menu output verified). Reason and method: DECISIONS D15. v1 kept in `archive/` as superseded.

## 1. Goal
Build one integrated, menu-driven C++ decision-support simulator that models a campus as a weighted graph
(adjacency matrix), finds safe evacuation routes, allocates evacuees to shelters without exceeding capacity,
prioritises incidents with a student-built binary max heap, dispatches limited rescue resources without double
assignment, and stays consistent when roads, shelters or incidents change while it is running.

## 2. Evidence / sources for this plan
- `DSA_Project.pdf` (CS221 brief): sections 2 (features), 3 (mandatory DS&A), 4 (constraints & tests), 6–7 (assessment, submission).
- Student's detailed instructions (8 phases): no STL containers/sort for mandatory structures, intermediate-level C++, one .cpp file.

## 3. What will be built and how
Single file `campus_evacuation_planner.cpp`, standard C++11 (only `<iostream>`, `<iomanip>`, `<string>`, `<cstdlib>`, `<chrono>`).

| Module | Implementation |
|---|---|
| Campus network | `CampusGraph` – `Location locations[MAX_NODES]` + `Edge adj[MAX_NODES][MAX_NODES]` (adjacency matrix, undirected) |
| Traversal | BFS with own `IntQueue` (linked list); recursive DFS; connected components |
| Shortest path | Dijkstra O(V²) on the matrix; route reconstruction with own `IntStack` |
| Shelters | `Shelter` array; allocation by route cost + safety + free capacity, with explanations |
| Incidents | `IncidentList` (singly linked list, owns records) + `IncidentAVL` (index by ID) + `IncidentMaxHeap` (waiting incidents) |
| Resources | `Resource` array kept sorted by ID (binary search); best resource = travel cost + type-mismatch penalty |
| Allocations | `AllocationList` (linked list) storing route, people, cost |
| Undo | `UndoStack` (linked list) for road-status changes and shelter-capacity changes |
| Event log | `EventLog` (linked list) of every executed operation |
| Sorting | Insertion sort + merge sort on a common `ReportItem` array |
| Controller | `EmergencyPlanner` owns all of the above; menu, demo scenarios, performance tests call it |

## 4. Requirement-to-implementation table
| # | Requirement (PDF / instructions) | Where implemented |
|---|---|---|
| R1 | ≥20 locations incl. buildings, gates, roads/corridors, shelters | `loadDataset()` – 26 locations (11 buildings + 1 workshop, 3 gates, 5 road/corridor junctions, 6 shelters) |
| R2 | ≥30 connections with distance, capacity, status | `loadDataset()` – 40 edges; `Edge{exists,distance,capacity,status,load}` |
| R3 | Status OPEN/CONGESTED/BLOCKED/HAZARDOUS; blocked/hazardous unsafe; congested extra cost | `isUsable()`, `effectiveCost()` (+50 % for CONGESTED) |
| R4 | BFS | `CampusGraph::bfs()` using `IntQueue` |
| R5 | Recursive DFS | `CampusGraph::dfsRecursive()` |
| R6 | Shortest path + route reconstruction + total cost | `dijkstra()`, `buildPath()` (uses `IntStack`), `calculateRouteCost()` |
| R7 | Reachable / disconnected locations | `bfs()` levels, `countComponents()`, `findDisconnectedLocations()` (multi-source BFS from safe shelters) |
| R8 | Dynamic road status changes + recompute routes | `changeRoadStatus()` → `revalidateAllocations()` (re-route or re-allocate) |
| R9 | ≥5 shelters with ID, name, location, capacity, occupancy, safety | `Shelter` struct, 6 shelters |
| R10 | Allocate without exceeding capacity; consider cost + safety; alternatives with explanation; unserved tracked | `allocateBuilding()`, `allocateAllBuildings()`, `Location::unservedReason` |
| R11 | Binary max heap; insert, extract, update, rebuild, tie-breaking; documented priority formula | `IncidentMaxHeap`, `computePriority()`, `hasHigherPriority()` |
| R12 | ≥5 resources with ID, type, location, availability, assigned incident | `Resource` struct, 6 resources |
| R13 | Assignment by urgency, availability, location, travel cost; no double assignment; dispatch/complete/release | `findBestResource()`, `assignResource()`, `dispatchNextIncident()`, `completeTask()`, `releaseResource()` |
| R14 | Add/remove blockage, change road status, shelter capacity, register incident, dispatch, complete, revise/cancel allocation, reject invalid ops | menu options 4–10 + validation in every core function |
| R15 | Stack for undo + stack for route reconstruction; queue for BFS | `UndoStack`, `IntStack`, `IntQueue` |
| R16 | BST/AVL by unique ID: insert, search, delete, traversals, rotations | `IncidentAVL` (+ rotation demo) |
| R17 | Linked lists: insert, delete, update, traverse | `IncidentList`, `AllocationList`, `EventLog` |
| R18 | ≥2 sorting algorithms, sorted reports, comparison | `insertionSort()`, `mergeSort()`; 5 sorted reports |
| R19 | Searching | AVL search, binary search on resources, linear search on location names |
| R20 | Reports: assignments, unserved, utilisation, resource status, bottlenecks, high-risk zones | menu 13 and 14 |
| R21 | Dataset: 20 loc / 30 edges / 5 shelters / 5 resources / 10 incidents; normal + emergency | `loadDataset(bool emergency)` |
| R22 | Menu with the 15 listed options + demo mode | `main()` menu + option 16 (demo) |
| R23 | 10 mandatory test scenarios with initial/operation/expected/actual + PASS/FAIL | `runAllScenarios()` |
| R24 | Performance on ≥2 dataset sizes with chrono | `runPerformanceTests()` (graphs of 26, 100, 400 nodes; heap/AVL/list/sort at 1 000 and 10 000) |
| R25 | Report + viva material | `docs/` |

## 5. Scope / out of scope
In scope: everything above, console UI, hard-coded dataset. Out of scope: file I/O, GUI, real-time clock, max-flow
based evacuation (edge capacity is used for bottleneck reporting, not as a hard flow constraint — see DECISIONS D4).

## 6. Risks
- Large single file could be hard to explain → clear section headings, core logic separated from UI prompts.
- Pointer consistency between list, AVL and heap → delete order rule (heap → AVL → list), sanitizer test.
- Timing noise → average over repetitions; report machine and flags; label numbers as measured on this machine.

## 7. How success is measured
- Compiles with `g++ -std=c++11 -Wall -Wextra` without warnings.
- All 10 scenarios print PASS based on automatic checks (not hard-coded text).
- AddressSanitizer/UBSan run of demo + performance mode reports no errors.
- Measured timings follow the expected growth (e.g. Dijkstra ≈16× when V grows 4×).

---

## Appendix A — GUI extension plan (written 2026-12-19, BEFORE implementation)

Status 2026-12-19: planned, then implemented the same day; success measures A7.1–A7.5 all met (see CHANGELOG, GUI rows). Amends nothing in sections 1–7; adds requirements R26–R29. See DECISIONS D16–D18.
Note: A6 targeted "< 220 lines" for the serve section; actual about 170 lines, `<sstream>` added as recorded in D18.

### A1. Goal
Give the planner a graphical front end so the campus can be seen and operated with the mouse (click two buildings to
see the shortest route, click a road to block it, press a button to dispatch), without using SFML, Qt or any library
the student or examiner must install.

### A2. Evidence / why this design
- Student chose "option 2" on 2026-12-19 after being offered five options (browser viewer, interactive browser viewer,
  Tkinter, raylib, Win32). Reasons given: SFML is "a headache"; wants the GUI to be efficient and simple.
- The CS221 brief requires the data structures to be student-written. A GUI that only draws and sends commands keeps
  every algorithm and structure in the C++ file, so the viva story stays: "C++ computes, the browser draws".
- Browser + Python standard library need no installation on most machines and run on Windows, Mac and Linux.

### A3. What will be built and how
| Part | File | How |
|---|---|---|
| Serve mode (back end) | `campus_evacuation_planner.cpp`, new SECTION 16 + one branch in `main()` | `./planner --serve` reads one text command per line from stdin, calls the SAME `EmergencyPlanner` methods the menu calls, and prints ONE line of JSON per command: `{ok, msg, route/visit highlights, state}`. `state` is a full snapshot (clock, locations, links, shelters, resources, incidents, allocations, event log, heap top). |
| Output capture | same file | While a command runs, `cout`'s buffer is redirected to an `ostringstream`, so the existing explanatory text (e.g. "[REJECTED] ...", route explanations) is returned unchanged in `msg`. No planner method is edited. |
| Bridge | `gui/gui_server.py` | Python standard library only (`http.server`, `subprocess`). Starts `planner --serve`, serves `viewer.html`, and forwards `POST /cmd` to the C++ process (one lock, one request at a time). |
| Viewer | `gui/viewer.html` | One self-contained file: canvas campus map, side panels (incidents, resources, shelters, allocations), toolbar buttons, event log. Pure JavaScript, no external libraries or network. |

Commands (all validated by the existing planner functions; the GUI never trusts itself):
`state`, `route A B`, `bfs S`, `dfs S`, `road U V STATUS`, `shelter_cap ID N`, `shelter_safety ID 0|1`,
`allocate_all`, `allocate B`, `register TYPE SEV POP LOC`, `dispatch`, `dispatch_all`, `complete ID`, `release ID`,
`advance MIN`, `undo`, `reload 1|2`, `check`.

### A4. Requirement table (additions)
| # | Requirement | Where |
|---|---|---|
| R26 | GUI shows the network: nodes by type, roads coloured by status, shelters with occupancy, incidents, resources, active routes | `viewer.html` |
| R27 | GUI can run the main operations through the planner, and shows every rejection text | `--serve` commands + `gui_server.py` |
| R28 | Existing behaviour unchanged: menu, `--demo`, `--perf` outputs identical to v2 | `main()` gains only an extra `--serve` branch |
| R29 | No external GUI library; GUI is optional; the CS221 deliverable still builds and runs with `g++` alone | `gui/` is separate |

### A5. Scope / out of scope
In scope: the commands above, live refresh after each command, route highlight, BFS/DFS animation order, rejection messages.
Out of scope: editing the dataset graphically, drag-and-drop layout editing, multi-user access, authentication,
running `--perf` or the 10-scenario demo from the GUI (they stay terminal tools), mobile layout.

### A6. Risks and mitigations
| Risk | Mitigation |
|---|---|
| Capturing `cout` could hide output or leave `cout` redirected after an error | Redirect and restore in one small helper (RAII-style restore at the end of every command) |
| Hand-written JSON could be malformed (quotes/newlines in names or messages) | One `jsonEscape()` function; every string goes through it; tested with a JSON parser on thousands of replies |
| Serve mode could bypass validation and corrupt state | It calls only the existing public methods; after each command in the stress test `checkConsistency()` must stay true |
| Reading a line from a closed pipe could spin forever | Loop ends on EOF; bridge kills the child on exit |
| Port already in use / Python missing | Bridge tries the next port; README documents the requirement |
| More lines in the .cpp (student asked earlier for shorter code) | Serve section kept small (target < 220 lines) and clearly marked "GUI back end – not part of the CS221 requirements" |

### A7. Success measures
1. `--demo` and the six scripted menu sessions are byte-identical to v2 (diff = empty).
2. 0 warnings (g++ C++11/17 -Wall -Wextra -pedantic, clang); ASan/UBSan clean in `--serve`.
3. Stress test: ≥ 2,000 random commands through `--serve`; every reply parses as JSON; `check` reports consistent after every command.
4. A command sequence run via `--serve` ends in the same state as the same operations run through the menu (spot-check on scenario 1: block a route edge → route avoids it).
5. The viewer loads in a real browser, shows all 26 locations and 40 roads, and a click-driven route/block/dispatch works (screenshots checked).

---

## Appendix B — 3D campus view plan (written 2026-12-19, BEFORE implementation)

Status: IMPLEMENTED and verified 2026-12-19 (results in CHANGELOG). Student request (2026-12-19, 01:12 local): "make it 3D, add basic buildings, trees, auditorium, cafe, roads, benches".
Adds requirements R30–R34. Amends R29 (see D20). The C++ file is NOT changed by this work (md5 recorded in CHANGELOG).

### B1. Goal
Show the same live campus state as a navigable 3D scene (orbit, zoom, pan) with recognisable scenery, while every
operation, rule and number still comes from the C++ planner through the existing `--serve` protocol.

### B2. Evidence / why this design
- The 2D map (Appendix A) already exposes everything needed: nodes, roads (status, load, capacity), shelters, resources,
  incidents, allocations, route and BFS/DFS order, all in one JSON snapshot. A second renderer can reuse it with no
  protocol change.
- Student asked for buildings, trees, auditorium, cafe, roads and benches. The dataset has a "Student Cafeteria" (building),
  an "Auditorium Lawn" (a shelter lawn, not a building), 12 buildings, 3 gates, 5 road junctions, 6 shelter areas and 40 roads.
- Three.js is the standard small WebGL library. Version 0.160.1 ships a single minified module (about 670 KB) that can be
  copied into the project, so nothing is installed and nothing is fetched from the internet during the demo.

### B3. What will be built and how
| Part | File | How |
|---|---|---|
| Vendored library | `gui/vendor/three.module.min.js`, `OrbitControls.js`, `BufferGeometryUtils.js`, `LICENSE-three.txt` | Copied unchanged from the npm package three@0.160.1 (MIT). Loaded through an import map. |
| 3D scene | `gui/campus3d.js` (ES module) | Static layer built once: grass ground, asphalt roads with aprons at each location, buildings, cafe, auditorium, trees, benches, lamps. Dynamic layer rebuilt on every snapshot: road status, shelters, incidents, vehicles, route, plans, BFS/DFS numbers, selection ring. |
| Bridge | `gui/gui_server.py` | New allow-listed static route: only `/campus3d.js` and files inside `/vendor/` that exist in that folder; same Host/Origin checks. |
| Viewer | `gui/viewer.html` | A "2D map / 3D campus" switch on the map; both views draw from the same `S`, selection, route and visit state; 3D clicks call the same `pickNode` / road card code. 3D is the default only if WebGL starts; otherwise the 2D map stays. |

World mapping: 2D pixel (x, y) → world (x−500, y−365) × 0.1, y up. Building height = 2.4 + population/140 (so a bigger
population is a taller building; this is data, not decoration). Styles are chosen from the location name with a generic
fallback by location type, so an unknown name still renders.

Scenery that is NOT data and is never saved or sent to C++: trees (seeded random, kept off roads and buildings), benches,
lamp posts, the auditorium building beside Auditorium Lawn, cafe terrace furniture, parked-car props. Clicking the
auditorium selects the "Auditorium Lawn" location.

Data-driven objects (must match the snapshot): road status stripe, blocked barriers, hazardous cones, congestion cars
(count grows with load/capacity), shelter tents and occupancy gauge, unsafe shelter tape, incident markers by type and
severity, one vehicle per resource (colour by type), route tube, plan tubes, BFS/DFS visit numbers, waiting counts on labels.

### B4. Requirement table (additions)
| # | Requirement | Where |
|---|---|---|
| R30 | 3D scene with buildings, cafe, auditorium, roads, trees, benches | `campus3d.js` |
| R31 | Every data-driven object in B3 reflects the live snapshot after each command | `update()` |
| R32 | Click a location or road in 3D → same card, same commands as 2D; orbit/zoom/pan camera, reset view | `campus3d.js` + `viewer.html` |
| R33 | Works with no install and no internet; falls back to the 2D map if WebGL is missing | vendored library, `try/catch` on renderer creation |
| R34 | C++ source, `--demo`, menu and `--serve` behaviour unchanged | file hash + diff |

### B5. Scope / out of scope
In scope: static scenery, dynamic layer, picking, camera, labels, 2D/3D switch, fallback.
Out of scope: editing the layout, moving people along roads as individual agents, sound, day/night cycle, VR, mobile touch
tuning beyond what OrbitControls gives, any change to the dataset or the C++ code.

### B6. Risks and mitigations
| Risk | Mitigation |
|---|---|
| Scene is slow on a weak laptop | Instanced meshes for trees, benches, lamps; shared geometries and materials; target < 400 draw calls; shadows from one light only; render loop pauses when the 3D view is hidden; measured and reported |
| Dynamic layer leaks GPU memory when rebuilt every command | Dynamic objects use shared geometries/materials from a cache; only the group is replaced; `renderer.info.memory` checked before/after 200 updates |
| Roads and buildings overlap or z-fight | Roads stop at each building apron; per-road height offsets; checked in screenshots from three camera angles |
| Clicks fire while dragging the camera | A click counts only if the pointer moved less than 5 px |
| Scenery misleads (auditorium looks like data) | Listed as scenery in B3, README and viva guide; clicking it selects the real "Auditorium Lawn" location |
| Third-party code in the project | Pinned version, MIT licence file included, files unmodified, listed in README |

### B7. Success measures
1. `md5sum campus_evacuation_planner.cpp` unchanged (37eea15d…); demo and menu diffs not needed because no C++ edit, but the earlier regression is re-run once at the end.
2. Headless Chrome (software WebGL): scene renders, 0 console errors, screenshots from 3 angles checked by eye for overlap and floating objects.
3. Data fidelity: debug counters from the page equal the snapshot: 12 buildings, 3 gates, 5 junctions, 6 shelters, 40 roads, active incident markers = WAITING + DISPATCHED incidents, 6 vehicles; after blocking a road a barrier appears on exactly that road.
4. Picking: clicking a building, a shelter, a road and the auditorium produces the expected card text; two clicks produce a route tube.
5. Resource use: draw calls and triangle count reported; no growth in geometries/textures after 200 commands.
6. Fallback: with WebGL disabled the page still works in 2D.
