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
    expect(catalogue.fields().isEmpty()
           && catalogue.analyzeRoster(survey).value("monsters").toList().size() == 1,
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
    expect(catalogue.fields().size() == 9 && catalogue.coverageLabel() == QStringLiteral("Unplaced creatures"),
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
    expect(!zero.contains("suppliesPerHealth") && !zero.contains("hourlyRatio"),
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
           && values.value("density").toDouble() == 0.25,
           "Evaluate total, fixed-schedule hourly, and walkable-tile ratios");
    expect(report.value("walkableTileCount").toLongLong() == 8,
           "Expose available walkable area geometry to the report");
    const double expectedIndex = 100.0 * (2.0 / 29.0 + 2.0 * (4.0 / 4.5)) / 3.0;
    expect(std::abs(values.value("index").toDouble() - expectedIndex) < 1e-9,
           "Weight the painted area's outputs against positive mapped-zone medians");
    expect(report.value("hourly").toMap().value("supplies").toDouble() == 120.0,
           "Calculate requested interval-based estimates");
    expect(report.value("floors").toList().size() == 2, "Keep floors visible in a mixed roster");
    mixed.supportsSteadyRateProxy = false;
    const auto dynamic = catalogue.analyzeRoster(mixed);
    expect(dynamic.value("hourly").toMap().isEmpty()
           && !dynamic.value("fields").toMap().contains("hourlyRatio"),
           "Withhold hourly estimates and ratios for dynamic spawns");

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
           && catalogue.fields().size() == 9,
           "Reject malformed catalogues and retain the previous one");
    expect(load(QByteArrayLiteral("{}"))
           && catalogue.isLoaded() && catalogue.size() == 0 && catalogue.fields().isEmpty(),
           "Allow catalogues with no gameplay fields");
    return EXIT_SUCCESS;
}
