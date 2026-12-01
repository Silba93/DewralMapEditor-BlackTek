#include "spawncatalogue.h"

#include <QCoreApplication>
#include <QDebug>
#include <QFile>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <cmath>
#include <cstdlib>
#include <utility>

namespace {

void expect(bool condition, const char *message)
{
    if (condition) return;
    qCritical().noquote() << message;
    std::exit(EXIT_FAILURE);
}

SpawnAnalysisRosters::Monster placement(const QString &name, int floor = 7)
{
    SpawnAnalysisRosters::Monster monster;
    monster.name = name;
    monster.hasPosition = true;
    monster.position = {100, 100, floor};
    monster.intervalSeconds = 60;
    return monster;
}

SpawnAnalysisRosters::Roster zone(const QString &name, QVector<SpawnAnalysisRosters::Monster> entries)
{
    SpawnAnalysisRosters::Roster roster;
    roster.key = name;
    roster.name = name;
    roster.monsters = std::move(entries);
    roster.placementKnown = true;
    roster.supportsSteadyRateProxy = true;
    return roster;
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryDir fixture;
    expect(fixture.isValid(), "Create an isolated fixture");

    const auto survey = zone(QStringLiteral("Survey"), {placement(QStringLiteral("Tin Lookout"))});
    SpawnCatalogue catalogue;
    const auto withoutCatalogue = catalogue.analyzeRoster(survey);
    expect(catalogue.fields().isEmpty()
           && withoutCatalogue.value("monsters").toList().size() == 1
           && withoutCatalogue.value("respawnsPerHour").toDouble() == 60.0,
           "Keep the roster available without a catalogue");

    const QByteArray definition = R"json({
      "fields": [
        {"id":"supplies","label":"Supplies dropped","type":"number","summary":"average","hourly":true,"sortable":true},
        {"id":"health","label":"Health","type":"number","summary":"average","hourly":true,"sortable":true},
        {"id":"suppliesPerHealth","label":"Supplies per hit point","type":"number","sortable":true,
         "derived":{"op":"ratio","numerator":{"field":"supplies","source":"total"},
                    "denominator":{"field":"health","source":"total"}}},
        {"id":"hourlyRatio","label":"Hourly ratio","type":"number",
         "derived":{"op":"ratio","numerator":{"field":"supplies","source":"hourly"},
                    "denominator":{"field":"health","source":"hourly"}}},
        {"id":"suppliesPerRespawn","label":"Supplies per respawn","type":"number",
         "derived":{"op":"ratio","numerator":{"field":"supplies","source":"hourly"},
                    "denominator":{"roster":"respawnsPerHour"}}},
        {"id":"respawnsPerArea","label":"Respawns per area","type":"number",
         "derived":{"op":"ratio","numerator":{"roster":"respawnsPerHour"},
                    "denominator":{"geometry":"walkableTiles"}}},
        {"id":"density","label":"Supplies per area","type":"number",
         "derived":{"op":"ratio","numerator":{"field":"supplies","source":"total"},
                    "denominator":{"geometry":"walkableTiles"}}},
        {"id":"index","label":"Output index","type":"number","sortable":true,
         "derived":{"op":"weightedMedianIndex","inputs":[{"field":"supplies","weight":1},
                    {"field":"suppliesPerHealth","weight":2}]}},
        {"id":"crew","label":"Crew size","type":"number","summary":"average",
         "coverage":{"label":"Crew sizes","bandSize":2,"bandStart":1,"integerBands":true}},
        {"id":"response","label":"Patrol response","type":"category","summary":"mix","sortable":true,
         "order":["Watch","Pursue"],"coverage":{"label":"Patrol responses"}},
        {"id":"materials","label":"Materials","type":"table","columns":[{"id":"label","label":"Material"}]}
      ],
      "creatures": [
        {"spawnKey":"Tin Lookout","values":{"supplies":0,"health":0,"crew":1,"response":"Watch"}},
        {"spawnKey":"courier","name":"Copper Courier","aliases":["Patrol Scout"],
         "values":{"supplies":8,"health":2,"crew":1,"response":"Pursue",
                   "materials":[{"label":"Crate","children":[{"label":"Lens"}]}]}},
        {"spawnKey":"Far Guard","values":{"supplies":50,"health":10,"crew":4,"response":"Pursue"}},
        {"spawnKey":"Unplaced","values":{"supplies":null,"health":null,"response":"Pursue"}},
        {"spawnKey":"Temporary","excludeFromCoverage":true,"values":{"response":"Other"}}
      ],
      "categories":[
        {"label":"Above peers","description":"Drops more supplies than other spawns for a similar crew size.","all":[{"field":"supplies","op":"gt","compareTo":"median",
                                      "peerField":"crew","peerBandSize":2,"peerBandStart":1}]},
        {"label":"No survey reward","all":[{"field":"supplies","op":"eq","value":0}]}
      ],
      "coverageLabel":"Unplaced creatures",
      "notes":["Fixture note"]
    })json";
    QFile input(fixture.filePath(QStringLiteral("catalogue.json")));
    expect(input.open(QIODevice::WriteOnly) && input.write(definition) == definition.size() && input.flush(),
           "Save a fixture without server-specific fields");
    input.close();
    QString error;
    expect(catalogue.loadFile(input.fileName(), &error), "Load a generic catalogue");
    expect(catalogue.fields().size() == 11 && catalogue.coverageLabel() == QStringLiteral("Unplaced creatures"),
           "Expose the catalogue's declarations");

    auto watched = placement(QStringLiteral("Tin Lookout"));
    auto chased = placement(QStringLiteral("Patrol Scout"), 8);
    watched.weight = 75;
    chased.weight = 25;
    for (auto *monster : {&watched, &chased}) {
        monster->choiceGroup = QStringLiteral("slot");
        monster->weightedChoice = true;
    }
    auto mixed = zone(QStringLiteral("Mixed"), {watched, chased});
    mixed.walkableTileCount = 8;
    const auto pursuit = zone(QStringLiteral("Pursuit"), {placement(QStringLiteral("Patrol Scout"))});
    const auto distant = zone(QStringLiteral("Distant"), {placement(QStringLiteral("Far Guard"))});
    expect(!catalogue.analyzeRoster(pursuit).value("fields").toMap().contains("index"),
           "Withhold normalized indexes before zone baselines exist");
    expect(!catalogue.analyzeRoster(distant).value("fields").toMap().contains("density"),
           "Withhold density when walkable geometry is unavailable");
    catalogue.buildBaseline({survey, pursuit, distant});
    expect(catalogue.zoneSummaries().size() == 3, "Publish all map zones");
    const auto pursuitReport = catalogue.analyzeRoster(pursuit);
    expect(pursuitReport.value("identity").toString() == QStringLiteral("Above peers"),
           "Use the declared peer band when comparing against the median");
    expect(pursuitReport.value("identityDescription").toString()
               == QStringLiteral("Drops more supplies than other spawns for a similar crew size."),
           "Expose the matching category's optional explanation on the roster");
    const auto surveyReport = catalogue.analyzeRoster(survey);
    expect(surveyReport.value("identity").toString() == QStringLiteral("No survey reward"),
           "Evaluate a rule against a known zero");
    expect(!surveyReport.contains("identityDescription"),
           "Keep a category explanation optional");
    bool overviewHasDescription = false;
    for (const auto &row : catalogue.zoneSummaries()) {
        const auto overview = row.toMap();
        if (overview.value("name").toString() == QStringLiteral("Pursuit"))
            overviewHasDescription = overview.value("identityDescription").toString()
                == QStringLiteral("Drops more supplies than other spawns for a similar crew size.");
    }
    expect(overviewHasDescription, "Publish the category explanation in zone overview rows");
    const auto zero = catalogue.analyzeRoster(survey).value("fields").toMap();
    expect(!zero.contains("suppliesPerHealth") && !zero.contains("hourlyRatio")
           && zero.contains("suppliesPerRespawn")
           && zero.value("suppliesPerRespawn").toDouble() == 0.0,
           "Omit ratios whose denominator is zero");

    const auto report = catalogue.analyzeRoster(mixed);
    const auto area = catalogue.analyzeRoster(mixed, true);
    const auto values = report.value("fields").toMap();
    expect(values.value("supplies").toDouble() == 2.0
           && values.value("response").toString() == QStringLiteral("Watch"),
           "Weight alternative creatures as one slot and report the dominant category");
    expect(!values.contains("level") && !values.contains("experience"),
           "Use only declared fields");
    expect(area.value("fields").toMap() == values && area.value("isArea").toBool(),
           "Use the same evaluator for painted areas");
    expect(values.value("suppliesPerHealth").toDouble() == 4.0
           && values.value("hourlyRatio").toDouble() == 4.0
           && values.value("suppliesPerRespawn").toDouble() == 2.0
           && values.value("respawnsPerArea").toDouble() == 7.5
           && values.value("density").toDouble() == 0.25,
           "Evaluate field-to-rate, rate-to-area, hourly, total, and walkable-tile ratios");
    expect(report.value("respawnsPerHour").toDouble() == 60.0,
           "Count weighted alternatives as one spawn slot when estimating maximum respawns per hour");
    expect(report.value("walkableTileCount").toLongLong() == 8,
           "Expose available walkable area geometry to the report");
    const double expectedIndex = 100.0 * (2.0 / 29.0 + 2.0 * (4.0 / 4.5)) / 3.0;
    expect(std::abs(values.value("index").toDouble() - expectedIndex) < 1e-9,
           "Weight the painted area's outputs against positive mapped-zone medians");
    expect(report.value("hourly").toMap().value("supplies").toDouble() == 120.0,
           "Calculate requested interval-based estimates");
    const auto pacedMixed = catalogue.analyzeRosterForComparison(mixed, false, 10.0);
    const double oneSlotPace = 3600.0 / 70.0;
    expect(std::abs(pacedMixed.value("estimatedRespawnsPerHour").toDouble() - oneSlotPace) < 1e-9
           && std::abs(pacedMixed.value("estimatedHourly").toMap().value("supplies").toDouble()
                       - 2.0 * oneSlotPace) < 1e-9,
           "Estimate kills and hourly reward from the same respawn interval plus kill time");
    auto twoSlotRoster = zone(QStringLiteral("Two different rewards"),
        {placement(QStringLiteral("Tin Lookout")), placement(QStringLiteral("Patrol Scout"))});
    twoSlotRoster.monsters[1].intervalSeconds = 120;
    const auto twoSlotPace = catalogue.analyzeRosterForComparison(twoSlotRoster, false, 10.0);
    const double slowerSlotPace = 3600.0 / 130.0;
    expect(std::abs(twoSlotPace.value("estimatedRespawnsPerHour").toDouble()
                    - (oneSlotPace + slowerSlotPace)) < 1e-9
           && std::abs(twoSlotPace.value("estimatedHourly").toMap().value("supplies").toDouble()
                       - 8.0 * slowerSlotPace) < 1e-9
           && twoSlotPace.value("respawnsPerHour").toDouble() == 90.0
           && twoSlotPace.value("hourly").toMap().value("supplies").toDouble() == 240.0,
           "Sum different creature rewards using each adjusted slot rate");
    const auto slowerPace = catalogue.analyzeRosterForComparison(mixed, false, 20.0);
    expect(std::abs(slowerPace.value("estimatedRespawnsPerHour").toDouble() - 45.0) < 1e-9,
           "Allow comparison columns to use different kill-time assumptions");
    QVector<SpawnAnalysisRosters::Monster> manySlots;
    for (int i = 0; i < 100; ++i)
        manySlots.append(placement(QStringLiteral("Patrol Scout")));
    const auto capped = catalogue.analyzeRosterForComparison(
        zone(QStringLiteral("Solo cap"), std::move(manySlots)), false, 1.0);
    expect(std::abs(capped.value("estimatedRespawnsPerHour").toDouble() - 3600.0) < 1e-9
           && std::abs(capped.value("estimatedHourly").toMap().value("supplies").toDouble()
                       - 8.0 * 3600.0) < 1e-9,
           "Cap solo kill rate and scale configured hourly reward by the same factor");
    auto pacedUnknownRoster = zone(QStringLiteral("Unknown pace interval"),
        {placement(QStringLiteral("Tin Lookout"))});
    pacedUnknownRoster.monsters[0].intervalSeconds = 0;
    const auto pacedUnknownSchedule = catalogue.analyzeRosterForComparison(pacedUnknownRoster, false, 10.0);
    expect(!pacedUnknownSchedule.contains("estimatedRespawnsPerHour")
           && !pacedUnknownSchedule.contains("estimatedHourly"),
           "Withhold pace estimates when an enabled slot has no known interval");
    const auto pacedMissingReward = catalogue.analyzeRosterForComparison(
        zone(QStringLiteral("Missing pace reward"), {placement(QStringLiteral("Unplaced"))}), false, 10.0);
    expect(pacedMissingReward.contains("estimatedRespawnsPerHour")
           && !pacedMissingReward.value("estimatedHourly").toMap().contains("supplies"),
           "Keep a known kill-rate estimate while withholding an incomplete reward estimate");
    expect(report.value("floors").toList().size() == 2, "Keep floors visible in a mixed roster");
    mixed.supportsSteadyRateProxy = false;
    const auto dynamic = catalogue.analyzeRoster(mixed);
    expect(dynamic.value("hourly").toMap().isEmpty()
           && !dynamic.contains("respawnsPerHour")
           && !dynamic.value("fields").toMap().contains("hourlyRatio"),
           "Withhold hourly estimates and ratios for dynamic spawns");
    auto unknownInterval = zone(QStringLiteral("Unknown schedule"),
        {placement(QStringLiteral("Tin Lookout"))});
    unknownInterval.monsters[0].intervalSeconds = 0;
    const auto unknownSchedule = catalogue.analyzeRoster(unknownInterval);
    expect(!unknownSchedule.contains("respawnsPerHour")
           && !unknownSchedule.value("fields").toMap().contains("suppliesPerRespawn"),
           "Withhold rate-dependent metrics when an enabled slot has no respawn interval");
    auto disabled = zone(QStringLiteral("Disabled schedule"),
        {placement(QStringLiteral("Tin Lookout"))});
    disabled.monsters[0].chance = 0;
    const auto disabledReport = catalogue.analyzeRoster(disabled);
    expect(disabledReport.contains("respawnsPerHour")
           && disabledReport.value("respawnsPerHour").toDouble() == 0.0,
           "Report zero for a fully known fixed roster with every slot disabled");
    auto unknownPlacement = zone(QStringLiteral("Unknown placement"),
        {placement(QStringLiteral("Tin Lookout"))});
    unknownPlacement.placementKnown = false;
    expect(!catalogue.analyzeRoster(unknownPlacement).contains("respawnsPerHour"),
           "Withhold the rate when roster placement is uncertain");
    auto unpositionedEntry = placement(QStringLiteral("Tin Lookout"));
    unpositionedEntry.hasPosition = false;
    unpositionedEntry.hasExpectedCount = false;
    const auto unpositioned = catalogue.analyzeRoster(zone(QStringLiteral("Unpositioned entry"),
        {unpositionedEntry}));
    expect(!unpositioned.contains("respawnsPerHour"),
           "Withhold the rate when an enabled entry has no known position or count");

    bool foundTable = false;
    for (const auto &value : report.value("monsters").toList()) {
        const auto row = value.toMap();
        if (row.value("name").toString() != QStringLiteral("Copper Courier")) continue;
        const auto rows = row.value("values").toMap().value("materials").toList();
        foundTable = rows.size() == 1 && rows.constFirst().toMap().value("children").toList().size() == 1;
    }
    expect(foundTable, "Resolve aliases to nested structured values");
    auto missing = zone(QStringLiteral("Missing"), {placement(QStringLiteral("Unplaced"))});
    expect(!catalogue.analyzeRoster(missing).value("fields").toMap().contains("supplies"),
           "Omit missing numeric values");
    expect(!catalogue.analyzeRoster(missing).value("fields").toMap().contains("suppliesPerHealth"),
           "Omit total ratios when a contributing spawn value is unknown");
    missing.monsters.append(placement(QStringLiteral("Tin Lookout")));
    const auto partial = catalogue.analyzeRoster(missing);
    expect(partial.value("fields").toMap().contains("supplies")
           && partial.value("hourly").toMap().isEmpty(),
           "Retain explicit zero and suppress an incomplete hourly estimate");

    bool foundUnplaced = false;
    bool foundBand = false;
    for (const auto &value : catalogue.gaps()) {
        const auto row = value.toMap();
        const auto name = row.value("name").toString();
        expect(name != QStringLiteral("Temporary") && name != QStringLiteral("Other"),
               "Exclude configured records from coverage");
        if (row.value("kind").toString() == QStringLiteral("unusedEntry") && name == QStringLiteral("Unplaced"))
            foundUnplaced = true;
        if (row.value("kind").toString() == QStringLiteral("crew") && name == QStringLiteral("1-2"))
            foundBand = row.value("zoneCount").toInt() == 2;
    }
    expect(foundUnplaced && foundBand, "Publish configured coverage views");

    const auto load = [&](const QByteArray &json) {
        return catalogue.load(QJsonDocument::fromJson(json).object(), &error);
    };
    expect(!load(QByteArrayLiteral(R"({"fields":[{"id":"a","label":"A","type":"bogus"}]})"))
           && catalogue.fields().size() == 11,
           "Reject malformed catalogues and retain the previous one");
    expect(!load(QByteArrayLiteral(R"({"fields":[
             {"id":"a","label":"A","type":"number","summary":"average"},
             {"id":"bad","label":"Bad rate reference","type":"number","derived":{
               "op":"ratio","numerator":{"roster":"unsupportedRate"},
               "denominator":{"field":"a","source":"summary"}}}]})"))
           && catalogue.fields().size() == 11,
           "Reject unrecognized built-in roster rate references and keep the loaded catalogue");
    expect(load(QByteArrayLiteral("{}"))
           && catalogue.isLoaded() && catalogue.size() == 0 && catalogue.fields().isEmpty(),
           "Allow catalogues with no gameplay fields");
    return EXIT_SUCCESS;
}
