# Spawn Planner

## Use the planner

1. Open a map with spawn data. Go to **Tools → Spawn Planner** and select a zone from **Map spawns**. On a BlackTek map, you can also right-click a monster or boss zone and choose **Open in Spawn Planner**.
2. To check your own area, choose **Paint an area** and drag on the map. Use **Up** and **Down** to change floors while keeping the tiles you already painted. Right-drag or turn on **Erase** to remove tiles. Choose **See area report** when you're done.
3. Open **Details** for the numbers behind the report and notes about missing data. Select a creature row to see any extra fields or tables the server supplied. **Show on map** takes you to a selected zone. If the data file defines rankings or gap checks, use the sort menu or **Spawn gaps** to compare zones.

DME gets creature names, locations, counts, and respawn times from the map and its spawn files. These are enough to inspect a zone or painted area. The optional server data file adds information such as XP, health, fighting style, or loot. You can use any subset of those or define your own fields.

## Compare spawns on the map

- In **Map overlay**, choose a field under **Color by**. Open **Filters** to narrow the zones shown. All filters must match. A mixed category uses its most common value for colour, and category filters can match any value present. Choose **Inspect on map** and click highlighted zones to see their summaries in the same panel. The panel shows the floor, colour field, and legend. Choose **Full report** for more detail, or press **Esc** to return to the overlay controls.
- Use **Add to group…** from a zone report to add it to an existing group or create a new group that includes it. Open **Planning groups** to set a purpose, add several zones by searching for a zone or creature, or fix links to zones that were renamed or removed.
- Use **Compare…** from a report to open Compare with that spawn, group, or painted area already included. Use **Add spawn or group** to search by zone, group, or creature, then click a result to add it. Each row shows one metric with the actual values side by side. If you choose **Compare to this** on a column, it becomes the pinned reference. A signed difference below another column's value tells you how far above or below the reference it is. The column's **⋯** menu lets you move it, remove it, or clear its reference status. When the data defines key metrics with `prominent`, use **All metrics** to see the rest. A painted area stays in the comparison for the current session only.

DME saves groups, the benchmark, and other saved comparison columns in `<map filename>.spawn-planner.json` beside the map. Save the map before using these saved tools. Copy the planner file with the map if you want to bring the same groups and comparisons to another computer. Planner changes are stored separately from the map and spawn files.

### Compare with your time to kill

Choose **Set kill times** in **Compare**. Enter your average **seconds per kill** for each spawn, group, or painted area you want to estimate, then press **Enter** or leave the field. The estimated kills and configured reward rates appear beside the maximum rates. Clear the field to remove that assumption. Kill times are temporary for the current planner session.

For one creature with a 60-second respawn and a 10-second kill time, the estimate is about 51 kills per hour. For a larger spawn, DME adds the rate of every slot using its respawn interval plus your kill time, then caps the total at what one player can kill in an hour. Configured hourly rewards use those same adjusted rates. The estimate assumes every enabled spawn attempt succeeds and you pull immediately and kill one creature at a time. It excludes travel and downtime. It is unavailable for unknown or irregular respawn schedules.

## Load or refresh server data

- **Open data file…** selects any local JSON file. DME remembers the selection for that saved map.
- **Server folder…** looks for `spawn_catalogue.json` or `monster_spawn_catalog.json` in the chosen folder's `data` subfolder, then in the chosen folder itself.
- Without a saved file selection, DME looks for those names beside the map. If the map sits in a folder called `world`, DME also checks that folder's parent.
- After generating an updated file, open **Server data → Reload data**. The planner reads the local file. The server can generate a fresh copy whenever its data changes, for example on startup after it has loaded the creature definitions.

## Make a data file

Save a UTF-8 JSON object, preferably as `spawn_catalogue.json`. All top-level keys are optional, and there is no version field. To add one stat, define its display label and type in `fields`, then give it a value on each matching creature in `creatures`. Use the creature's name from the map's spawn data as `spawnKey`. Matching is case-insensitive, and `aliases` can supply other names for the same creature.

This complete example adds **XP per kill** for a creature called `Cave Crawler`. It shows the average across the selected spawn and adds the metric to the sort menu.

```json
{
  "fields": [
    {
      "id": "xp",
      "label": "XP per kill",
      "type": "number",
      "summary": "average",
      "sortable": true
    }
  ],
  "creatures": [
    { "spawnKey": "Cave Crawler", "values": { "xp": 80 } }
  ]
}
```

See the [complete example data file](examples/spawn-catalogue.json) for numeric and category fields, a drop table with nested entries, a calculation, and a category rule. Use a creature name that already appears on your map when trying the example.

## File structure

| Key | Purpose |
| --- | --- |
| `fields` | Optional ordered list describing the columns or values you want DME to show. |
| `creatures` | Optional list of catalogue records. Each provided record needs a unique `spawnKey`. Optional `name` sets the display name, `aliases` supplies additional lookup names, and `values` maps field IDs to values. |
| `categories` | Optional ordered list of naming rules for hunts. Each rule has a `label` and an `all` list of conditions. The first match supplies the label and can provide a `description` for the selected hunt report. |
| `coverageLabel` | Optional label for the list of catalogue creatures with no configured spawn. Set `excludeFromCoverage` to `true` on a creature to leave it out of coverage comparisons. |
| `notes` | Optional list of plain text notes shown in report details. |

Each key in `values` must match a declared field ID. Creature names and aliases must identify one creature each. Omit a value or use `null` when it is unknown. Use `0` when you know the value is zero. DME leaves an unmatched creature on the map report and shows that its stats are missing.

## Field declarations

Each declared field has a unique `id`, a display `label`, and a `type`. The ID can be any unique identifier allowed by the schema and is used to look up values and refer to the field in rules.

| Type | Accepted value | Hunt summary |
| --- | --- | --- |
| `number` | JSON number | `average` or `sum`, weighted by configured spawn counts and alternatives. |
| `category` | String or list of strings | `mix` counts the representation of each value and identifies the most represented value. |
| `text` | String | Displayed on the creature's row. |
| `table` | List of row objects | Opens when you select a creature. Set `columns` to an ordered list of objects with unique `id` values and display `label`s. Use those IDs as keys in each row. A row can have a `children` list for nested entries such as items inside a container. |

Optional field settings include `detailLabel`, `unit`, `decimals` and `details`. A field with `details: true` appears under Details. Add `sortable: true` to a field with a hunt summary to offer a ranking. `sortDirection` defaults to `"desc"` and also accepts `"asc"`. Use `order` on a category field to define values from lowest to highest. Add `coverage: { "label": "…" }` to count zones using each value. Numeric coverage accepts a positive `bandSize`, an optional `bandStart` and `integerBands: true` for inclusive integer labels such as 1–25.

### Data needed for each result

| To show | Supply |
| --- | --- |
| XP, health, or another stat | A `number` field and a numeric value for each creature. Use `summary: "average"` for a value per creature or `"sum"` for the total across a spawn. |
| Fighting style or another group | A `category` field and a string or list of strings per creature. Use `summary: "mix"` to show how common each one is in a spawn. |
| Loot drops | A `table` field. Define the columns you want, such as item, amount, and drop chance, and supply one row per drop. If you want to compare gold per kill, supply that estimate as a separate numeric field. DME displays the drop table as supplied. |
| Max kills per hour | The map's spawn slots and respawn intervals. The planner shows this in reports and Compare without a server export. |
| Maximum reward per hour | Set `hourly: true` on a numeric field that gives the reward per creature. DME uses the map's eligible respawn timings and assumes each spawn is cleared as soon as it returns. Use `hourlyLabel` to name the result. |
| Reward per health point or per area | Supply the reward and, for a health comparison, the creature's health. For an area comparison, DME counts walkable tiles using the map and its loaded item data. Define the calculation as a ratio. |
| A score or spawn label | Define the score inputs with `derived`, or use `categories` to label spawns based on the fields you already supply. Both are optional. |
| Spawn gaps | Give a field a `coverage` label to compare how often it appears. Set `coverageLabel` to list creatures from your file that have no spawn on the map. |

## Derived metrics

A `number` field can declare `derived` in place of `summary` and creature values. Declare its input fields earlier in `fields`. Add `sortable: true` to offer a ranking, `prominent: true` to move it near the top, and `description` to explain it in the report.

| Operation | How to use it |
| --- | --- |
| `ratio` | Set `numerator` and `denominator` to input references. `scale` is a positive multiplier and defaults to 1. The denominator can use `{ "geometry": "walkableTiles" }`. |
| `weightedMedianIndex` | Set `inputs` to an array of `{ "field": "fieldId", "weight": 1 }` objects with distinct fields and positive weights. DME divides each value by its median among mapped zones with complete, positive values for that input. It takes the weighted mean of the resulting ratios and multiplies it by 100. Painted areas use the same reference. |

A ratio reference uses `{ "field": "fieldId", "source": "total" }` for the weighted sum across the roster, `"hourly"` for the estimated maximum per hour, or `"summary"` for the displayed numeric summary or an earlier derived value. Weighted index inputs must be summaries or ratios that can be calculated before the index baseline exists. Derived metrics are blank when an input is unavailable, when the denominator is invalid, or when an index input lacks a positive reference. Walkable tile counts use the map's ground and blocking item metadata across the zone or the painted tiles on every selected floor. A zone defined by explicit positions uses those positions as its footprint. Tiles with unknown item IDs are excluded.

Use `{ "roster": "respawnsPerHour" }` as either ratio input to reuse the map's kill-rate estimate. For example, this field compares kill rates across differently sized zones. It needs no per-creature values.

```json
{
  "id": "killsPerHourDensity",
  "type": "number",
  "label": "Max kills per hour per 100 walkable tiles",
  "decimals": 1,
  "sortable": true,
  "derived": {
    "op": "ratio",
    "numerator": { "roster": "respawnsPerHour" },
    "denominator": { "geometry": "walkableTiles" },
    "scale": 100
  }
}
```

The estimate adds up each enabled slot's rate of 3,600 divided by its respawn interval in seconds. A slot that chooses between creatures still contributes one slot's worth of kills at the configured interval. DME assumes every enabled attempt succeeds and each creature is killed immediately. The estimate is unavailable when the selected spawns lack a known, steady schedule.

```json
{
  "id": "suppliesPerArea",
  "type": "number",
  "label": "Supplies per 100 walkable tiles",
  "sortable": true,
  "derived": {
    "op": "ratio",
    "numerator": { "field": "supplies", "source": "total" },
    "denominator": { "geometry": "walkableTiles" },
    "scale": 100
  }
}
```

## Hunt categories

A condition references a declared field ID whose value has a hunt summary. Use an operation such as `gte` with a literal `value`. For example, `{"field":"crew","op":"gte","value":3}` matches hunts whose configured average crew is at least 3. Available comparison operators are `lt`, `lte`, `gt`, `gte`, `eq` and `neq`. Use `exists` or `missing` to test whether a summary value is available. Numeric conditions can instead use `compareTo: "median"` to compare with the map. Specify a numeric `peerField`, a positive `peerBandSize` and an optional `peerBandStart` to compare within its band. DME uses the map-wide median when it has no median for that band.

These definitions apply to both mapped zones and painted areas. A missing value does not become a zero for aggregation, ranking, or comparisons.

Use the label to name the outcome and the optional plain-text `description` to explain the comparison. For example, “Lots of supplies” can have the description “Drops more supplies than a typical spawn on this map.”

## If data is missing

- If a creature appears without stats, check its `spawnKey` or `aliases` against the map. Also check that each key under `values` matches the ID in `fields`.
- If the hourly result is blank, check that the zone has a supported, steady respawn schedule and every creature in that calculation has a value. If a score is blank, check that its input fields and the map's comparison data are available.
- If the file fails to load, check the error in the planner. When your exporter fixes the file, use **Reload data** or select the corrected file with **Open data file**.

## Sharing

Anyone with the JSON file can read the exact data you put in it. If you're sharing it, you can leave sensitive values out or use broader categories. The map's spawn files separately contain spawn names, locations, and respawn times.
