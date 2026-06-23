#pragma once

#include <QObject>
#include <QVector>
#include "DownloadManager.h"

class QNetworkAccessManager;
class QNetworkReply;

/// Orchestrates the full patch lifecycle:
///   manifest fetch → local validation → download → verify.
class PatchManager : public QObject
{
    Q_OBJECT
public:
    explicit PatchManager(QObject* parent = nullptr);
    ~PatchManager() override = default;

    void setManifestUrl(const QString& url);
    void setBaseDownloadUrl(const QString& url);
    void setGameDirectory(const QString& dir);
    QString gameDirectory() const { return m_gameDirectory; }

    void checkForUpdates();
    void startPatching();
    void cancel();

    bool    isUpToDate()    const { return m_isUpToDate; }
    QString remoteVersion() const { return m_remoteVersion; }

signals:
    void manifestLoaded(const QString& version, int fileCount);
    void validationProgress(int current, int total);
    void validationComplete(int filesToUpdate);
    void patchStarted();
    void downloadFileStarted(const QString& fileName);
    void downloadProgress(qint64 downloaded, qint64 total, int percent);
    void downloadFileFinished(const QString& fileName);
    void patchComplete(bool success);
    void errorOccurred(const QString& error);
    void upToDate();

private:
    struct ManifestEntry
    {
        QString path;
        qint64  size = 0;
        QString hash;
    };

    void onManifestReply(QNetworkReply* reply);
    void validateLocalFiles();

    QNetworkAccessManager* m_nam        = nullptr;
    DownloadManager*       m_downloader = nullptr;

    QString m_manifestUrl;
    QString m_baseDownloadUrl;
    QString m_gameDirectory;
    QString m_remoteVersion;

    QVector<ManifestEntry>              m_manifest;
    QVector<DownloadManager::FileEntry> m_filesToUpdate;
    bool m_isUpToDate = false;
};
