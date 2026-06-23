#include "DownloadManager.h"
#include "HashUtils.h"

#include <QDir>
#include <QFileInfo>
#include <QTimer>

// ────────────────────────────────────────────────────────────────
DownloadManager::DownloadManager(QObject* parent)
    : QObject(parent)
    , m_nam(new QNetworkAccessManager(this))
{}

DownloadManager::~DownloadManager()
{
    cancel();
}

// ────────────────────────────────────────────────────────────────
void DownloadManager::setBaseUrl(const QString& baseUrl)
{
    m_baseUrl = baseUrl;
    if (!m_baseUrl.endsWith('/'))
        m_baseUrl += '/';
}

void DownloadManager::downloadFiles(const QVector<FileEntry>& files)
{
    m_queue                = files;
    m_currentIndex         = -1;
    m_retryCount           = 0;
    m_cancelled            = false;
    m_totalBytesDownloaded = 0;
    m_totalBytesExpected   = 0;

    for (const auto& f : files)
        m_totalBytesExpected += f.expectedSize;

    startNextFile();
}

void DownloadManager::cancel()
{
    m_cancelled = true;
    if (m_currentReply) {
        m_currentReply->abort();
        m_currentReply->deleteLater();
        m_currentReply = nullptr;
    }
    cleanupFile();
}

// ────────────────────────────────────────────────────────────────
//  Internal
// ────────────────────────────────────────────────────────────────
void DownloadManager::startNextFile()
{
    if (m_cancelled) return;

    ++m_currentIndex;
    m_retryCount       = 0;
    m_currentFileBytes = 0;

    if (m_currentIndex >= m_queue.size()) {
        emit allFinished(true);
        return;
    }

    const auto& entry = m_queue[m_currentIndex];
    const QString fileName = QFileInfo(entry.localPath).fileName();
    emit fileStarted(fileName);

    // Ensure the target directory tree exists
    QDir().mkpath(QFileInfo(entry.localPath).absolutePath());

    m_outputFile = new QFile(entry.localPath);
    if (!m_outputFile->open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        emit errorOccurred(
            QStringLiteral("Cannot open for writing: %1").arg(entry.localPath));
        delete m_outputFile;
        m_outputFile = nullptr;
        startNextFile();
        return;
    }

    QUrl url(m_baseUrl + entry.remoteRelativePath);
    QNetworkRequest req(url);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                     QNetworkRequest::NoLessSafeRedirectPolicy);

    m_currentReply = m_nam->get(req);
    connect(m_currentReply, &QNetworkReply::readyRead,
            this, &DownloadManager::onReadyRead);
    connect(m_currentReply, &QNetworkReply::downloadProgress,
            this, &DownloadManager::onFileDownloadProgress);
    connect(m_currentReply, &QNetworkReply::finished,
            this, &DownloadManager::onCurrentFileFinished);
}

void DownloadManager::retryCurrentFile()
{
    if (m_cancelled) return;

    ++m_retryCount;
    if (m_retryCount >= MaxRetries) {
        const auto& entry = m_queue[m_currentIndex];
        emit errorOccurred(
            QStringLiteral("Download failed after %1 retries: %2")
                .arg(MaxRetries)
                .arg(QFileInfo(entry.localPath).fileName()));
        emit allFinished(false);
        return;
    }

    // Roll back the partial byte count
    m_totalBytesDownloaded -= m_currentFileBytes;
    m_currentFileBytes = 0;

    const auto& entry = m_queue[m_currentIndex];
    m_outputFile = new QFile(entry.localPath);
    if (!m_outputFile->open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        emit errorOccurred(
            QStringLiteral("Cannot open for writing: %1").arg(entry.localPath));
        emit allFinished(false);
        return;
    }

    QUrl url(m_baseUrl + entry.remoteRelativePath);
    QNetworkRequest req(url);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                     QNetworkRequest::NoLessSafeRedirectPolicy);

    m_currentReply = m_nam->get(req);
    connect(m_currentReply, &QNetworkReply::readyRead,
            this, &DownloadManager::onReadyRead);
    connect(m_currentReply, &QNetworkReply::downloadProgress,
            this, &DownloadManager::onFileDownloadProgress);
    connect(m_currentReply, &QNetworkReply::finished,
            this, &DownloadManager::onCurrentFileFinished);
}

// ────────────────────────────────────────────────────────────────
//  Network slots
// ────────────────────────────────────────────────────────────────
void DownloadManager::onReadyRead()
{
    if (m_outputFile && m_currentReply)
        m_outputFile->write(m_currentReply->readAll());
}

void DownloadManager::onFileDownloadProgress(qint64 received, qint64 total)
{
    const qint64 delta = received - m_currentFileBytes;
    m_currentFileBytes      = received;
    m_totalBytesDownloaded += delta;

    emit fileProgress(received, total);

    const int pct = m_totalBytesExpected > 0
        ? static_cast<int>((m_totalBytesDownloaded * 100) / m_totalBytesExpected)
        : 0;
    emit overallProgress(m_totalBytesDownloaded, m_totalBytesExpected, pct);
}

void DownloadManager::onCurrentFileFinished()
{
    if (!m_currentReply) return;

    const bool ok = (m_currentReply->error() == QNetworkReply::NoError);
    m_currentReply->deleteLater();
    m_currentReply = nullptr;
    cleanupFile();

    if (!ok) {
        // Network error – retry after a short delay
        QTimer::singleShot(1500, this, &DownloadManager::retryCurrentFile);
        return;
    }

    // Verify hash
    const auto& entry = m_queue[m_currentIndex];
    if (!entry.expectedHash.isEmpty()) {
        if (!HashUtils::verifyFile(entry.localPath, entry.expectedHash)) {
            QFile::remove(entry.localPath);
            QTimer::singleShot(500, this, &DownloadManager::retryCurrentFile);
            return;
        }
    }

    emit fileFinished(QFileInfo(entry.localPath).fileName(), true);
    startNextFile();
}

// ────────────────────────────────────────────────────────────────
void DownloadManager::cleanupFile()
{
    if (m_outputFile) {
        if (m_outputFile->isOpen())
            m_outputFile->close();
        delete m_outputFile;
        m_outputFile = nullptr;
    }
}
