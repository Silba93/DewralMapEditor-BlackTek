# Spawn Planner handoff

## Checkpoint · 30 November 2026

The goal is to compare existing hunts in the map editor and spot gaps for future spawns. A hunt can be an existing BlackTek spawn zone or a temporary area painted across multiple floors. Use the live server's monster levels, fighting styles, XP, and loot. Keep estimates distinct from measured hunt performance.

Work is in two local checkouts under `C:/Users/hypo_/Documents/GitHub`. Inspect both working trees, including untracked files, when resuming.

| Checkout | Starting revision | Main changes |
| --- | --- | --- |
| `DewralMapEditor-BlackTek` | `9547a78` | `editor/core/spawnplanner.*` owns the catalogue and current map. `spawnanalysisrosters.*` extracts zone and painted-area rosters. `spawncatalogue.*` evaluates server-defined fields, rules and coverage. `editor/qml/dialogs/SpawnPlannerDialog.qml` is the UI. `editor/map/mapview*` and `maprhiview.cpp` handle painting and preview. |
| `Bygone-Illusion-BlackTek` | `940a617` | `data/scripts/globalevents/monster_spawn_catalog_export.lua` exports `data/monster_spawn_catalog.json` from the registered MonsterTypes at startup. Check the companion loot valuation helper and its existing Hunting Analyzer caller. |

## Verified in this session

- The editor QML files parsed with the installed Qt `qmlformat`. Qt 6.10.2 `qmltestrunner` passed all three planner cases with the mock Backend and software Qt Quick. Use `-platform windows -import tests/qml/imports -input tests/qml/tst_spawn_planner.qml` with the vcpkg kit under `build-vs2026`.
- Lua syntax checks passed. A temporary Lua fixture used the server's own JSON encoder with mocked game bindings and checked a first export, a replacement, a failed rename with restoration, and refusal to replace a valid export with an empty registry. It also registered an NPC price through the existing shop module, loaded that module again, and verified that the exporter kept the price.
- Both checkout diffs passed `git diff --check`. Changes remain in the local working trees.
- The current Bygone TOML files contain 833 monster zones and four boss zones. Use `ConvertedSpawn_z7_10` as a reference during runtime verification. It contains eight Dwarf Smiths and four Dwarf Warriors with 30-second configured intervals.

## Resume here

- Interactive native planner checks and a real server export are pending. Keep server startup and deployment within the authorized environment.
- During native UI verification, paint and erase on floors 7 and 8, switch and reload maps, and confirm that the analysis overlay and normal editing behave correctly. Compare a full zone with a partly painted zone.
- Run a real export on an authorized BlackTek server instance. Confirm the number of monster definitions, levels and roles, and vendor price availability after NPC startup. Inspect one uncommon item with no NPC price and one weighted or event-driven zone.
- Compare the same JSON in the editor and verify that the Gaps page orders the least represented bands and styles first. Valued loot uses base drop tables, currency and NPC prices. Radiant bonuses, market prices, and actual player clear rates are outside these estimates.
- When both sides are ready, use **Tools → Spawn Planner**. The editor detects the default export next to `data/world`. For a map stored elsewhere, choose **Load server export** and select the local JSON copy.

## Resume check · 30 November 2026

The working trees still contain the editor and server changes. The QML fixture and the Lua syntax and export fixtures passed again. The server checkout has no generated `data/monster_spawn_catalog.json` yet.

The Visual Studio 2026 Release build in `build-vs2026` produced `dist/DME.exe`. Both native planner tests passed, along with editor startup, document tabs, editor shutdown and the tilemap generator dialog smokes. The rebuild simplified the lazy planner dialog wiring and fixed the C++ declaration used by Qt's generated type registration. The same tests passed with the default QML cache settings after those changes. The separate `search_results_sidebar` smoke failed on the feature build and on clean `9547a78`.

The existing Hunting Analyzer regression passed with the shared loot valuation helper. The standalone NPC regression fixture stopped in its setup or bank test with missing engine bindings. Source review and the focused pricing fixture confirmed the existing guarded shop tables persist, so the exporter uses those directly.

## UI redesign

The source now has a searchable, sortable hunt browser with a separate Coverage page. Monster loot expands on demand. Painting and Show on map switch to compact controls that leave the map visible. The mock Qt Quick tests cover the new controls, keyboard return from painting, coverage filters, and the report at a smaller size. The Release executable predates the redesign and needs a separate authorized rebuild for native verification.

The Tools menu loads the planner through a zero-sized host. The dialog now uses the editor overlay for sizing and placement and draws a solid theme-colored frame. The test reproduces this loader path and checks opening and reopening in both themes. The compact report shows average level, XP and valued gold per kill first. Hourly ceilings and diagnostics open through **Details**. Nested loot shows its overall drop chance, including the parent container roll.

## Configurable catalogue

DME now reads the [version 2 catalogue format](spawn-catalogue.md). Current Bygone BlackTek exports this format on startup. The previous format was retired at the user's request. A fictional example is included for other server owners. Gameplay labels and classification rules are supplied by each server's export.

The Qt Quick tests passed for a custom ordered category, missing fields, map-only rosters, painted areas and nested tables. The isolated Lua exporter fixture passed with the server JSON encoder and NPC valuation helper. It checked configured Bygone fields, nested drop chances and file replacement and retention. The Hunting Analyzer regression passed. The native executable and C++ tests still need an authorized rebuild, and the integration still needs a live Bygone startup export.

Catalogue selections now belong to the saved map. Switching maps or replacing the open file clears the previous catalogue and invalidates outstanding load results. During native testing, switch between maps from two servers while one catalogue is loading, then check that each map shows its own fields and that a map with no associated catalogue shows its roster alone.

## XP and gold comparison

- The Bygone startup exporter provides HP and configured incoming DPS. Its JSON defines XP and valued gold per HP, XP density, and hourly XP and valued gold per 100 walkable tiles. Both potential scores use equal weights for reward per HP and hourly reward density. A score of 100 corresponds to the map median on both inputs. Painted areas use the baseline from mapped zones.
- The planner reads the same optional `derived` definitions from any server catalogue. Sort by either potential score and expand **Details** for the inputs. **Server folder** locates the export locally and saves that choice for the current map. The schema and sharing guidance are in the [catalogue guide](spawn-catalogue.md).
- Qt Quick mock verification passed with 16 results, including the generic prominent-score sort and report details. The isolated Lua fixture passed for HP, configured DPS, score definitions, nested loot and export replacement. Lua syntax and the Hunting Analyzer tracker regression also passed.
- Native verification is pending an explicitly requested rebuild. The local Bygone JSON is version 2 with 5,484 records and predates both score definitions. Run `spawn_analysis_report_test` and `spawn_analysis_rosters_test`, then load a fresh startup export and compare `ConvertedSpawn_z7_10` against a matching painted footprint. Test over several floors, edit one ground or blocking item, and confirm the score updates. Confirm the server-folder picker loads a current export and retains the previous report if the chosen folder has none.
