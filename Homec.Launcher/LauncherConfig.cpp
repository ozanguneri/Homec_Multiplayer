#include "LauncherConfig.h"

#include <QSettings>
#include <QCoreApplication>

// ────────────────────────────────────────────────────────────────
LauncherConfig::LauncherConfig()
    : m_s(new QSettings(
          QCoreApplication::applicationDirPath() + "/launcher.ini",
          QSettings::IniFormat))
{}

LauncherConfig::~LauncherConfig()
{
    delete m_s;
}

// ── Patch server ────────────────────────────────────────────────
QString LauncherConfig::manifestUrl() const
{
    return m_s->value("Patch/ManifestUrl",
                      "https://example.com/patch/manifest.json").toString();
}
void LauncherConfig::setManifestUrl(const QString& url)
{
    m_s->setValue("Patch/ManifestUrl", url);
}

QString LauncherConfig::baseDownloadUrl() const
{
    return m_s->value("Patch/BaseDownloadUrl",
                      "https://example.com/patch/files/").toString();
}
void LauncherConfig::setBaseDownloadUrl(const QString& url)
{
    m_s->setValue("Patch/BaseDownloadUrl", url);
}

// ── Game paths ──────────────────────────────────────────────────
QString LauncherConfig::gameDirectory() const
{
    return m_s->value("Game/Directory",
                      QCoreApplication::applicationDirPath() + "/game").toString();
}
void LauncherConfig::setGameDirectory(const QString& dir)
{
    m_s->setValue("Game/Directory", dir);
}

QString LauncherConfig::gameExecutable() const
{
    return m_s->value("Game/Executable", "bin/MMORPGClient.exe").toString();
}
void LauncherConfig::setGameExecutable(const QString& exe)
{
    m_s->setValue("Game/Executable", exe);
}

// ── External links ──────────────────────────────────────────────
QString LauncherConfig::websiteUrl() const
{
    return m_s->value("Links/Website", "https://example.com").toString();
}
QString LauncherConfig::forumUrl() const
{
    return m_s->value("Links/Forum", "https://forum.example.com").toString();
}
QString LauncherConfig::socialUrl() const
{
    return m_s->value("Links/Social", "https://discord.gg/example").toString();
}
QString LauncherConfig::voteUrl() const
{
    return m_s->value("Links/Vote", "https://example.com/vote").toString();
}
QString LauncherConfig::supportUrl() const
{
    return m_s->value("Links/Support", "https://example.com/support").toString();
}
QString LauncherConfig::newsUrl() const
{
    return m_s->value("Links/NewsUrl", "https://example.com/launcher/news.json").toString();
}
void LauncherConfig::setNewsUrl(const QString& url)
{
    m_s->setValue("Links/NewsUrl", url);
}

// ── Behaviour ───────────────────────────────────────────────────
bool LauncherConfig::minimizeOnPlay() const
{
    return m_s->value("Behavior/MinimizeOnPlay", true).toBool();
}
void LauncherConfig::setMinimizeOnPlay(bool v)
{
    m_s->setValue("Behavior/MinimizeOnPlay", v);
}

bool LauncherConfig::showPatchNotes() const
{
    return m_s->value("Behavior/ShowPatchNotes", true).toBool();
}
void LauncherConfig::setShowPatchNotes(bool v)
{
    m_s->setValue("Behavior/ShowPatchNotes", v);
}

// ── Persisted state ─────────────────────────────────────────────
QString LauncherConfig::lastKnownVersion() const
{
    return m_s->value("State/LastKnownVersion").toString();
}
void LauncherConfig::setLastKnownVersion(const QString& ver)
{
    m_s->setValue("State/LastKnownVersion", ver);
}
