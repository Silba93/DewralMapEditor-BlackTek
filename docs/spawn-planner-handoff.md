# Spawn Planner handoff

## Source and tests

| Area | Files |
| --- | --- |
| Map and server data selection | `editor/core/spawnplanner.*` |
| Zone and painted-area creature lists | `editor/core/spawnanalysisrosters.*` |
| Fields, categories, scores, and spawn gaps | `editor/core/spawncatalogue.*` |
| Groups, comparisons, and per-map persistence | `editor/core/spawnplanner.*` and `editor/core/spawnplannerstore.*` |
| Overlay colors and filters | `editor/core/spawnplanneroverlay.*` |
| Planner window | `editor/qml/dialogs/SpawnPlannerDialog.qml` |
| Right-click shortcut and painting | `editor/map/mapview*`, `editor/map/maprhiview.cpp`, and `editor/qml/components/MapWorkspace.qml` |
| User instructions and sample data | [Spawn Planner guide](spawn-catalogue.md) and [example JSON](examples/spawn-catalogue.json) |

DME loads server data from a local JSON file. Each exporter supplies its own names, fields, rules, and scores. Paint and erase stay in the editor and can span floors.

## Verified so far

- Qt Quick tests with a mock backend covered opening the planner, custom fields, missing values, right-click selection, long text at different window sizes, and nested loot. Run `qmltestrunner -platform windows -import tests/qml/imports -input tests/qml/tst_spawn_planner.qml` with the installed Qt kit.
- A separate Lua exporter fixture used mocked game bindings with a real JSON encoder and verified first export, replacement, rollback after a failed rename, and retention of the last valid file on an empty registry. The fixture also checked price lookup and nested drop chances.
- The earlier native Release build passed both planner tests and the editor startup, document tab, shutdown, and tilemap generator smokes. The search results sidebar smoke failed on both the feature build and its starting revision. That build predates the later planner UI and file changes.

## Next native check

On Windows, the current Release executable reproduced an access violation when creating the first smoke-test document. With `QML_DISK_CACHE=aot-bytecode,qmlc`, the startup, document, and editor shutdown smokes passed. The editor source now sets that default on Windows. After a rebuild, rerun the same smokes with the environment variable unset to verify the new default.

1. After an authorized rebuild, run `spawn_analysis_report_test` and `spawn_analysis_rosters_test`. Open the planner through **Tools** and by right-clicking a BlackTek monster or boss zone. Verify selection when a world zone overlaps it and when the spawn zone is empty.
2. Load a fresh export. Check **Server folder**, **Open data file**, and **Reload data**. A failed load should leave the previous report in place. Switch from one map to another while loading a file and verify each map only shows its own data.
3. Compare a full zone with the same tiles painted across floors. Paint and erase on two floors, then edit a blocking item and check that walkable tile counts update. Check one weighted spawn and one spawn without a fixed respawn schedule.
4. Open a long loot table and the **Details** and **Spawn gaps** views at both normal and narrow widths. Check keyboard navigation, both editor themes, and the compact map controls.

## Map overlays, groups, and comparison

The approved work adds all three inspection tools in one release. Save groups and comparisons in `<map filename>.spawn-planner.json`. Groups link to current map zones. Compare keeps one benchmark pinned while scrolling through other columns, with the current painted area available as a temporary column. Overlay fields and filters use the server data. Spawn drafts and player build estimates are outside this work.

Implementation checkpoints

- [x] Implement sidecar persistence, missing links and relinking, and unioned group area across floors.
- [x] Implement group editing, benchmark comparison with frozen labels, and live painted-area comparison.
- [x] Implement overlay rendering, its legend, combined filters, and a click-to-inspect mode.
- [x] Run the Qt Quick suites with mock backends. Spawn Planner passed 25 checks, BlackTek zones passed 8, and zone labels passed 8. Planner QML parsing, the example JSON, and `git diff --check` passed.
- [ ] After an authorized rebuild, run `spawn_planner_store_test`, `spawn_planner_overlay_test`, and the two spawn analysis tests. They cover sidecar isolation and validation, overlay rules, and overlapping zone area.
- [ ] Verify native behavior on a multi-floor map. Check that overlays redraw on floor changes and that inspecting a zone leaves the map dirty state unchanged. Reopen a saved map to check its groups and pinned comparison. Switch maps and use Save As to check sidecar isolation, and check that a removed zone can be relinked. Check that an existing painted-area column follows subsequent paint and erase actions.

## Usability follow-up

- [x] Add the current zone to an existing or new group directly from its report.
- [x] Open Compare with the current report already included. Search by zone, group, or creature, pin from a column heading, and return to the original zone search or group.
- [x] Keep the overlay inspection panel open across clicks. Show the floor, selected field, legend, and a short summary with a link to the full report.
- [x] Run the mock-backed suites. Spawn Planner passed 27 checks, BlackTek zones passed 8, and zone labels passed 8.
- [ ] Verify the new workflows in the native editor after an authorized rebuild.

## Comparison redesign

- [x] Use a searchable picker and a side-by-side table with a fixed reference column. Show actual values, signed differences, missing data, and partial data. Keep column actions in a menu and provide an All metrics view when the server defines key metrics.
- [x] Check the comparison in mock renders at 930 px in Fluent and 620 px in Tibia UI. The Spawn Planner suite covers aligned scrolling, choosing a reference, clearing it from the column menu, the metrics toggle, and missing values.
- [ ] After an authorized rebuild, verify on a saved map that clearing or changing the reference keeps the old column and that the comparison restores on reopen.

## Respawn rates

- [x] Add **Max kills per hour** to zone, painted-area, and group reports and to Compare. It uses the map's schedule and works without a creature catalogue.
- [x] Document `{ "roster": "respawnsPerHour" }` as a JSON ratio input. Missing schedules and groups with unresolved members leave the rate unavailable.
- [ ] After an authorized rebuild, run `spawn_analysis_report_test` and verify the estimate on a fixed spawn with weighted alternatives and on a painted area crossing floors.

## Time-to-kill estimates

- [x] Add an optional seconds-per-kill input to each comparison column. Keep maximum rates in the table alongside estimates.
- [x] Verify entry by keyboard, a focus change, and clearing the field with the mock QML backend.
- [ ] After an authorized rebuild, run the native report tests. Verify 60-second respawns with 10-second kills, the solo cap on a dense spawn, and distinct reward rates across several respawn timers.
