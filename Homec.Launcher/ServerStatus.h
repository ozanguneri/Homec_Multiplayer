#pragma once

#include <QObject>
#include <QTimer>

class QNetworkAccessManager;

/// Periodically checks server reachability via HTTP HEAD request
/// and emits a signal when the status changes.
class ServerStatus : public QObject
{
    Q_OBJECT
public:
    explicit ServerStatus(QObject* parent = nullptr);

    void setUrl(const QString& url);
    void start(int intervalMs = 30000);
    void stop();
    void checkNow();

    bool isOnline() const { return m_online; }

signals:
    void statusChanged(bool online, const QString& message);

private:
    QNetworkAccessManager* m_nam   = nullptr;
    QTimer*                m_timer = nullptr;
    QString m_url;
    bool    m_online = false;
};
