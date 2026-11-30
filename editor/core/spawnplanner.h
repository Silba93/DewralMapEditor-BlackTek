#pragma once

#include "spawncatalogue.h"
#include "spawnanalysisrosters.h"

#include <QObject>
#include <QDateTime>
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

    Q_INVOKABLE void open(MapView *view);
    Q_INVOKABLE void close();
    Q_INVOKABLE void loadCatalogue(const QUrl &file);
    Q_INVOKABLE void loadCatalogueFolder(const QUrl &folder);
    Q_INVOKABLE void reloadCatalogue();
    Q_INVOKABLE void selectZone(const QString &id);
    Q_INVOKABLE void selectBlackTekZone(const QString &sourceFile, const QString &name);
    Q_INVOKABLE void selectPaintedArea();

signals:
    void catalogueChanged();
    void overviewChanged();
    void scopeChanged();

private:
    void attachReader();
    void discoverCatalogue();
    void clearCatalogue();
    void requestCatalogue(const QString &path, bool remember);
    void refreshOverview();
    void publishOverview();
    void refreshScope();
    void clearDocument();

    QPointer<MapView> m_view;
    QPointer<OtbmReader> m_reader;
    QPointer<OtbReader> m_items;
    QTimer m_mapTimer;
    QTimer m_areaTimer;
    SpawnCatalogue m_report;
    std::unique_ptr<SpawnAnalysisRosters::Index> m_index;
    QVariantList m_zones;
    QVariantList m_gaps;
    QStringList m_mapDiagnostics;
    QVariantMap m_scope;
    QString m_mapPath;
    QString m_cataloguePath;
    QDateTime m_catalogueModified;
    QString m_loadingPath;
    QString m_error;
    QString m_selectedZone;
    quint64 m_request = 0;
    bool m_paintedArea = false;
};
