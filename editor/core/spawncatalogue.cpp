#include "spawncatalogue.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonValue>
#include <QFile>
#include <QMap>
#include <QSet>

#include <algorithm>
#include <cmath>
#include <utility>

namespace {

QString stringValue(const QJsonObject &object, const QString &key,
                    const QString &fallback = QString())
{
    const QJsonValue value = object.value(key);
    return value.isString() ? value.toString().trimmed() : fallback;
}

bool numeric(const QVariant &value, double *number = nullptr)
{
    if (!value.isValid() || value.isNull() || value.metaType().id() == QMetaType::QString)
        return false;
    bool ok = false;
    const double parsed = value.toDouble(&ok);
    if (!ok || !std::isfinite(parsed)) return false;
    if (number) *number = parsed;
    return true;
}

QVariantList parts(const QVariant &value)
{
    if (!value.isValid() || value.isNull()) return {};
    if (value.metaType().id() == QMetaType::QVariantList) return value.toList();
    return {value};
}

QString peerKey(const QJsonObject &condition, const QVariantMap &values)
{
    const auto peerField = stringValue(condition, QStringLiteral("peerField"));
    double value = 0.0;
    const double size = condition.value("peerBandSize").toDouble();
    if (peerField.isEmpty() || size <= 0.0 || !numeric(values.value(peerField), &value)) return {};
    // Use the same origin for a condition at baseline and at evaluation time.
    const double origin = condition.value("peerBandStart").toDouble();
    const double band = std::floor((value - origin) / size);
    return stringValue(condition, QStringLiteral("field")) + QChar(0x1f)
         + peerField + QChar(0x1f) + QString::number(size, 'g', 17) + QChar(0x1f)
         + QString::number(origin, 'g', 17) + QChar(0x1f) + QString::number(band, 'g', 17);
}

} // namespace

QString SpawnCatalogue::normalizedName(const QString &name)
{
    return name.trimmed().toCaseFolded();
}

bool SpawnCatalogue::validValue(const QString &type, const QJsonValue &value)
{
    if (type == QLatin1String("number"))
        return value.isDouble() && std::isfinite(value.toDouble());
    if (type == QLatin1String("category")) {
        if (value.isString()) return true;
        if (!value.isArray()) return false;
        for (const QJsonValue &entry : value.toArray())
            if (!entry.isString()) return false;
        return true;
    }
    if (type == QLatin1String("text")) return value.isString();
    if (type == QLatin1String("table")) {
        if (!value.isArray()) return false;
        for (const QJsonValue &entry : value.toArray()) {
            if (!entry.isObject()) return false;
            const auto children = entry.toObject().value(QStringLiteral("children"));
            if (!children.isUndefined() && !children.isNull() && !validValue(type, children))
                return false;
        }
        return true;
    }
    return false;
}

bool SpawnCatalogue::loadFile(const QString &path, QString *error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error) *error = file.errorString();
        return false;
    }
    QJsonParseError parseError;
    const auto document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        if (error) *error = parseError.error != QJsonParseError::NoError
            ? parseError.errorString() : QStringLiteral("The server data file must contain a JSON object.");
        return false;
    }
    return load(document.object(), error);
}

bool SpawnCatalogue::load(const QJsonObject &root, QString *error)
{
    auto fail = [error](const QString &message) {
        if (error) *error = message;
        return false;
    };
    for (const QString &key : {QStringLiteral("fields"), QStringLiteral("creatures"),
                               QStringLiteral("categories"), QStringLiteral("notes")})
        if (root.contains(key) && !root.value(key).isArray())
            return fail(QStringLiteral("Catalogue %1 must be an array.").arg(key));

    QVector<Field> fields;
    QVariantList fieldDefinitions;
    QHash<QString, int> fieldIndexes;
    const QJsonArray fieldArray = root.value(QStringLiteral("fields")).toArray();
    for (const QJsonValue &entry : fieldArray) {
        if (!entry.isObject()) return fail(QStringLiteral("Every field definition must be an object."));
        const QJsonObject object = entry.toObject();
        Field field;
        field.id = stringValue(object, QStringLiteral("id"));
        field.label = stringValue(object, QStringLiteral("label"));
        field.type = stringValue(object, QStringLiteral("type"));
        if (field.id.isEmpty() || field.label.isEmpty() || field.id.contains(QChar(0x1f)))
            return fail(QStringLiteral("Every field requires a non-empty id and label."));
        if (field.id == QLatin1String("unusedEntry"))
            return fail(QStringLiteral("Field ID unusedEntry is reserved."));
        if (fieldIndexes.contains(field.id))
            return fail(QStringLiteral("Field IDs must be unique: %1").arg(field.id));
        if (field.type != QLatin1String("number") && field.type != QLatin1String("category")
            && field.type != QLatin1String("text") && field.type != QLatin1String("table"))
            return fail(QStringLiteral("Field %1 has an unsupported type.").arg(field.id));
        field.summary = stringValue(object, QStringLiteral("summary"));
        field.hourly = object.value(QStringLiteral("hourly")).toBool(false);
        if (!field.summary.isEmpty()
            && !((field.type == QLatin1String("number")
                  && (field.summary == QLatin1String("average") || field.summary == QLatin1String("sum")))
                 || (field.type == QLatin1String("category") && field.summary == QLatin1String("mix"))))
            return fail(QStringLiteral("Field %1 has an incompatible summary.").arg(field.id));
        const QJsonValue derivedValue = object.value(QStringLiteral("derived"));
        if (!derivedValue.isUndefined()) {
            if (field.type != QLatin1String("number") || !derivedValue.isObject()
                || !field.summary.isEmpty())
                return fail(QStringLiteral("Derived fields must be numeric and cannot declare summary."));
            field.derived = derivedValue.toObject();
            const QString op = stringValue(field.derived, QStringLiteral("op"));
            const auto validateReference = [&](const QJsonObject &reference, bool allowGeometry) {
                if (reference.contains(QStringLiteral("roster")))
                    return reference.size() == 1
                        && reference.value(QStringLiteral("roster")).toString()
                            == QLatin1String("respawnsPerHour");
                if (allowGeometry && reference.value(QStringLiteral("geometry")).toString()
                    == QLatin1String("walkableTiles")) return true;
                const QString id = stringValue(reference, QStringLiteral("field"));
                const QString source = stringValue(reference, QStringLiteral("source"));
                const auto found = fieldIndexes.constFind(id);
                return !id.isEmpty() && found != fieldIndexes.cend()
                    && fields.at(found.value()).type == QLatin1String("number")
                    && (source != QLatin1String("total") || fields.at(found.value()).derived.isEmpty())
                    && (source != QLatin1String("summary")
                        || !fields.at(found.value()).summary.isEmpty()
                        || !fields.at(found.value()).derived.isEmpty())
                    && (source == QLatin1String("total") || source == QLatin1String("hourly")
                        || source == QLatin1String("summary"))
                    && (source != QLatin1String("hourly") || fields.at(found.value()).hourly);
            };
            if (op == QLatin1String("ratio")) {
                const auto numerator = field.derived.value(QStringLiteral("numerator"));
                const auto denominator = field.derived.value(QStringLiteral("denominator"));
                const QJsonValue scaleValue = field.derived.value(QStringLiteral("scale"));
                const double scale = scaleValue.isUndefined() ? 1.0 : scaleValue.toDouble();
                if (!numerator.isObject() || !denominator.isObject()
                    || (!scaleValue.isUndefined() && !scaleValue.isDouble())
                    || !std::isfinite(scale) || scale <= 0.0
                    || !validateReference(numerator.toObject(), false)
                    || !validateReference(denominator.toObject(), true))
                    return fail(QStringLiteral("Ratio field %1 has an invalid reference or scale.").arg(field.id));
                if (denominator.toObject().contains(QStringLiteral("geometry"))
                    && denominator.toObject().value(QStringLiteral("geometry")).toString()
                       != QLatin1String("walkableTiles"))
                    return fail(QStringLiteral("Ratio field %1 uses unsupported geometry.").arg(field.id));
                for (const auto &operand : {numerator, denominator}) {
                    const auto index = fieldIndexes.constFind(stringValue(operand.toObject(), QStringLiteral("field")));
                    if (index != fieldIndexes.cend() && fields.at(index.value()).needsIndexBaseline)
                        field.needsIndexBaseline = true;
                }
            } else if (op == QLatin1String("weightedMedianIndex")) {
                field.needsIndexBaseline = true;
                const QJsonValue inputsValue = field.derived.value(QStringLiteral("inputs"));
                if (!inputsValue.isArray() || inputsValue.toArray().isEmpty())
                    return fail(QStringLiteral("Index field %1 requires inputs.").arg(field.id));
                QSet<QString> used;
                for (const auto &inputValue : inputsValue.toArray()) {
                    if (!inputValue.isObject())
                        return fail(QStringLiteral("Index inputs must be objects."));
                    const auto input = inputValue.toObject();
                    const QString id = stringValue(input, QStringLiteral("field"));
                    const double weight = input.value(QStringLiteral("weight")).toDouble();
                    if (!validateReference(QJsonObject{{"field", id}, {"source", "summary"}}, false)
                        || fields.at(fieldIndexes.value(id)).needsIndexBaseline
                        || !std::isfinite(weight) || weight <= 0.0 || used.contains(id))
                        return fail(QStringLiteral("Index field %1 has an invalid or duplicate input.").arg(field.id));
                    used.insert(id);
                }
            } else {
                return fail(QStringLiteral("Field %1 has an unsupported derived operation.").arg(field.id));
            }
        }
        field.sortable = (!field.summary.isEmpty() || !field.derived.isEmpty())
            && object.value(QStringLiteral("sortable")).toBool(false);
        if (field.hourly && field.type != QLatin1String("number"))
            return fail(QStringLiteral("Hourly estimates require a number field."));
        if (field.hourly && !field.derived.isEmpty())
            return fail(QStringLiteral("Derived fields cannot request hourly estimates."));
        const auto direction = stringValue(object, QStringLiteral("sortDirection"), QStringLiteral("desc"));
        if (direction != QLatin1String("asc") && direction != QLatin1String("desc"))
            return fail(QStringLiteral("Invalid sortDirection for field %1.").arg(field.id));
        const auto order = object.value(QStringLiteral("order"));
        if (!order.isUndefined()) {
            if (field.type != QLatin1String("category") || !order.isArray())
                return fail(QStringLiteral("Order for field %1 requires a category and a string array.").arg(field.id));
            for (const auto &value : order.toArray()) {
                if (!value.isString() || value.toString().isEmpty() || field.order.contains(value.toString()))
                    return fail(QStringLiteral("Order for field %1 must contain unique non-empty strings.").arg(field.id));
                field.order.append(value.toString());
            }
        }
        if (field.type == QLatin1String("table")) {
            QSet<QString> columnIds;
            const auto columns = object.value(QStringLiteral("columns")).toArray();
            if (columns.isEmpty())
                return fail(QStringLiteral("Table field %1 requires columns.").arg(field.id));
            for (const auto &column : columns) {
                const auto definition = column.toObject();
                const auto id = stringValue(definition, QStringLiteral("id"));
                if (id.isEmpty() || id == QLatin1String("children") || columnIds.contains(id)
                    || stringValue(definition, QStringLiteral("label")).isEmpty())
                    return fail(QStringLiteral("Table field %1 has an invalid or duplicate column.").arg(field.id));
                columnIds.insert(id);
            }
        }
        field.decimals = qBound(0, object.value(QStringLiteral("decimals")).toInt(0), 6);
        const QJsonValue coverageValue = object.value(QStringLiteral("coverage"));
        if (!coverageValue.isUndefined() && !coverageValue.isNull()) {
            if (!coverageValue.isObject())
                return fail(QStringLiteral("Coverage for field %1 must be an object.").arg(field.id));
            const QJsonObject coverage = coverageValue.toObject();
            field.bandSize = coverage.value(QStringLiteral("bandSize")).toDouble(0.0);
            if (field.bandSize < 0.0 || !std::isfinite(field.bandSize))
                return fail(QStringLiteral("Coverage bandSize for %1 must be non-negative.").arg(field.id));
            if (field.type == QLatin1String("table"))
                return fail(QStringLiteral("Coverage requires a scalar or category field."));
            field.bandStart = coverage.value(QStringLiteral("bandStart")).toDouble();
            field.integerBands = coverage.value(QStringLiteral("integerBands")).toBool(false);
            field.hasCoverage = true;
        }
        field.definition = object.toVariantMap();
        field.definition.insert(QStringLiteral("id"), field.id);
        field.definition.insert(QStringLiteral("label"), field.label);
        field.definition.insert(QStringLiteral("type"), field.type);
        field.definition.insert(QStringLiteral("sortable"), field.sortable);
        field.definition.insert(QStringLiteral("decimals"), field.decimals);
        fieldIndexes.insert(field.id, fields.size());
        fields.append(field);
        fieldDefinitions.append(field.definition);
    }

    QHash<QString, Creature> creatures;
    QHash<QString, QString> aliases;
    const QJsonArray creatureArray = root.value(QStringLiteral("creatures")).toArray();
    for (const QJsonValue &entry : creatureArray) {
        if (!entry.isObject()) return fail(QStringLiteral("Every creature definition must be an object."));
        const QJsonObject object = entry.toObject();
        const QString key = stringValue(object, QStringLiteral("spawnKey"));
        if (key.isEmpty()) return fail(QStringLiteral("Every creature requires a non-empty spawnKey."));
        if (creatures.contains(normalizedName(key)))
            return fail(QStringLiteral("Creature spawnKey values must be unique: %1").arg(key));
        Creature creature;
        creature.name = stringValue(object, QStringLiteral("name"), key);
        if (creature.name.isEmpty()) creature.name = key;
        creature.excludedFromCoverage = object.value(QStringLiteral("excludeFromCoverage")).toBool(false);
        const QJsonValue valuesValue = object.value(QStringLiteral("values"));
        if (!valuesValue.isUndefined() && !valuesValue.isObject())
            return fail(QStringLiteral("Values for creature %1 must be an object.").arg(key));
        const QJsonObject values = valuesValue.toObject();
        for (auto it = values.begin(); it != values.end(); ++it) {
            const auto fieldIndex = fieldIndexes.constFind(it.key());
            if (fieldIndex == fieldIndexes.cend())
                return fail(QStringLiteral("Creature %1 refers to unknown field ID %2.").arg(key, it.key()));
            if (it.value().isNull()) continue;
            if (!validValue(fields.at(fieldIndex.value()).type, it.value()))
                return fail(QStringLiteral("Value for field %1 on creature %2 has the wrong JSON type.").arg(it.key(), key));
            creature.values.insert(it.key(), it.value().toVariant());
        }
        const QString normalizedKey = normalizedName(key);
        creatures.insert(normalizedKey, creature);
        if (aliases.contains(normalizedKey) && aliases.value(normalizedKey) != normalizedKey)
            return fail(QStringLiteral("Creature spawnKey conflicts with an alias: %1").arg(key));
        aliases.insert(normalizedKey, normalizedKey);
        const QJsonValue aliasValue = object.value(QStringLiteral("aliases"));
        if (!aliasValue.isUndefined()) {
            if (!aliasValue.isArray()) return fail(QStringLiteral("Aliases for creature %1 must be an array of strings.").arg(key));
            for (const QJsonValue &alias : aliasValue.toArray()) {
                if (!alias.isString() || alias.toString().trimmed().isEmpty())
                    return fail(QStringLiteral("Aliases for creature %1 must be non-empty strings.").arg(key));
                const QString aliasKey = normalizedName(alias.toString());
                if (aliases.contains(aliasKey) && aliases.value(aliasKey) != normalizedKey)
                    return fail(QStringLiteral("Creature alias is ambiguous: %1").arg(alias.toString()));
                aliases.insert(aliasKey, normalizedKey);
            }
        }
    }

    const QJsonValue categories = root.value(QStringLiteral("categories"));
    if (!categories.isUndefined() && !categories.isArray())
        return fail(QStringLiteral("Categories must be an array."));
    for (const QJsonValue &categoryValue : categories.toArray()) {
        if (!categoryValue.isObject()) return fail(QStringLiteral("Every category rule must be an object."));
        const QJsonObject category = categoryValue.toObject();
        if (stringValue(category, QStringLiteral("label")).isEmpty()
            || !category.value(QStringLiteral("all")).isArray())
            return fail(QStringLiteral("Each category requires a label and all conditions array."));
        const auto description = category.value(QStringLiteral("description"));
        if (!description.isUndefined() && !description.isString())
            return fail(QStringLiteral("Category descriptions must be strings."));
        for (const QJsonValue &conditionValue : category.value(QStringLiteral("all")).toArray()) {
            if (!conditionValue.isObject()) return fail(QStringLiteral("Category conditions must be objects."));
            const QJsonObject condition = conditionValue.toObject();
            const QString field = stringValue(condition, QStringLiteral("field"));
            const QString op = stringValue(condition, QStringLiteral("op"));
            if (!fieldIndexes.contains(field)) return fail(QStringLiteral("Category condition refers to unknown field %1.").arg(field));
            if (op != QLatin1String("lt") && op != QLatin1String("lte") && op != QLatin1String("gt")
                && op != QLatin1String("gte") && op != QLatin1String("eq") && op != QLatin1String("neq")
                && op != QLatin1String("exists") && op != QLatin1String("missing"))
                return fail(QStringLiteral("Category condition has unsupported operator %1.").arg(op));
            const auto &declared = fields.at(fieldIndexes.value(field));
            if (declared.summary.isEmpty() && declared.derived.isEmpty())
                return fail(QStringLiteral("Category condition field %1 needs a summary.").arg(field));
            if (op == QLatin1String("exists") || op == QLatin1String("missing")) continue;
            const QString compareTo = stringValue(condition, QStringLiteral("compareTo"));
            if (compareTo == QLatin1String("median")) {
                if (fields.at(fieldIndexes.value(field)).type != QLatin1String("number"))
                    return fail(QStringLiteral("Median comparisons require numeric fields."));
                const QString peerField = stringValue(condition, QStringLiteral("peerField"));
                if (!peerField.isEmpty() && (!fieldIndexes.contains(peerField)
                    || fields.at(fieldIndexes.value(peerField)).type != QLatin1String("number")
                    || (fields.at(fieldIndexes.value(peerField)).summary.isEmpty()
                        && fields.at(fieldIndexes.value(peerField)).derived.isEmpty())
                    || condition.value(QStringLiteral("peerBandSize")).toDouble() <= 0.0))
                    return fail(QStringLiteral("Peer comparisons require a numeric summary field and positive peerBandSize."));
            } else if (!compareTo.isEmpty() || !condition.contains(QStringLiteral("value"))
                       || !validValue(declared.type, condition.value(QStringLiteral("value")))) {
                return fail(QStringLiteral("Category condition needs a literal value or compareTo median."));
            } else if (declared.type == QLatin1String("category")) {
                const auto literal = condition.value("value");
                if (!literal.isString())
                    return fail(QStringLiteral("A category comparison requires one string value."));
                if (op != QLatin1String("eq") && op != QLatin1String("neq")
                    && !declared.order.contains(literal.toString()))
                    return fail(QStringLiteral("An ordered category comparison requires a value from the field's order."));
            }
        }
    }

    m_fieldRows = std::move(fields);
    m_fields = std::move(fieldDefinitions);
    m_creatures = std::move(creatures);
    m_aliases = std::move(aliases);
    m_coverageLabel = stringValue(root, QStringLiteral("coverageLabel"));
    m_categoryRules = categories.toArray();
    m_notes.clear();
    for (const auto &note : root.value(QStringLiteral("notes")).toArray())
        if (note.isString()) m_notes.append(note.toString());
    m_loaded = true;
    m_zoneSummaries.clear();
    m_gaps.clear();
    m_baselineMedians.clear();
    m_positiveBaselineMedians.clear();
    m_peerMedians.clear();
    if (error) error->clear();
    return true;
}

QString SpawnCatalogue::creatureKey(const QString &name) const
{
    const QString normalized = normalizedName(name);
    return m_aliases.value(normalized, normalized);
}

QString SpawnCatalogue::coverageBucket(const Field &field, const QVariant &value)
{
    if (!value.isValid() || value.isNull()) return QString();
    if (field.type == QLatin1String("number")) {
        double numberValue = 0.0;
        if (!numeric(value, &numberValue)) return QString();
        if (field.bandSize > 0.0) {
            const double lower = std::floor((numberValue - field.bandStart) / field.bandSize)
                               * field.bandSize + field.bandStart;
            const double upper = lower + field.bandSize - (field.integerBands ? 1.0 : 0.0);
            return QStringLiteral("%1-%2").arg(lower, 0, 'f', field.decimals)
                .arg(upper, 0, 'f', field.decimals);
        }
        return QString::number(numberValue, 'g', 12);
    }
    return value.toString();
}

double SpawnCatalogue::median(QVector<double> values)
{
    if (values.isEmpty()) return 0.0;
    const auto middle = values.begin() + values.size() / 2;
    std::nth_element(values.begin(), middle, values.end());
    if (values.size() % 2) return *middle;
    return *middle / 2.0 + *std::max_element(values.begin(), middle) / 2.0;
}

bool SpawnCatalogue::conditionMatches(const QJsonObject &condition, const QVariantMap &values) const
{
    const auto field = stringValue(condition, QStringLiteral("field"));
    const auto op = stringValue(condition, QStringLiteral("op"));
    const QVariant actual = values.value(field);
    const bool present = actual.isValid() && !actual.isNull();
    if (op == QLatin1String("exists")) return present;
    if (op == QLatin1String("missing")) return !present;
    if (!present) return false;

    QVariant expected;
    if (stringValue(condition, QStringLiteral("compareTo")) == QLatin1String("median")) {
        const auto group = m_peerMedians.constFind(peerKey(condition, values));
        expected = group == m_peerMedians.cend() ? m_baselineMedians.value(field) : QVariant(*group);
    } else {
        expected = condition.value("value").toVariant();
    }
    if (!expected.isValid() || expected.isNull()) return false;
    double lhs = 0.0, rhs = 0.0;
    bool numbers = numeric(actual, &lhs) && numeric(expected, &rhs);
    if (op == QLatin1String("eq")) return numbers ? lhs == rhs : actual == expected;
    if (op == QLatin1String("neq")) return numbers ? lhs != rhs : actual != expected;
    if (!numbers) {
        const auto definition = std::find_if(m_fieldRows.cbegin(), m_fieldRows.cend(), [&](const Field &candidate) {
            return candidate.id == field;
        });
        if (definition != m_fieldRows.cend() && !definition->order.isEmpty()) {
            lhs = definition->order.indexOf(actual.toString());
            rhs = definition->order.indexOf(expected.toString());
            numbers = lhs >= 0 && rhs >= 0;
        }
    }
    if (!numbers) return false;
    if (op == QLatin1String("lt")) return lhs < rhs;
    if (op == QLatin1String("lte")) return lhs <= rhs;
    if (op == QLatin1String("gt")) return lhs > rhs;
    return op == QLatin1String("gte") && lhs >= rhs;
}

QJsonObject SpawnCatalogue::matchingCategory(const QVariantMap &values) const
{
    if (values.isEmpty()) return {};
    for (const auto &entry : m_categoryRules) {
        const auto rule = entry.toObject();
        const auto conditions = rule.value("all").toArray();
        if (std::all_of(conditions.cbegin(), conditions.cend(), [&](const QJsonValue &condition) {
            return conditionMatches(condition.toObject(), values);
        })) {
            return rule;
        }
    }
    return {};
}

void SpawnCatalogue::applyCategory(QVariantMap &report) const
{
    if (report.value(QStringLiteral("uncertain")).toBool())
        return;

    const auto category = matchingCategory(report.value(QStringLiteral("fields")).toMap());
    report.insert(QStringLiteral("identity"), stringValue(category, QStringLiteral("label")));
    const auto description = stringValue(category, QStringLiteral("description"));
    if (!description.isEmpty())
        report.insert(QStringLiteral("identityDescription"), description);
}

QVariantMap SpawnCatalogue::analyze(const SpawnAnalysisRosters::Roster &roster,
                                    bool area, bool includeMonsters,
                                    double secondsPerKill) const
{
    struct CreatureTotal {
        QString name;
        double weight = 0.0;
        bool known = false;
        bool uncertain = false;
        QVariantMap values;
    };
    struct FieldTotal {
        double number = 0.0;
        double rawTotal = 0.0;
        double weight = 0.0;
        double knownWeight = 0.0;
        double hourly = 0.0;
        double estimatedHourly = 0.0;
        bool hourlyKnown = true;
        bool hourlyEligible = false;
        QHash<QString, double> mix;
    };
    QHash<QString, double> choiceWeights;
    QHash<QString, int> choiceCounts;
    for (const auto &entry : roster.monsters) {
        if (!entry.weightedChoice || !entry.hasPosition) continue;
        choiceWeights[entry.choiceGroup] += qMax(0, entry.weight);
        ++choiceCounts[entry.choiceGroup];
    }
    const auto weightOf = [&](const SpawnAnalysisRosters::Monster &entry) {
        if (entry.regionPlaced) return 0.0;
        if (entry.weightedChoice && entry.hasPosition) {
            const double total = choiceWeights.value(entry.choiceGroup);
            return total > 0.0 ? qMax(0, entry.weight) / total
                               : 1.0 / choiceCounts.value(entry.choiceGroup);
        }
        if (entry.hasExpectedCount) return qMax(0.0, entry.expectedCount);
        return entry.hasPosition ? 1.0 : 0.0;
    };

    QMap<QString, CreatureTotal> creatures;
    QMap<int, int> floors;
    QVector<FieldTotal> totals(m_fieldRows.size());
    bool uncertain = !roster.placementKnown;
    bool respawnRateKnown = roster.supportsSteadyRateProxy && roster.placementKnown;
    double respawnsPerHour = 0.0;
    double estimatedRespawnsPerHour = 0.0;
    int knownCount = 0;
    double rosterWeight = 0.0;
    for (const auto &entry : roster.monsters) {
        const QString key = creatureKey(entry.name);
        const auto creature = m_creatures.constFind(key);
        const bool known = creature != m_creatures.cend();
        const bool placementUncertain = entry.regionPlaced || (!entry.hasPosition && !entry.hasExpectedCount);
        const double weight = weightOf(entry);
        if (entry.chance > 0 && placementUncertain)
            respawnRateKnown = false;
        if (entry.hasPosition) ++floors[entry.position.z];
        if (known) ++knownCount;
        uncertain |= placementUncertain || (m_loaded && !m_creatures.isEmpty() && !known && weight > 0);
        if (includeMonsters) {
            auto &total = creatures[key];
            if (total.name.isEmpty()) total.name = known ? creature->name : entry.name;
            total.known = known;
            total.uncertain |= placementUncertain;
            total.weight += weight;
            if (known) total.values = creature->values;
        }
        if (weight <= 0.0) continue;
        rosterWeight += weight;

        const bool slotCanRespawn = entry.chance > 0;
        double slotRespawnsPerHour = 0.0;
        double slotEstimatedRespawnsPerHour = 0.0;
        if (slotCanRespawn) {
            if (entry.intervalSeconds > 0) {
                // Report the theoretical configured maximum. The server retries
                // failed chance rolls on a later interval, so multiplying by the
                // roll chance would describe an expected attempt rate instead.
                slotRespawnsPerHour = weight * 3600.0 / entry.intervalSeconds;
                respawnsPerHour += slotRespawnsPerHour;
                if (secondsPerKill > 0.0) {
                    slotEstimatedRespawnsPerHour = weight * 3600.0
                        / (entry.intervalSeconds + secondsPerKill);
                    estimatedRespawnsPerHour += slotEstimatedRespawnsPerHour;
                }
            } else {
                respawnRateKnown = false;
            }
        }

        for (qsizetype i = 0; i < m_fieldRows.size(); ++i) {
            const auto &field = m_fieldRows[i];
            auto &total = totals[i];
            const QVariant value = known ? creature->values.value(field.id) : QVariant{};
            double number = 0.0;
            const bool hasNumber = field.type == QLatin1String("number") && numeric(value, &number);
            if (hasNumber) {
                total.knownWeight += weight;
                total.rawTotal += number * weight;
            }
            if (hasNumber && !field.summary.isEmpty()) {
                total.number += number * weight;
                total.weight += weight;
            } else if (field.summary == QLatin1String("mix")) {
                QSet<QString> categories;
                for (const auto &part : parts(value))
                    if (!part.toString().isEmpty()) categories.insert(part.toString());
                if (!categories.isEmpty()) total.weight += weight;
                for (const auto &category : categories) total.mix[category] += weight;
            }
            if (field.hourly && slotCanRespawn) {
                total.hourlyEligible = true;
                total.hourlyKnown &= hasNumber && entry.intervalSeconds > 0;
                if (hasNumber && entry.intervalSeconds > 0)
                    total.hourly += number * slotRespawnsPerHour;
                if (hasNumber && secondsPerKill > 0.0)
                    total.estimatedHourly += number * slotEstimatedRespawnsPerHour;
            }
        }
    }

    QVariantMap values;
    QVariantMap hourly;
    QVariantMap estimatedHourly;
    QVariantMap mixes;
    QVariantMap rawTotals;
    QSet<QString> completeNumericFields;
    QStringList partial;
    for (qsizetype i = 0; i < m_fieldRows.size(); ++i) {
        const auto &field = m_fieldRows[i];
        const auto &total = totals[i];
        if (total.weight > 0 && total.weight + 1e-9 < rosterWeight) partial.append(field.label);
        if (field.type == QLatin1String("number") && total.knownWeight > 0
            && total.knownWeight + 1e-9 >= rosterWeight && std::isfinite(total.number))
            rawTotals.insert(field.id, total.rawTotal);
        if (field.type == QLatin1String("number") && rosterWeight > 0
            && total.knownWeight + 1e-9 >= rosterWeight)
            completeNumericFields.insert(field.id);
        if (field.type == QLatin1String("number") && total.weight > 0 && std::isfinite(total.number))
            values.insert(field.id, field.summary == QLatin1String("average") ? total.number / total.weight : total.number);
        if (!total.mix.isEmpty()) {
            auto ordered = total.mix.keys();
            std::sort(ordered.begin(), ordered.end(), [&](const QString &a, const QString &b) {
                if (total.mix.value(a) != total.mix.value(b)) return total.mix.value(a) > total.mix.value(b);
                const auto aRank = field.order.indexOf(a);
                const auto bRank = field.order.indexOf(b);
                if (aRank != bRank) return aRank > bRank;
                return a < b;
            });
            QVariantList distribution;
            for (const auto &category : ordered)
                distribution.append(QVariantMap{{"value", category}, {"count", total.mix.value(category)}});
            mixes.insert(field.id, distribution);
            values.insert(field.id, ordered.constFirst());
        }
        if (field.hourly && roster.supportsSteadyRateProxy && roster.placementKnown && total.hourlyEligible
            && total.hourlyKnown && std::isfinite(total.hourly))
            hourly.insert(field.id, total.hourly);
    }

    double paceScale = 1.0;
    if (secondsPerKill > 0.0 && respawnRateKnown) {
        const double killTimeLimit = 3600.0 / secondsPerKill;
        if (estimatedRespawnsPerHour > killTimeLimit && estimatedRespawnsPerHour > 0.0) {
            paceScale = killTimeLimit / estimatedRespawnsPerHour;
            estimatedRespawnsPerHour = killTimeLimit;
        }
        for (qsizetype i = 0; i < m_fieldRows.size(); ++i) {
            const auto &field = m_fieldRows[i];
            const auto &total = totals[i];
            if (field.hourly && total.hourlyKnown
                && std::isfinite(total.estimatedHourly)) {
                estimatedHourly.insert(field.id, total.estimatedHourly * paceScale);
            }
        }
    }

    for (const auto &field : m_fieldRows) {
        if (field.derived.isEmpty()) continue;
        const QString op = stringValue(field.derived, QStringLiteral("op"));
        double derived = 0.0;
        bool valid = true;
        if (op == QLatin1String("ratio")) {
            const auto valueFor = [&](const QJsonObject &reference, double *value) {
                if (reference.value(QStringLiteral("roster")).toString()
                    == QLatin1String("respawnsPerHour")) {
                    return respawnRateKnown && std::isfinite(respawnsPerHour)
                        && numeric(respawnsPerHour, value);
                }
                if (reference.value(QStringLiteral("geometry")).toString()
                    == QLatin1String("walkableTiles")) {
                    if (roster.walkableTileCount && *roster.walkableTileCount > 0) {
                        *value = static_cast<double>(*roster.walkableTileCount);
                        return true;
                    }
                    return false;
                }
                const QString id = stringValue(reference, QStringLiteral("field"));
                const QString source = stringValue(reference, QStringLiteral("source"));
                if (source != QLatin1String("hourly") && !completeNumericFields.contains(id))
                    return false;
                const QVariantMap *sourceValues = source == QLatin1String("total") ? &rawTotals
                    : source == QLatin1String("hourly") ? &hourly : &values;
                return numeric(sourceValues->value(id), value);
            };
            double numerator = 0.0;
            double denominator = 0.0;
            valid = valueFor(field.derived.value(QStringLiteral("numerator")).toObject(), &numerator)
                && valueFor(field.derived.value(QStringLiteral("denominator")).toObject(), &denominator)
                && denominator != 0.0;
            if (valid) {
                derived = numerator / denominator
                    * field.derived.value(QStringLiteral("scale")).toDouble(1.0);
                valid = std::isfinite(derived);
            }
        } else if (op == QLatin1String("weightedMedianIndex")) {
            double weighted = 0.0;
            double weightTotal = 0.0;
            for (const auto &inputValue : field.derived.value(QStringLiteral("inputs")).toArray()) {
                const auto input = inputValue.toObject();
                const QString id = stringValue(input, QStringLiteral("field"));
                const double weight = input.value(QStringLiteral("weight")).toDouble();
                double value = 0.0;
                double baseline = 0.0;
                if (!numeric(values.value(id), &value)
                    || !completeNumericFields.contains(id)
                    || !numeric(m_positiveBaselineMedians.value(id), &baseline) || baseline <= 0.0) {
                    valid = false;
                    break;
                }
                weighted += weight * value / baseline;
                weightTotal += weight;
            }
            valid = valid && weightTotal > 0.0;
            if (valid) {
                derived = 100.0 * weighted / weightTotal;
                valid = std::isfinite(derived);
            }
        }
        if (valid) {
            values.insert(field.id, derived);
            completeNumericFields.insert(field.id);
        }
    }

    QVariantList monsterRows;
    for (const auto &creature : std::as_const(creatures)) {
        monsterRows.append(QVariantMap{{"name", creature.name}, {"known", creature.known},
                                      {"expectedCount", creature.weight}, {"uncertain", creature.uncertain},
                                      {"values", creature.values}});
    }
    QVariantList floorRows;
    for (auto floor = floors.cbegin(); floor != floors.cend(); ++floor)
        floorRows.append(QVariantMap{{"z", floor.key()}, {"count", floor.value()}});

    QVariantMap result{{"key", roster.key}, {"name", roster.name}, {"source", roster.source},
                       {"type", roster.type}, {"isArea", area}, {"areaTileCount", roster.areaTileCount},
                       {"monsterCount", roster.monsters.size()}, {"knownMonsterCount", knownCount},
                       {"fields", values}, {"hourly", hourly}, {"mixes", mixes}, {"uncertain", uncertain},
                       {"floors", floorRows}};
    if (respawnRateKnown && std::isfinite(respawnsPerHour))
        result.insert(QStringLiteral("respawnsPerHour"), respawnsPerHour);
    if (secondsPerKill > 0.0 && respawnRateKnown && std::isfinite(estimatedRespawnsPerHour)) {
        result.insert(QStringLiteral("estimatedRespawnsPerHour"), estimatedRespawnsPerHour);
        result.insert(QStringLiteral("estimatedHourly"), estimatedHourly);
    }
    QStringList completeFields = completeNumericFields.values();
    result.insert(QStringLiteral("_completeNumericFields"), completeFields);
    if (roster.walkableTileCount)
        result.insert(QStringLiteral("walkableTileCount"), *roster.walkableTileCount);
    if (uncertain)
        result.insert("uncertainty", QStringLiteral("Some creature locations or stats are missing."));
    if (!partial.isEmpty())
        result.insert("summaryNotice", QStringLiteral("Missing for some creatures: %1").arg(partial.join(QStringLiteral(", "))));
    if (includeMonsters) {
        result.insert("monsters", monsterRows);
        result.insert("metricNotes", m_notes);
    }
    return result;
}

QVariantMap SpawnCatalogue::analyzeRoster(const SpawnAnalysisRosters::Roster &roster, bool area) const
{
    auto result = analyze(roster, area, true);
    result.remove(QStringLiteral("_completeNumericFields"));
    applyCategory(result);
    return result;
}

QVariantMap SpawnCatalogue::analyzeRosterForComparison(
    const SpawnAnalysisRosters::Roster &roster, bool area,
    double secondsPerKill) const
{
    auto result = analyze(roster, area, false, secondsPerKill);
    result.remove(QStringLiteral("monsters"));
    result.remove(QStringLiteral("metricNotes"));
    applyCategory(result);
    return result;
}

void SpawnCatalogue::buildBaseline(const QVector<SpawnAnalysisRosters::Roster> &rosters)
{
    m_zoneSummaries.clear();
    m_gaps.clear();
    m_baselineMedians.clear();
    m_positiveBaselineMedians.clear();
    m_peerMedians.clear();

    const bool hasIndex = std::any_of(m_fieldRows.cbegin(), m_fieldRows.cend(),
                                      [](const Field &field) { return field.needsIndexBaseline; });
    if (hasIndex) {
        QHash<QString, QVector<double>> positiveSamples;
        for (const auto &roster : rosters) {
            const auto summary = analyze(roster, false, false);
            if (summary.value("uncertain").toBool()) continue;
            const auto values = summary.value("fields").toMap();
            for (const auto &id : summary.value(QStringLiteral("_completeNumericFields")).toStringList()) {
                double value = 0.0;
                if (numeric(values.value(id), &value) && value > 0.0)
                    positiveSamples[id].append(value);
            }
        }
        for (auto it = positiveSamples.cbegin(); it != positiveSamples.cend(); ++it)
            m_positiveBaselineMedians.insert(it.key(), median(it.value()));
    }

    QHash<QString, QVector<double>> samples;
    QHash<QString, QVector<double>> peerSamples;
    QHash<QString, QHash<QString, int>> coverageCounts;
    QHash<QString, QHash<QString, int>> availabilityCounts;
    QSet<QString> placed;
    for (const auto &roster : rosters) {
        auto summary = analyze(roster, false, false);
        const QStringList complete = summary.value(QStringLiteral("_completeNumericFields")).toStringList();
        QStringList incomplete;
        for (const Field &field : m_fieldRows)
            if (field.type == QLatin1String("number") && !complete.contains(field.id))
                incomplete.append(field.id);
        summary.insert(QStringLiteral("completeFields"), complete);
        summary.insert(QStringLiteral("incompleteFields"), incomplete);
        summary.remove(QStringLiteral("_completeNumericFields"));
        const auto values = summary.value("fields").toMap();
        if (!summary.value("uncertain").toBool()) {
            for (auto it = values.cbegin(); it != values.cend(); ++it) {
                double n = 0.0;
                if (numeric(it.value(), &n)) samples[it.key()].append(n);
            }
            QSet<QString> countedGroups;
            for (const auto &rule : m_categoryRules) {
                for (const auto &entry : rule.toObject().value("all").toArray()) {
                    const auto condition = entry.toObject();
                    if (condition.value("compareTo").toString() != QLatin1String("median")) continue;
                    const auto key = peerKey(condition, values);
                    if (key.isEmpty() || countedGroups.contains(key)) continue;
                    double n = 0.0;
                    if (numeric(values.value(condition.value("field").toString()), &n)) {
                        countedGroups.insert(key);
                        peerSamples[key].append(n);
                    }
                }
            }
        }
        m_zoneSummaries.append(summary);
        QHash<QString, QSet<QString>> seen;
        for (const auto &entry : roster.monsters) {
            const auto key = creatureKey(entry.name);
            const auto creature = m_creatures.constFind(key);
            if (creature == m_creatures.cend() || creature->excludedFromCoverage) continue;
            placed.insert(key);
            for (const auto &field : m_fieldRows) {
                if (!field.hasCoverage) continue;
                for (const auto &value : parts(creature->values.value(field.id))) {
                    const auto bucket = coverageBucket(field, value);
                    if (!bucket.isEmpty()) seen[field.id].insert(bucket);
                }
            }
        }
        for (auto it = seen.cbegin(); it != seen.cend(); ++it)
            for (const auto &bucket : it.value()) ++coverageCounts[it.key()][bucket];
    }
    for (auto it = samples.cbegin(); it != samples.cend(); ++it)
        m_baselineMedians.insert(it.key(), median(it.value()));
    for (auto it = peerSamples.cbegin(); it != peerSamples.cend(); ++it)
        m_peerMedians.insert(it.key(), median(it.value()));
    for (auto &entry : m_zoneSummaries) {
        auto summary = entry.toMap();
        applyCategory(summary);
        entry = summary;
    }

    for (auto it = m_creatures.cbegin(); it != m_creatures.cend(); ++it) {
        if (it->excludedFromCoverage) continue;
        if (!m_coverageLabel.isEmpty() && !placed.contains(it.key()))
            m_gaps.append(QVariantMap{{"kind", "unusedEntry"}, {"name", it->name}, {"values", it->values}});
        for (const auto &field : m_fieldRows) {
            if (!field.hasCoverage) continue;
            QSet<QString> seen;
            for (const auto &value : parts(it->values.value(field.id))) {
                const auto bucket = coverageBucket(field, value);
                if (!bucket.isEmpty()) seen.insert(bucket);
            }
            for (const auto &bucket : seen) ++availabilityCounts[field.id][bucket];
        }
    }
    for (const auto &field : m_fieldRows) {
        if (!field.hasCoverage) continue;
        const auto availability = availabilityCounts.value(field.id);
        const auto used = coverageCounts.value(field.id);
        for (auto it = availability.cbegin(); it != availability.cend(); ++it)
            m_gaps.append(QVariantMap{{"kind", field.id}, {"name", it.key()}, {"value", it.key()},
                                      {"zoneCount", used.value(it.key())}, {"availableMonsterCount", it.value()}});
    }
    std::sort(m_gaps.begin(), m_gaps.end(), [](const QVariant &a, const QVariant &b) {
        const auto x = a.toMap();
        const auto y = b.toMap();
        if (x.value("kind") != y.value("kind")) return x.value("kind").toString() < y.value("kind").toString();
        if (x.value("zoneCount") != y.value("zoneCount")) return x.value("zoneCount").toInt() < y.value("zoneCount").toInt();
        return x.value("name").toString().localeAwareCompare(y.value("name").toString()) < 0;
    });
}
