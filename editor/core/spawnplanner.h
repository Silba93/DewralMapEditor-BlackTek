#pragma once

#include "spawncatalogue.h"
#include "spawnanalysisrosters.h"
#include "spawnplannerstore.h"

#include <QObject>
#include <QDateTime>
#include <QHash>
#include <QPointer>
#include <QTimer>
#include <QUrl>
#include <QtQml/qqmlregistration.h>
#include <memory>

class MapView;
class OtbReader;
class OtbmReader;
Q_MOC_INCLUDE("mapview.h")

class SpawnPlanner : public QObject
{
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(QString cataloguePath READ cataloguePath NOTIFY catalogueChanged)
    Q_PROPERTY(int catalogueSize READ catalogueSize NOTIFY catalogueChanged)
    Q_PROPERTY(bool hasCatalogue READ hasCatalogue NOTIFY catalogueChanged)
    Q_PROPERTY(QVariantList fields READ fields NOTIFY catalogueChanged)
    Q_PROPERTY(QString coverageLabel READ coverageLabel NOTIFY catalogueChanged)
    Q_PROPERTY(bool catalogueLoading READ catalogueLoading NOTIFY catalogueChanged)
    Q_PROPERTY(QString errorString READ errorString NOTIFY catalogueChanged)
    Q_PROPERTY(QVariantList zones READ zones NOTIFY overviewChanged)
    Q_PROPERTY(QVariantList gaps READ gaps NOTIFY overviewChanged)
    Q_PROPERTY(QStringList mapDiagnostics READ mapDiagnostics NOTIFY overviewChanged)
    Q_PROPERTY(QVariantMap scope READ scope NOTIFY scopeChanged)
    Q_PROPERTY(QString selectedZoneId READ selectedZoneId NOTIFY scopeChanged)
    Q_PROPERTY(bool paintedAreaSelected READ paintedAreaSelected NOTIFY scopeChanged)
    Q_PROPERTY(QVariantList groups READ groups NOTIFY groupsChanged)
    Q_PROPERTY(QString selectedGroupId READ selectedGroupId NOTIFY groupsChanged)
    Q_PROPERTY(QVariantMap groupReport READ groupReport NOTIFY groupsChanged)
    Q_PROPERTY(QVariantMap comparison READ comparison NOTIFY comparisonChanged)
    Q_PROPERTY(QString plannerFileError READ plannerFileError NOTIFY groupsChanged)
    Q_PROPERTY(bool canSavePlans READ canSavePlans NOTIFY groupsChanged)
    Q_PROPERTY(QVariantList overlayFields READ overlayFields NOTIFY overlayChanged)
    Q_PROPERTY(QVariantList overlayLegend READ overlayLegend NOTIFY overlayChanged)
    Q_PROPERTY(int overlayMatchCount READ overlayMatchCount NOTIFY overlayChanged)

public:
    explicit SpawnPlanner(QObject *parent = nullptr);

    QString cataloguePath() const { return m_cataloguePath; }
    int catalogueSize() const { return m_report.size(); }
    bool hasCatalogue() const { return m_report.isLoaded(); }
    QVariantList fields() const { return m_report.fields(); }
    QString coverageLabel() const { return m_report.coverageLabel(); }
    bool catalogueLoading() const { return !m_loadingPath.isEmpty(); }
    QString errorString() const { return m_error; }
    QVariantList zones() const { return m_zones; }
    QVariantList gaps() const { return m_gaps; }
    QStringList mapDiagnostics() const { return m_mapDiagnostics; }
    QVariantMap scope() const { return m_scope; }
    QString selectedZoneId() const { return m_selectedZone; }
    bool paintedAreaSelected() const { return m_paintedArea; }
    QVariantList groups() const;
    QString selectedGroupId() const { return m_selectedGroup; }
    QVariantMap groupReport() const { return m_groupReport; }
    QVariantMap comparison() const { return m_comparison; }
    QString plannerFileError() const { return m_plannerFileError; }
    bool canSavePlans() const { return !m_mapPath.isEmpty() && !m_sidecarReadFailed; }
    QVariantList overlayFields() const { return m_overlayFields; }
    QVariantList overlayLegend() const { return m_overlayLegend; }
    int overlayMatchCount() const { return m_overlayMatchCount; }

    Q_INVOKABLE void open(MapView *view);
    Q_INVOKABLE void close();
    Q_INVOKABLE void loadCatalogue(const QUrl &file);
    Q_INVOKABLE void loadCatalogueFolder(const QUrl &folder);
    Q_INVOKABLE void reloadCatalogue();
    Q_INVOKABLE void selectZone(const QString &id);
    Q_INVOKABLE void selectBlackTekZone(const QString &sourceFile, const QString &name);
    Q_INVOKABLE void selectPaintedArea();
    Q_INVOKABLE QString createGroup(const QString &name, const QString &purpose);
    Q_INVOKABLE bool renameGroup(const QString &id, const QString &name, const QString &purpose);
    Q_INVOKABLE bool removeGroup(const QString &id);
    Q_INVOKABLE bool addGroupZones(const QString &id, const QStringList &keys);
    Q_INVOKABLE bool removeGroupMember(const QString &id, const QString &key);
    Q_INVOKABLE bool relinkGroupMember(const QString &id, const QString &oldKey, const QString &newKey);
    Q_INVOKABLE void selectGroup(const QString &id);
    Q_INVOKABLE void setBenchmark(const QString &key);
    Q_INVOKABLE void addComparisonColumn(const QString &key);
    Q_INVOKABLE void removeComparisonColumn(const QString &key);
    Q_INVOKABLE void moveComparisonColumn(const QString &key, int index);
    Q_INVOKABLE bool setComparisonSecondsPerKill(const QString &key, double seconds);
    Q_INVOKABLE void setOverlay(const QString &fieldId, const QVariantList &filters = {});
    Q_INVOKABLE void clearOverlay();
    Q_INVOKABLE bool savePlans();

signals:
    void catalogueChanged();
    void overviewChanged();
    void scopeChanged();
    void groupsChanged();
    void comparisonChanged();
    void overlayChanged();

private:
    void attachReader();
    void discoverCatalogue();
    void clearCatalogue();
    void requestCatalogue(const QString &path, bool remember);
    void refreshOverview();
    void publishOverview();
    void refreshScope();
    void clearDocument();
    void loadPlans();
    void refreshGroups();
    void refreshGroupReport();
    void refreshComparison();
    void refreshOverlay();
    bool resolveScope(const QString &key, SpawnAnalysisRosters::Roster *roster,
                      bool *complete = nullptr) const;
    QVariantMap analyzeForComparison(const QString &key, bool *complete,
                                     double secondsPerKill = 0.0) const;
    QJsonObject plansObject() const;

    QPointer<MapView> m_view;
    QPointer<OtbmReader> m_reader;
    QPointer<OtbReader> m_items;
    QTimer m_mapTimer;
    QTimer m_areaTimer;
    QTimer m_comparisonTimer;
    SpawnCatalogue m_report;
    std::unique_ptr<SpawnAnalysisRosters::Index> m_index;
    QVariantList m_zones;
    QVariantList m_gaps;
    QStringList m_mapDiagnostics;
    QVariantMap m_scope;
    struct Group { QString id; QString name; QString purpose; QStringList members; };
    QVector<Group> m_groups;
    QStringList m_comparisonColumns;
    QHash<QString, double> m_secondsPerKill;
    QString m_benchmarkKey;
    QString m_selectedGroup;
    QVariantList m_groupRows;
    QVariantMap m_comparison;
    QVariantMap m_groupReport;
    QString m_plannerFileError;
    QString m_overlayFieldId;
    QVariantList m_overlayFilters;
    QVariantList m_overlayFields;
    QVariantList m_overlayLegend;
    int m_overlayMatchCount = 0;
    bool m_sidecarReadFailed = false;
    QString m_mapPath;
    QString m_cataloguePath;
    QDateTime m_catalogueModified;
    QString m_loadingPath;
    QString m_error;
    QString m_selectedZone;
    quint64 m_request = 0;
    bool m_paintedArea = false;
};
