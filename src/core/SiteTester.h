#pragma once

#include <QAbstractListModel>
#include <QNetworkAccessManager>
#include <QPointer>
#include <QProcess>
#include <QStringList>
#include <QTimer>
#include <QUrl>
#include "UrlAnalyzer.h"

// Checks one site by running sample links through the same resolver downloads use.
class SiteProbe : public QObject {
    Q_OBJECT
public:
    enum Result { Resolved, NotResolved, Unreachable };

    SiteProbe(const QUrl &homeUrl, const QStringList &samples, QObject *parent = nullptr);
    void start() { tryNextSample(); }

signals:
    void finished(int result, const QString &detail);

private:
    void tryNextSample();
    void analyze(const QString &url);
    void onResolved(MediaInfo *info);
    void sampleFailed(const QString &reason);
    void verifyStream(const QString &url, const QString &referer, bool impersonate = true);
    void checkHomePage();
    void dropAnalyzer();
    void dropProcess();
    void finish(Result result, const QString &detail);

    QUrl m_homeUrl;
    QStringList m_samples;
    int m_nextSample = 0;
    bool m_followedSearchResult = false;
    bool m_done = false;
    QString m_lastError;
    QPointer<UrlAnalyzer> m_analyzer;
    QPointer<QProcess> m_process;
    QNetworkAccessManager m_net;
    QTimer m_timeout;
};

class SiteTester : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(bool testing READ isTesting NOTIFY progressChanged)
    Q_PROPERTY(int completed READ completed NOTIFY progressChanged)
    Q_PROPERTY(int count READ count CONSTANT)

public:
    enum Status { Untested, Testing, Working, NotResolving, Unreachable };
    Q_ENUM(Status)
    enum Roles { NameRole = Qt::UserRole + 1, DomainRole, UrlRole, StatusRole, DetailRole };

    explicit SiteTester(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    bool isTesting() const { return m_testing; }
    int completed() const { return m_completed; }
    int count() const { return static_cast<int>(m_sites.size()); }

    Q_INVOKABLE void testAll();

signals:
    void progressChanged();

private:
    struct Site {
        QString name;
        QString domain;
        QString url;
        QStringList samples;
        Status status = Untested;
        QString detail;
    };

    void startNext();
    void setStatus(int row, Status status, const QString &detail = QString());

    QList<Site> m_sites;
    int m_nextRow = 0;
    int m_completed = 0;
    bool m_testing = false;
};
