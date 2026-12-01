#pragma once

#include <QHash>
#include <QString>
#include <QVariantList>

namespace SpawnPlannerOverlay {

struct Result {
    QVariantList fields;
    QVariantList legend;
    QHash<QString, QString> colors;
};

Result build(const QVariantList &fields, const QVariantList &zones,
             const QString &fieldId, const QVariantList &filters);

} // namespace SpawnPlannerOverlay
