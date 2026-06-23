#pragma once

#include <QString>

class QSettings;

/// Persistent launcher configuration backed by an INI file (launcher.ini).
/// All values have sensible defaults; first launch works out of the box.
class LauncherConfig
{
public:
    LauncherConfig();
    ~LauncherConfig();

    // ── Patch server ────────────────────────────────
    QString manifestUrl() const;
    void    setManifestUrl(const QString& url);
    QString baseDownloadUrl() const;
    void    setBaseDownloadUrl(const QString& url);

    // ── Game paths ──────────────────────────────────
    QString gameDirectory() const;
    void    setGameDirectory(const QString& dir);
    QString gameExecutable() const;
    void    setGameExecutable(const QString& exe);

    // ── External links ──────────────────────────────
    QString websiteUrl() const;
    QString forumUrl() const;
    QString socialUrl() const;
    QString voteUrl() const;
    QString supportUrl() const;
    QString newsUrl() const;
    void    setNewsUrl(const QString& url);

    // ── Behaviour ───────────────────────────────────
    bool minimizeOnPlay() const;
    void setMinimizeOnPlay(bool v);
    bool showPatchNotes() const;
    void setShowPatchNotes(bool v);

    // ── Persisted state ─────────────────────────────
    QString lastKnownVersion() const;
    void    setLastKnownVersion(const QString& ver);

private:
    LauncherConfig(const LauncherConfig&) = delete;
    LauncherConfig& operator=(const LauncherConfig&) = delete;

    QSettings* m_s;
};
