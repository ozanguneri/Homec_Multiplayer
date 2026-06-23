#include "PatchManager.h"
#include "HashUtils.h"

#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QFile>
#include <QFileInfo>

// ────────────────────────────────────────────────────────────────
PatchManager::PatchManager(QObject* parent)
    : QObject(parent)
    , m_nam(new QNetworkAccessManager(this))
    , m_downloader(new DownloadManager(this))
{
    // Forward download-level signals so MainWindow can drive its UI
    connect(m_downloader, &DownloadManager::fileStarted,
            this, &PatchManager::downloadFileStarted);
    connect(m_downloader, &DownloadManager::overallProgress,
            this, &PatchManager::downloadProgress);
    connect(m_downloader, &DownloadManager::fileFinished,
            this, &PatchManager::downloadFileFinished);
    connect(m_downloader, &DownloadManager::allFinished,
            this, &PatchManager::patchComplete);
    connect(m_downloader, &DownloadManager::errorOccurred,
            this, &PatchManager::errorOccurred);
}

// ────────────────────────────────────────────────────────────────
void PatchManager::setManifestUrl(const QString& url)    { m_manifestUrl     = url; }
void PatchManager::setBaseDownloadUrl(const QString& url) { m_baseDownloadUrl = url; }
void PatchManager::setGameDirectory(const QString& dir)   { m_gameDirectory   = dir; }

// ────────────────────────────────────────────────────────────────
void PatchManager::checkForUpdates()
{
    QUrl url{m_manifestUrl};
    QNetworkRequest req{url};
    QNetworkReply* reply = m_nam->get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        onManifestReply(reply);
    });
}

void PatchManager::startPatching()
{
    if (m_filesToUpdate.isEmpty()) {
        emit upToDate();
        return;
    }
    m_downloader->setBaseUrl(m_baseDownloadUrl);
    emit patchStarted();
    m_downloader->downloadFiles(m_filesToUpdate);
}

void PatchManager::cancel()
{
    m_downloader->cancel();
}

// ────────────────────────────────────────────────────────────────
//  Manifest handling
// ────────────────────────────────────────────────────────────────
void PatchManager::onManifestReply(QNetworkReply* reply)
{
    reply->deleteLater();

    if (reply->error() != QNetworkReply::NoError) {
        emit errorOccurred(
            QStringLiteral("Cannot reach update server: %1")
                .arg(reply->errorString()));
        return;
    }

    const QByteArray data = reply->readAll();
    const QJsonDocument doc = QJsonDocument::fromJson(data);
    if (!doc.isObject()) {
        emit errorOccurred("Invalid manifest format.");
        return;
    }

    const QJsonObject root = doc.object();
    m_remoteVersion = root.value("version").toString();

    const QJsonArray files = root.value("files").toArray();
    m_manifest.clear();
    m_manifest.reserve(files.size());

    for (const QJsonValue& val : files) {
        const QJsonObject obj = val.toObject();
        ManifestEntry e;
        e.path = obj.value("path").toString();
        e.size = obj.value("size").toInteger();
        e.hash = obj.value("hash").toString();
        m_manifest.append(e);
    }

    emit manifestLoaded(m_remoteVersion, m_manifest.size());

    // Proceed to local validation immediately
    validateLocalFiles();
}

// ────────────────────────────────────────────────────────────────
//  Local file validation
// ────────────────────────────────────────────────────────────────
void PatchManager::validateLocalFiles()
{
    m_filesToUpdate.clear();

    for (int i = 0; i < m_manifest.size(); ++i) {
        const auto& entry = m_manifest[i];
        emit validationProgress(i + 1, m_manifest.size());

        const QString localPath = m_gameDirectory + '/' + entry.path;
        bool needsUpdate = false;

        if (!QFile::exists(localPath)) {
            needsUpdate = true;
        } else if (!entry.hash.isEmpty()) {
            needsUpdate = !HashUtils::verifyFile(localPath, entry.hash);
        }

        if (needsUpdate) {
            DownloadManager::FileEntry fe;
            fe.remoteRelativePath = entry.path;
            fe.localPath          = localPath;
            fe.expectedSize       = entry.size;
            fe.expectedHash       = entry.hash;
            m_filesToUpdate.append(fe);
        }
    }

    if (m_filesToUpdate.isEmpty()) {
        m_isUpToDate = true;
        emit upToDate();
    } else {
        emit validationComplete(m_filesToUpdate.size());
    }
}
