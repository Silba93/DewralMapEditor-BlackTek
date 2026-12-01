#ifndef SPAWNCATALOGUE_H
#define SPAWNCATALOGUE_H

#include "spawnanalysisrosters.h"

#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QVariantList>
#include <QVariantMap>

// Evaluates a server-provided spawn catalogue without
// assigning domain-specific meaning to any field ID or value.
class SpawnCatalogue
{
public:
    bool loadFile(const QString &path, QString *error = nullptr);
    bool load(const QJsonObject &root, QString *error = nullptr);
    bool isLoaded() const { return m_loaded; }
    int size() const { return m_creatures.size(); }
    QString coverageLabel() const { return m_coverageLabel; }
    QVariantList fields() const { return m_fields; }

    void buildBaseline(const QVector<SpawnAnalysisRosters::Roster> &rosters);
    QVariantList zoneSummaries() const { return m_zoneSummaries; }
    QVariantList gaps() const { return m_gaps; }
    QVariantMap analyzeRoster(const SpawnAnalysisRosters::Roster &roster,
                              bool area = false) const;
    QVariantMap analyzeRosterForComparison(const SpawnAnalysisRosters::Roster &roster,
                                           bool area = false,
                                           double secondsPerKill = 0.0) const;

private:
    struct Creature {
        QString name;
        QVariantMap values;
        bool excludedFromCoverage = false;
    };
    struct Field {
        QString id;
        QString label;
        QString type;
        QString summary;
        double bandSize = 0.0;
        double bandStart = 0.0;
        int decimals = 0;
        bool hourly = false;
        bool sortable = true;
        bool hasCoverage = false;
        bool integerBands = false;
        bool needsIndexBaseline = false;
        QJsonObject derived;
        QStringList order;
        QVariantMap definition;
    };
    QVariantMap analyze(const SpawnAnalysisRosters::Roster &roster,
                        bool area, bool includeMonsters,
                        double secondsPerKill = 0.0) const;
    QString creatureKey(const QString &name) const;
    static QString normalizedName(const QString &name);
    static bool validValue(const QString &type, const QJsonValue &value);
    static QString coverageBucket(const Field &field, const QVariant &value);
    static double median(QVector<double> values);
    bool conditionMatches(const QJsonObject &condition, const QVariantMap &values) const;
    QJsonObject matchingCategory(const QVariantMap &values) const;
    void applyCategory(QVariantMap &report) const;

    bool m_loaded = false;
    QString m_coverageLabel;
    QStringList m_notes;
    QJsonArray m_categoryRules;
    QVector<Field> m_fieldRows;
    QVariantList m_fields;
    QHash<QString, Creature> m_creatures;
    QHash<QString, QString> m_aliases;
    QVariantList m_zoneSummaries;
    QVariantList m_gaps;
    QVariantMap m_baselineMedians;
    QVariantMap m_positiveBaselineMedians;
    QHash<QString, double> m_peerMedians;
};

#endif
