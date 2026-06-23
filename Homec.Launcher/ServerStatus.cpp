#include "ServerStatus.h"

#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <chrono>

// ────────────────────────────────────────────────────────────────
ServerStatus::ServerStatus(QObject* parent)
    : QObject(parent)
    , m_nam(new QNetworkAccessManager(this))
    , m_timer(new QTimer(this))
{
    m_timer->setSingleShot(false);
    connect(m_timer, &QTimer::timeout, this, &ServerStatus::checkNow);
}

void ServerStatus::setUrl(const QString& url) { m_url = url; }

void ServerStatus::start(int intervalMs)
{
    checkNow();
    m_timer->start(intervalMs);
}

void ServerStatus::stop()
{
    m_timer->stop();
}

void ServerStatus::checkNow()
{
    if (m_url.isEmpty()) return;

    QUrl url{m_url};
    QNetworkRequest req{url};
    req.setTransferTimeout(std::chrono::milliseconds{5000});

    QNetworkReply* reply = m_nam->head(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        const bool ok = (reply->error() == QNetworkReply::NoError);
        reply->deleteLater();

        if (ok != m_online) {
            m_online = ok;
            emit statusChanged(
                m_online,
                m_online ? QStringLiteral("Server Online")
                         : QStringLiteral("Server Offline"));
        }
    });
}
