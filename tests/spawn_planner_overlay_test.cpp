#include "spawnplanneroverlay.h"

#include <QCoreApplication>
#include <QDebug>
#include <QVariantMap>

#include <cstdlib>

namespace {

void expect(bool valid, const char *message)
{
    if (valid) return;
    qCritical() << message;
    std::exit(EXIT_FAILURE);
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const QVariantList fields{
        QVariantMap{{"id", "reward"}, {"label", "Reward"}, {"type", "number"}, {"summary", "sum"}, {"unit", "gold"}},
        QVariantMap{{"id", "style"}, {"label", "Fighting style"}, {"type", "category"}, {"summary", "mix"}}
    };
    const QVariantList mix{QVariantMap{{"value", "Melee"}}, QVariantMap{{"value", "Ranged"}}};
    const QVariantList zones{
        QVariantMap{{"key", "a"}, {"fields", QVariantMap{{"reward", 0}, {"style", "Melee"}}}, {"mixes", QVariantMap{{"style", mix}}}},
        QVariantMap{{"key", "b"}, {"fields", QVariantMap{{"reward", 120}, {"style", "Ranged"}}}},
        QVariantMap{{"key", "c"}, {"fields", QVariantMap{{"reward", 40}, {"style", "Melee"}}}},
        QVariantMap{{"key", "d"}, {"fields", QVariantMap{{"reward", 999}, {"style", "Ranged"}}},
            {"incompleteFields", QStringList{QStringLiteral("reward")}}},
        QVariantMap{{"key", "e"}}
    };

    using SpawnPlannerOverlay::build;
    const auto numbers = build(fields, zones, QStringLiteral("reward"), {});
    expect(numbers.colors.size() == 5 && numbers.colors.value("a") != numbers.colors.value("b"),
           "Include real zero on the numeric scale");
    expect(numbers.colors.value("d") == numbers.colors.value("e") && numbers.colors.value("e") != numbers.colors.value("a"),
           "Show partial and missing numbers in a neutral colour");

    const QVariantList filters{
        QVariantMap{{"fieldId", "reward"}, {"op", "lte"}, {"value", 50}},
        QVariantMap{{"fieldId", "style"}, {"op", "contains"}, {"value", "Ranged"}}
    };
    const auto narrowed = build(fields, zones, QStringLiteral("reward"), filters);
    expect(narrowed.colors.size() == 1 && narrowed.colors.value("a") == numbers.colors.value("a"),
           "AND the filters and accept a category present in the mix");
    expect(narrowed.legend == numbers.legend, "Keep the range stable while filtering");

    const auto categories = build(fields, zones, QStringLiteral("style"), {});
    expect(categories.colors.value("a") == categories.colors.value("c")
           && categories.colors.value("b") == categories.colors.value("d")
           && categories.colors.value("a") != categories.colors.value("b"),
           "Colour by the dominant category and keep independent fields available");
    expect(build(fields, zones, QString{}, {}).legend.isEmpty(), "Clear the legend when the overlay is off");
    return EXIT_SUCCESS;
}
