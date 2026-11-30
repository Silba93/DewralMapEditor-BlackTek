# Spawn Planner catalogue

DME reads spawn locations, names and schedules from the open map and its spawn data. A server can supply a version 2 JSON catalogue to add its own fields, rankings and categories. You can open the planner without a catalogue and still inspect zones and painted areas.

1. Generate a UTF-8 JSON file from your server data. Start with the [fictional catalogue](examples/spawn-catalogue.json).
2. Use the names from your server's spawn files as each creature's `spawnKey`. Add aliases for any other names the map uses for the same creature.
3. Open the map in DME and go to **Tools → Spawn Planner**. Choose **Server folder…** for a local server checkout or its `data` folder. Use **Load export…** to pick a JSON file directly. DME remembers your choice for that saved map. It looks for `spawn_catalogue.json` or `monster_spawn_catalog.json` beside the map and in the parent directory when the map is in `world`. The folder picker checks `data` and then the selected folder for those filenames.

## File structure

| Key | Purpose |
| --- | --- |
| `schemaVersion` | Set to `2`. |
| `fields` | Optional ordered list describing the columns or values you want DME to show. |
| `creatures` | Optional list of catalogue records. Each provided record needs a unique `spawnKey`. Optional `name` sets the display name, `aliases` supplies additional lookup names, and `values` maps field IDs to values. |
| `categories` | Optional ordered list of naming rules for hunts. Each rule has a `label` and an `all` list of conditions. The first matching rule supplies the hunt label. |
| `coverageLabel` | Optional label for the list of catalogue creatures with no configured spawn. Set `excludeFromCoverage` to `true` on a creature to leave it out of coverage comparisons. |
| `notes` | Optional list of plain text notes shown in report details. |

Creature keys and aliases match case-insensitively. A missing or null field value is unknown. An explicit numeric zero is a known value.

## Field declarations

Each declared field has a unique `id`, a display `label`, and a `type`. The ID can be any unique identifier allowed by the schema and is used to look up values and refer to the field in rules.

| Type | Accepted value | Hunt summary |
| --- | --- | --- |
| `number` | JSON number | `average` or `sum`, weighted by configured spawn counts and alternatives. |
| `category` | String or list of strings | `mix` counts the representation of each value and identifies the most represented value. |
| `text` | String | Displayed on the creature's row. |
| `table` | List of row objects | Opens on demand for a creature. Set `columns` to an ordered list of objects with `id` and `label`. A row can have a `children` list for nested entries. |

Optional field settings include `detailLabel`, `unit`, `decimals` and `details`. A field with `details: true` appears under Details. Add `sortable: true` to a field with a hunt summary to offer a ranking. `sortDirection` defaults to `"desc"` and also accepts `"asc"`. Use `order` on a category field to define values from lowest to highest. Add `coverage: { "label": "…" }` to count zones using each value. Numeric coverage accepts a positive `bandSize`, an optional `bandStart` and `integerBands: true` for inclusive integer labels such as 1–25.

Use `hourly: true` on an appropriate numeric field to estimate its total per hour from the map's configured respawn intervals. Supply `hourlyLabel` to name that estimate. Hourly totals are only available when spawn timing and the necessary values are known. They assume each eligible slot is cleared as soon as it refills.

## Derived metrics

A `number` field can declare `derived` in place of `summary` and creature values. Declare its input fields earlier in `fields`. Add `sortable: true` to offer a ranking, `prominent: true` to move it near the top, and `description` to explain it in the report.

| Operation | How to use it |
| --- | --- |
| `ratio` | Set `numerator` and `denominator` to input references. `scale` is a positive multiplier and defaults to 1. The denominator can use `{ "geometry": "walkableTiles" }`. |
| `weightedMedianIndex` | Set `inputs` to an array of `{ "field": "fieldId", "weight": 1 }` objects with distinct fields and positive weights. DME divides each value by its median among mapped zones with complete, positive values for that input. It takes the weighted mean of the resulting ratios and multiplies it by 100. Painted areas use the same reference. |

A ratio reference uses `{ "field": "fieldId", "source": "total" }` for the weighted sum across the roster, `"hourly"` for the configured hourly ceiling, or `"summary"` for the displayed numeric summary or an earlier derived value. Weighted index inputs must be summaries or ratios that can be calculated before the index baseline exists. Derived metrics are blank when an input is unavailable, when the denominator is invalid, or when an index input lacks a positive reference. Walkable tile counts use the map's ground and blocking item metadata across the zone or the painted tiles on every selected floor. A zone defined by explicit positions uses those positions as its footprint. Tiles with unknown item IDs are excluded.

```json
{
  "id": "creditDensity",
  "type": "number",
  "label": "Credits / 100 walkable tiles",
  "sortable": true,
  "derived": {
    "op": "ratio",
    "numerator": { "field": "credit", "source": "total" },
    "denominator": { "geometry": "walkableTiles" },
    "scale": 100
  }
}
```

## Bygone scores

Bygone's startup export configures **XP potential** and **Gold potential**. Use the sort menu to compare existing zones, or paint an area and read its scores against the same map reference. Each score puts equal weight on reward per monster HP and hourly reward per 100 walkable tiles. A hunt at the map median on both inputs scores 100. Expand **Details** for the ratios, densities, average HP and configured incoming DPS. Gold uses known loot sell values before supply costs. DPS comes from configured attacks, and the hourly inputs assume immediate clears after respawn.

## Hunt categories

A condition references a declared field ID whose value has a hunt summary. Use an operation such as `gte` with a literal `value`. For example, `{"field":"crew","op":"gte","value":3}` matches hunts whose configured average crew is at least 3. Available comparison operators are `lt`, `lte`, `gt`, `gte`, `eq` and `neq`. Use `exists` or `missing` to test whether a summary value is available. Numeric conditions can instead use `compareTo: "median"` to compare with the map. Specify a numeric `peerField`, a positive `peerBandSize` and an optional `peerBandStart` to compare within its band. DME uses the map-wide median when it has no median for that band.

These definitions apply to both mapped zones and painted areas. A missing value does not become a zero for aggregation, ranking, or comparisons.

## Sharing

A public editor release can ship this guide and fictional example. Keep your actual catalogue private if it contains balance data you do not want to distribute. A separate collaborator catalogue can omit sensitive fields or replace exact values with broader categories. The map's spawn files independently contain spawn names, locations and timers.
