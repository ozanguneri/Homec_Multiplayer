#pragma once

#include <QObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QFile>
#include <QVector>

/// Downloads a queue of files sequentially with per-file and global progress
/// reporting, hash verification and automatic retry on failure.
class DownloadManager : public QObject
{
    Q_OBJECT
public:
    struct FileEntry
    {
        QString remoteRelativePath;   // path appended to base URL
        QString localPath;            // full local destination path
        qint64  expectedSize = 0;
        QString expectedHash;         // SHA-256 hex (empty = skip check)
    };

    explicit DownloadManager(QObject* parent = nullptr);
    ~DownloadManager() override;

    void setBaseUrl(const QString& baseUrl);
    void downloadFiles(const QVector<FileEntry>& files);
    void cancel();

signals:
    void fileStarted(const QString& fileName);
    void fileProgress(qint64 bytesReceived, qint64 bytesTotal);
    void overallProgress(qint64 bytesDownloaded, qint64 bytesTotal, int percent);
    void fileFinished(const QString& fileName, bool success);
    void allFinished(bool success);
    void errorOccurred(const QString& error);

private slots:
    void onReadyRead();
    void onFileDownloadProgress(qint64 received, qint64 total);
    void onCurrentFileFinished();

private:
    void startNextFile();
    void retryCurrentFile();
    void cleanupFile();

    QNetworkAccessManager* m_nam          = nullptr;
    QNetworkReply*         m_currentReply = nullptr;
    QFile*                 m_outputFile   = nullptr;

    QVector<FileEntry> m_queue;
    int  m_currentIndex          = -1;
    int  m_retryCount            = 0;
    bool m_cancelled             = false;

    QString m_baseUrl;
    qint64  m_totalBytesExpected   = 0;
    qint64  m_totalBytesDownloaded = 0;
    qint64  m_currentFileBytes     = 0;

    static constexpr int MaxRetries = 3;
};
