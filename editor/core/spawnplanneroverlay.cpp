#include "spawnplanneroverlay.h"

#include <QColor>
#include <QLocale>
#include <QSet>
#include <QVariantMap>

#include <algorithm>
#include <cmath>
#include <optional>

namespace SpawnPlannerOverlay {
namespace {

const QString unknownColor = QStringLiteral("#9099a4");
const QStringList numberColors{QStringLiteral("#315896"), QStringLiteral("#48a2c2"),
    QStringLiteral("#8accbe"), QStringLiteral("#f4ce72"), QStringLiteral("#d37735")};

struct Field {
    QVariantMap descriptor;
    QString id;
    bool numeric = false;
    std::optional<double> minimum;
    std::optional<double> maximum;
    QStringList categories;
};

QVariant knownValue(const QVariantMap &zone, const QString &id)
{
    if (zone.value(QStringLiteral("uncertain")).toBool()
        || zone.value(QStringLiteral("incompleteFields")).toStringList().contains(id)) return {};
    return zone.value(QStringLiteral("fields")).toMap().value(id);
}

std::optional<double> finiteValue(const QVariant &value)
{
    bool ok = false;
    const double number = value.toDouble(&ok);
    if (!ok || value.isNull() || !std::isfinite(number)) return std::nullopt;
    return number;
}

QStringList categoriesFor(const QVariantMap &zone, const QString &id)
{
    const QString dominant = knownValue(zone, id).toString();
    if (dominant.isEmpty()) return {};
    QStringList values{dominant};
    const auto mix = zone.value(QStringLiteral("mixes")).toMap().value(id).toList();
    for (const auto &entry : mix) {
        const QString name = entry.toMap().value(QStringLiteral("value")).toString();
        if (!name.isEmpty() && !values.contains(name)) values.append(name);
    }
    return values;
}

bool matches(const QVariantMap &zone, const Field &field, const QVariantMap &rule)
{
    const auto value = knownValue(zone, field.id);
    const auto expected = rule.value(QStringLiteral("value"));
    const auto op = rule.value(QStringLiteral("op")).toString();
    if (!value.isValid() || value.isNull()) return false;
    if (!field.numeric) {
        if (expected.toString().isEmpty()) return false;
        if (op == QLatin1String("contains"))
            return categoriesFor(zone, field.id).contains(expected.toString());
        return op == QLatin1String("eq") && value.toString() == expected.toString();
    }
    const auto number = finiteValue(value);
    const auto target = finiteValue(expected);
    if (!number || !target) return false;
    if (op == QLatin1String("lt")) return *number < *target;
    if (op == QLatin1String("lte")) return *number <= *target;
    if (op == QLatin1String("gte")) return *number >= *target;
    if (op == QLatin1String("gt")) return *number > *target;
    return op == QLatin1String("eq") && *number == *target;
}

QString formatBound(double value, const Field &field)
{
    const int decimals = field.descriptor.value(QStringLiteral("decimals")).toInt();
    const auto text = QLocale().toString(value, 'f', qBound(0, decimals, 6));
    const QString unit = field.descriptor.value(QStringLiteral("unit")).toString();
    return unit.isEmpty() ? text : text + QLatin1Char(' ') + unit;
}

void appendLegend(QVariantList &legend, const QString &label, const QString &color)
{
    legend.append(QVariantMap{{QStringLiteral("label"), label}, {QStringLiteral("color"), color}});
}

} // namespace

Result build(const QVariantList &definitions, const QVariantList &zones,
             const QString &fieldId, const QVariantList &filters)
{
    Result result;
    QHash<QString, Field> fields;
    for (const auto &definition : definitions) {
        Field field;
        field.descriptor = definition.toMap();
        field.id = field.descriptor.value(QStringLiteral("id")).toString();
        const auto type = field.descriptor.value(QStringLiteral("type")).toString();
        field.numeric = type == QLatin1String("number");
        if (field.id.isEmpty() || (!field.numeric && type != QLatin1String("category"))
            || (field.descriptor.value(QStringLiteral("summary")).toString().isEmpty()
                && field.descriptor.value(QStringLiteral("derived")).toMap().isEmpty())) continue;

        QSet<QString> categories;
        for (const auto &row : zones) {
            const auto zone = row.toMap();
            if (!field.numeric) {
                for (const auto &category : categoriesFor(zone, field.id)) categories.insert(category);
                continue;
            }
            if (const auto number = finiteValue(knownValue(zone, field.id))) {
                field.minimum = field.minimum ? std::min(*field.minimum, *number) : *number;
                field.maximum = field.maximum ? std::max(*field.maximum, *number) : *number;
            }
        }
        field.categories = categories.values();
        std::sort(field.categories.begin(), field.categories.end());
        field.descriptor.insert(QStringLiteral("categories"), field.categories);
        result.fields.append(field.descriptor);
        fields.insert(field.id, field);
    }

    const auto selected = fields.constFind(fieldId);
    if (selected == fields.cend()) return result;
    const auto &field = selected.value();
    QHash<QString, QString> categoryColors;
    const bool hasRange = field.numeric && field.minimum && field.maximum
        && *field.minimum < *field.maximum;
    if (hasRange) {
        const auto bound = [&](double fraction) {
            return (1.0 - fraction) * *field.minimum + fraction * *field.maximum;
        };
        for (qsizetype i = 0; i < numberColors.size(); ++i) {
            const auto lower = formatBound(bound(double(i) / numberColors.size()), field);
            const auto upper = formatBound(bound(double(i + 1) / numberColors.size()), field);
            const QString label = lower == upper ? lower
                : QStringLiteral("%1 to %2").arg(lower, upper);
            appendLegend(result.legend, label, numberColors.at(i));
        }
    } else if (field.minimum) {
        appendLegend(result.legend, formatBound(*field.minimum, field), numberColors.at(2));
    } else if (!field.numeric) {
        for (qsizetype i = 0; i < field.categories.size(); ++i) {
            const auto color = QColor::fromHsv(static_cast<int>((i * 137) % 360), 144, 221).name();
            categoryColors.insert(field.categories.at(i), color);
            appendLegend(result.legend, field.categories.at(i), color);
        }
    }
    appendLegend(result.legend, QStringLiteral("No complete data"), unknownColor);

    for (const auto &row : zones) {
        const auto zone = row.toMap();
        const QString key = zone.value(QStringLiteral("key")).toString();
        if (key.isEmpty()) continue;
        const auto passes = [&](const QVariant &value) {
            const auto rule = value.toMap();
            const auto filterField = fields.constFind(rule.value(QStringLiteral("fieldId")).toString());
            return filterField != fields.cend() && matches(zone, filterField.value(), rule);
        };
        if (!std::all_of(filters.cbegin(), filters.cend(), passes)) continue;

        const auto value = knownValue(zone, field.id);
        QString color = unknownColor;
        if (!field.numeric) {
            color = categoryColors.value(value.toString(), unknownColor);
        } else if (const auto number = finiteValue(value)) {
            int index = 2;
            if (hasRange) {
                // Halve both differences so extreme finite input ranges do not overflow.
                const double low = *field.minimum / 2.0;
                const double range = *field.maximum / 2.0 - low;
                if (range > 0.0)
                    index = qBound(0, int(5.0 * ((*number / 2.0 - low) / range)), 4);
            }
            color = numberColors.at(index);
        }
        result.colors.insert(key, color);
    }
    return result;
}

} // namespace SpawnPlannerOverlay
