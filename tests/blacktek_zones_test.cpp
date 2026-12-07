#include "otbmreader.h"

#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QSettings>
#include <QTemporaryDir>

namespace {

bool check(bool passed, const char *message)
{
    if (!passed) qCritical().noquote() << message;
    return passed;
}

bool write(const QString &path, const QByteArray &bytes)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly | QIODevice::Truncate)
        && file.write(bytes) == bytes.size() && file.flush();
}

QByteArray read(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
}

}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("DME tests"));
    QCoreApplication::setApplicationName(QStringLiteral("BlackTek zones"));
    QTemporaryDir fixture;
    if (!fixture.isValid()) return 1;
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, fixture.path());

    const QString mapPath = fixture.filePath("world.otbm");
    const QString xmlPath = fixture.filePath("legacy.xml");
    const QString dir = fixture.filePath("world-zones");
    const QString zonesPath = dir + "/nested/floor-7.toml";
    const QByteArray original = "# retain this comment\n[Forest]\n"
        "range = { start = \"100:100:7\", end = \"110:110:7\" }\n"
        "spawn_type = \"monster\"\npolicy = \"fixed\"\n"
        "monsters = [{ name = \"Wolf\", position = \"1:2:0\" }]\n"
        "[Relative]\npositions = [\"105:105:7\"]\nspawn_type = \"npc\"\n"
        "policy = \"relative\"\nnpcs = [{ name = \"Guide\", position = \"1:2:0\" }]\n";
    const auto invalidRules = BlackTekZones::parse("invalid.toml",
        "[InvalidNpc]\npositions = [\"100:100:7\"]\nnpcs = [{ interval = 5 }]\n"
        "[InvalidMonster]\npositions = [\"100:100:7\"]\n"
        "monsters = [{ name = \"Wolf\", position = \"bad\" }]\n"
        "[NoGeometry]\nrange = { start = \"bad\" }\n");
    if (!check(invalidRules.zones.isEmpty() && invalidRules.errors.size() == 3,
               "Report zones the server would reject")) return 1;

    const auto permissiveRules = BlackTekZones::parse("permissive.toml",
        "[Warn]\npositions = [\"100:100:7\", \"bad\"]\n"
        "spawn_type = \"boss\"\npolicy = \"staged\"\nflags = [\"no_death\", \"typo\"]\n"
        "trigger = \"typo\"\nweekdays = [\"Monday\"]\nforced = \"yes\"\ncooldown = 70\n"
        "monsters = [{ list = [{ name = \"Wolf\", chance = \"half\" }], interval = -1, wave = 257 }]\n"
        "minions = [{ name = \"Rat\", delay = 500 }]\n"
        "master = { name = \"Boss\" }\n");
    if (!check(permissiveRules.errors.isEmpty() && permissiveRules.zones.size() == 1
               && permissiveRules.warnings.size() == 10,
               "Warn when server defaults, skips, or wraps values without rejecting the zone")) return 1;
    const auto &creatures = permissiveRules.zones.front().creatures;
    if (!check(creatures.size() == 3 && creatures[0].name == QStringLiteral("Wolf")
               && creatures[0].intervalSeconds == 60 && creatures[0].wave == 1
               && creatures[1].delayMilliseconds == 500,
               "Use server defaults for optional fields and preserve delay units")) return 1;
    OtbmReader source;
    if (!check(source.newMap(256, 256, 1098, 3, 57)
               && source.setMapProperties("Fixture", 256, 256, "legacy.xml", "world-house.xml")
               && source.addItem(101, 102, 7, 100) && source.saveFile(mapPath),
               "Could not create OTBM fixture")) return 1;
    const QByteArray legacy = "<spawns><spawn centerx=\"101\" centery=\"102\" centerz=\"7\" radius=\"1\">"
                              "<monster name=\"Rat\" x=\"0\" y=\"0\" z=\"0\" spawntime=\"60\"/>"
                              "</spawn></spawns>";
    if (!check(write(xmlPath, legacy) && QDir().mkpath(dir + "/nested") && write(zonesPath, original),
               "Could not write zone and legacy fixtures")) return 1;

    OtbmReader standard;
    if (!check(standard.loadFile(mapPath), "Could not load fixture in standard mode")) return 1;
    const auto *standardTile = standard.tileAt(101, 102, 7);
    if (!check(standardTile && standardTile->creature_name == QStringLiteral("Rat"),
               "Standard mode must still load legacy XML spawns")) return 1;

    OtbmReader map;
    map.setBlackTekSpawnMode(true);
    if (!check(map.loadFile(mapPath) && map.blackTekZoneEntries().size() == 2,
               "BlackTek must find both nested TOML zones")) return 1;
    const auto *tile = map.tileAt(101, 102, 7);
    if (!check(tile && tile->creature_name.isEmpty(), "BlackTek must ignore authored XML creatures")) return 1;
    const auto geometry = map.blackTekZoneGeometry(zonesPath, "Forest");
    const auto forestSettings = map.blackTekZoneSettings(zonesPath, "Forest");
    const auto forestValues = forestSettings.value("values").toMap();
    if (!check(forestSettings.value("type").toString() == QStringLiteral("monster")
               && forestSettings.value("rangeOnly").toBool()
               && forestValues.value("policy").toString() == QStringLiteral("\"fixed\"")
               && forestValues.value("range").toString()
                    == QStringLiteral("{ start = \"100:100:7\", end = \"110:110:7\" }")
               && map.blackTekZoneSettings(zonesPath + ".missing", "Forest").isEmpty(),
               "Painter settings must read the clicked zone's TOML values by file and name")) return 1;
    const auto positions = geometry.value("spawns").toList();
    if (!check(positions.size() == 1 && positions[0].toMap().value("x").toInt() == 101,
               "Fixed spawn should use a zone-relative position")) return 1;
    if (!check(map.blackTekZoneGeometry(zonesPath, "Relative").value("spawns").toList().isEmpty(),
               "Player-relative spawns must not show a fixed marker")) return 1;
    const auto renderSpawns = map.blackTekCreatureSpawns();
    if (!check(renderSpawns.size() == 1 && renderSpawns.front().x == 101
               && renderSpawns.front().y == 102 && renderSpawns.front().z == 7
               && renderSpawns.front().names == QStringList{QStringLiteral("Wolf")}
               && !renderSpawns.front().isNpc,
               "Native rendering must use absolute positions for fixed spawns only")) return 1;
    const auto labels = map.blackTekZoneLabels(7);
    if (!check(labels.size() == 2 && map.blackTekZoneLabels(6).isEmpty(),
               "BlackTek labels must follow the current floor")) return 1;
    const auto firstRule = map.replaceBlackTekZoneField(
        QString::fromUtf8(original), "Forest", "flags", "[\"nopvp\"]");
    const auto allRules = map.replaceBlackTekZoneField(
        firstRule, "Forest", "flags", "[\"nopvp\",\"nologout\",\"no_npcs\"]");
    if (!check(!firstRule.isEmpty() && !allRules.isEmpty()
               && map.editBlackTekZoneFile(zonesPath, firstRule).isEmpty()
               && map.editBlackTekZoneFile(zonesPath, allRules).isEmpty(),
               "Adding rules must preserve the existing TOML flags array")) return 1;
    bool showsAllRules = false;
    for (const auto &value : map.blackTekZoneLabels(7)) {
        const auto label = value.toMap();
        if (label.value("name").toString() != QStringLiteral("Forest")) continue;
        const QString description = label.value("description").toString();
        showsAllRules = description.contains(QStringLiteral("No PvP"))
            && description.contains(QStringLiteral("No logout"))
            && description.contains(QStringLiteral("No NPCs"));
    }
    if (!check(showsAllRules
               && map.blackTekZoneSettings(zonesPath, "Forest").value("flags").toStringList().size() == 3
               && map.undo() && map.undo()
               && map.blackTekZoneSettings(zonesPath, "Forest").value("flags").toStringList().isEmpty()
               && map.blackTekZoneFileText(zonesPath) == QString::fromUtf8(original),
               "Zone labels must show the original rule and later additions")) return 1;

    const auto renamed = map.changeBlackTekZoneName(QString::fromUtf8(original), "Forest", "Wooded Area");
    const auto renamedZones = BlackTekZones::parse(zonesPath, renamed.toUtf8());
    if (!check(!renamed.isEmpty() && renamed.startsWith("# retain this comment")
               && renamedZones.errors.isEmpty() && renamedZones.zones.size() == 2,
               "Rename must preserve the other zone and comments")) return 1;
    const auto removed = map.changeBlackTekZoneName(renamed, "Wooded Area", "");
    const auto removedZones = BlackTekZones::parse(zonesPath, removed.toUtf8());
    if (!check(removedZones.errors.isEmpty() && removedZones.zones.size() == 1
               && removedZones.zones.front().name == QStringLiteral("Relative"),
               "Removing a zone must preserve unrelated zones")) return 1;
    if (!check(!map.editBlackTekZoneFile(zonesPath, QStringLiteral("[broken")).isEmpty()
               && map.blackTekZoneFileText(zonesPath) == QString::fromUtf8(original),
               "Invalid TOML must not change document state")) return 1;

    const auto moved = map.replaceBlackTekZoneField(QString::fromUtf8(original), "Forest",
                                                    "monsters.0.position", "\"2:2:0\"");
    if (!check(!moved.isEmpty() && moved.startsWith("# retain this comment")
               && map.editBlackTekZoneFile(zonesPath, moved).isEmpty(),
               "Moving a spawn must preserve text outside the edited value")) return 1;
    if (!check(map.undo() && map.blackTekZoneFileText(zonesPath) == QString::fromUtf8(original)
               && map.redo() && map.blackTekZoneFileText(zonesPath) == moved,
               "Undo and redo must restore the TOML payload")) return 1;

    const auto recoveryPath = fixture.filePath("recovered.otbm");
    if (!check(OtbmReader::writeRecoverySnapshot(map.createRecoverySnapshot(), recoveryPath).isEmpty(),
               "Recovery must persist staged TOML")) return 1;
    OtbmReader recovered;
    recovered.setBlackTekSpawnMode(true, true);
    if (!check(recovered.loadFile(recoveryPath) && recovered.blackTekZoneFileText(zonesPath) == moved,
               "Recovery must load staged TOML from its snapshot")) return 1;

    const auto external = original + "# external edit\n";
    if (!check(write(zonesPath, external) && !map.saveFile(mapPath) && read(zonesPath) == external,
               "Save must stop on external changes")) return 1;
    if (!check(write(zonesPath, original) && map.saveFile(fixture.filePath("copy.otbm")),
               "Save As must create a separate zone folder")) return 1;
    if (!check(read(fixture.filePath("copy-zones/nested/floor-7.toml")) == moved.toUtf8()
               && read(zonesPath) == original && read(xmlPath) == legacy,
               "Save As must preserve original TOML and XML")) return 1;
    const auto customFolder = fixture.filePath("selected-layout");
    if (!check(QDir().mkpath(customFolder) && write(customFolder + "/custom.toml", original)
               && map.linkBlackTekZones(customFolder),
               "The user can link a folder without the world name")) return 1;
    OtbmReader reopened;
    reopened.setBlackTekSpawnMode(true);
    if (!check(reopened.loadFile(fixture.filePath("copy.otbm"))
               && reopened.blackTekZoneFolder() == customFolder && reopened.blackTekZoneEntries().size() == 2,
               "The custom folder must be remembered for that map")) return 1;

    const auto newZonesPath = customFolder + "/zones.toml";
    const QString newZones = QStringLiteral(
        "[NewSpawn]\npositions = [\"101:102:7\", \"102:102:7\"]\n"
        "spawn_type = \"monster\"\npolicy = \"fixed\"\nflags = [\"nopvp\"]\n"
        "[NewNpc]\npositions = [\"101:102:7\"]\nspawn_type = \"npc\"\npolicy = \"fixed\"\n");
    if (!check(reopened.editBlackTekZoneFile(newZonesPath, newZones).isEmpty()
               && reopened.blackTekSpawnZoneAt(101, 102, 7, false).value("name").toString() == QStringLiteral("NewSpawn")
               && reopened.blackTekSpawnZoneAt(101, 102, 7, true).value("name").toString() == QStringLiteral("NewNpc"),
               "Empty spawn zones must be valid placement targets, filtered by creature type")) return 1;
    const auto placed = reopened.replaceBlackTekZoneField(newZones, "NewSpawn", "monsters",
        QStringLiteral("{ name = \"Wolf\", position = \"0:0:0\" }"), true);
    if (!check(!placed.isEmpty() && reopened.editBlackTekZoneFile(newZonesPath, placed).isEmpty(),
               "A creature must be addable to a zone that starts without a creature array")) return 1;
    const QVariantList stroke{QVariantMap{{"x", 99}, {"y", 102}, {"z", 7}}};
    if (!check(reopened.paintBlackTekZonePositions(newZonesPath, "NewSpawn", stroke, false).isEmpty(),
               "Expanding a populated zone must rebase fixed spawn offsets")) return 1;
    const auto expanded = reopened.blackTekZoneGeometry(newZonesPath, "NewSpawn");
    const auto spawns = expanded.value("spawns").toList();
    if (!check(expanded.value("originX").toInt() == 99 && spawns.size() == 1
               && spawns.front().toMap().value("x").toInt() == 101
               && expanded.value("flags").toList().contains(QStringLiteral("nopvp")),
               "Zone painting must preserve the original spawn tile and zone rules")) return 1;

    const QString rangeZone = QStringLiteral(
        "[RangePaint]\nrange = { start = \"200:200:6\", end = \"201:201:8\" }\n"
        "spawn_type = \"monster\"\npolicy = \"fixed\"\n"
        "monsters = [{ name = \"Wolf\", position = \"1:1:1\" }]\n");
    if (!check(reopened.editBlackTekZoneFile(newZonesPath, reopened.blackTekZoneFileText(newZonesPath) + rangeZone).isEmpty()
               && reopened.blackTekZoneAt(200, 200, 6).value("name").toString() == QStringLiteral("RangePaint"),
               "A multi-floor range must remain visible before painting")) return 1;
    const QString rangeOriginalText = reopened.blackTekZoneFileText(newZonesPath);
    if (!check(reopened.paintBlackTekZonePositions(newZonesPath, "RangePaint",
                   QVariantList{QVariantMap{{"x", 200}, {"y", 200}, {"z", 6}}}, false).isEmpty()
               && reopened.blackTekZoneFileText(newZonesPath) == rangeOriginalText,
               "Painting an already covered range tile must not materialize or rewrite the range")) return 1;
    if (!check(reopened.paintBlackTekZonePositions(newZonesPath, "RangePaint",
                   QVariantList{QVariantMap{{"x", 202}, {"y", 200}, {"z", 7}}}, false).isEmpty(),
               "Painting must expand a range-only zone into editable positions")) return 1;
    const auto rangeExpanded = reopened.blackTekZoneGeometry(newZonesPath, "RangePaint");
    const auto rangeSpawns = rangeExpanded.value("spawns").toList();
    if (!check(rangeExpanded.value("hasRange").toBool() && rangeExpanded.value("tiles").toList().size() == 13
               && rangeSpawns.size() == 1 && rangeSpawns.front().toMap().value("x").toInt() == 201
               && reopened.blackTekZoneAt(201, 201, 8).value("name").toString() == QStringLiteral("RangePaint")
               && reopened.blackTekZoneAt(202, 200, 7).value("name").toString() == QStringLiteral("RangePaint"),
               "Expansion must preserve every original floor tile, the painted tile, and creature positions")) return 1;
    if (!check(reopened.paintBlackTekZonePositions(newZonesPath, "RangePaint",
                   QVariantList{QVariantMap{{"x", 200}, {"y", 200}, {"z", 6}}}, true).isEmpty()
               && reopened.blackTekZoneAt(200, 200, 6).isEmpty(),
               "Erased range tiles must stay outside explicit zone coverage")) return 1;
    if (!check(reopened.undo() && reopened.blackTekZoneAt(200, 200, 6).value("name").toString() == QStringLiteral("RangePaint")
               && reopened.undo() && reopened.blackTekZoneSettings(newZonesPath, "RangePaint").value("rangeOnly").toBool()
               && reopened.blackTekZoneFileText(newZonesPath) == rangeOriginalText,
               "Undo must restore painted range edits and the original range-only zone")) return 1;

    const QString customOriginalText = reopened.blackTekZoneFileText(customFolder + "/custom.toml");
    const QString stagedBeforeStaleDelete = reopened.blackTekZoneFileText(newZonesPath);
    const QString staleDeleteError = reopened.removeBlackTekZones(QVariantList{
        QVariantMap{{"sourceFile", newZonesPath}, {"name", "NewSpawn"}},
        QVariantMap{{"sourceFile", newZonesPath}, {"name", "Stale"}}
    });
    if (!check(!staleDeleteError.isEmpty()
               && reopened.blackTekZoneFileText(newZonesPath) == stagedBeforeStaleDelete,
               "A stale zone reference must cancel the whole batch")) return 1;
    const QString changedTypeError = reopened.removeBlackTekZones(QVariantList{
        QVariantMap{{"sourceFile", newZonesPath}, {"name", "NewSpawn"}, {"type", "world"}}
    });
    if (!check(!changedTypeError.isEmpty()
               && reopened.blackTekZoneFileText(newZonesPath) == stagedBeforeStaleDelete,
               "A zone that changed type must remain outside a stale filter")) return 1;

    const QVariantList deleteBatch{
        QVariantMap{{"sourceFile", newZonesPath}, {"name", "RangePaint"}},
        QVariantMap{{"sourceFile", newZonesPath}, {"name", "NewNpc"}, {"type", "npc"}},
        QVariantMap{{"sourceFile", customFolder + "/custom.toml"}, {"name", "Forest"}},
        QVariantMap{{"sourceFile", newZonesPath}, {"name", "RangePaint"}}
    };
    if (!check(reopened.removeBlackTekZones(deleteBatch).isEmpty()
               && reopened.blackTekZoneGeometry(newZonesPath, "RangePaint").isEmpty()
               && reopened.blackTekZoneGeometry(newZonesPath, "NewNpc").isEmpty()
               && reopened.blackTekZoneGeometry(customFolder + "/custom.toml", "Forest").isEmpty()
               && !reopened.blackTekZoneGeometry(newZonesPath, "NewSpawn").isEmpty()
               && reopened.blackTekZoneFileText(customFolder + "/custom.toml").contains(QStringLiteral("# retain this comment")),
               "Batch deletion must deduplicate selections and preserve other zones and comments")) return 1;
    if (!check(reopened.undo()
               && !reopened.blackTekZoneGeometry(newZonesPath, "RangePaint").isEmpty()
               && !reopened.blackTekZoneGeometry(newZonesPath, "NewNpc").isEmpty()
               && !reopened.blackTekZoneGeometry(customFolder + "/custom.toml", "Forest").isEmpty()
               && reopened.blackTekZoneFileText(customFolder + "/custom.toml") == customOriginalText
               && reopened.redo()
               && reopened.blackTekZoneGeometry(newZonesPath, "RangePaint").isEmpty()
               && reopened.blackTekZoneGeometry(newZonesPath, "NewNpc").isEmpty()
               && reopened.blackTekZoneGeometry(customFolder + "/custom.toml", "Forest").isEmpty(),
               "One undo and redo must restore the entire multi-file deletion")) return 1;

    const QVariantList remainingCustomZones{
        QVariantMap{{"sourceFile", customFolder + "/custom.toml"}, {"name", "Relative"}}
    };
    if (!check(reopened.removeBlackTekZones(remainingCustomZones).isEmpty()
               && BlackTekZones::parse(customFolder + "/custom.toml",
                    reopened.blackTekZoneFileText(customFolder + "/custom.toml").toUtf8()).zones.isEmpty(),
               "Deleting the last zone from a file must leave a valid empty file")) return 1;

    const QString inlineZone = QStringLiteral("# Keep this header\nInline = { positions = [\"1:1:7\"] }\n");
    const QString removedInline = reopened.changeBlackTekZoneName(inlineZone, "Inline", "");
    if (!check(!removedInline.isNull() && removedInline.startsWith("# Keep this header")
               && BlackTekZones::parse(newZonesPath, removedInline.toUtf8()).zones.isEmpty(),
               "Remove a top-level inline zone without removing file comments")) return 1;
    return 0;
}
