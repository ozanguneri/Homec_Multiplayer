#include "LauncherLog.h"

#include <QTextStream>
#include <QMutexLocker>

// ── Static members ──────────────────────────────────────────────
QFile         LauncherLog::s_file;
QMutex        LauncherLog::s_mutex;
LauncherLog::Level LauncherLog::s_minLevel = LauncherLog::Info;
bool          LauncherLog::s_initialised   = false;

// ────────────────────────────────────────────────────────────────
void LauncherLog::init(const QString& filePath)
{
    QMutexLocker lock(&s_mutex);
    if (s_initialised) return;

    s_file.setFileName(filePath);
    s_initialised = s_file.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text);

    if (s_initialised) {
        QTextStream ts(&s_file);
        ts << "\n========== Homec Launcher started "
           << QDateTime::currentDateTime().toString(Qt::ISODate)
           << " ==========\n";
        ts.flush();
    }
}

void LauncherLog::shutdown()
{
    QMutexLocker lock(&s_mutex);
    if (s_initialised && s_file.isOpen()) {
        QTextStream ts(&s_file);
        ts << "========== Shutdown "
           << QDateTime::currentDateTime().toString(Qt::ISODate)
           << " ==========\n";
        ts.flush();
        s_file.close();
    }
    s_initialised = false;
}

// ────────────────────────────────────────────────────────────────
void LauncherLog::debug(const QString& msg)   { write(Debug,   msg); }
void LauncherLog::info(const QString& msg)    { write(Info,    msg); }
void LauncherLog::warning(const QString& msg) { write(Warning, msg); }
void LauncherLog::error(const QString& msg)   { write(Error,   msg); }

void LauncherLog::setMinLevel(Level level)
{
    QMutexLocker lock(&s_mutex);
    s_minLevel = level;
}

// ────────────────────────────────────────────────────────────────
void LauncherLog::write(Level level, const QString& msg)
{
    QMutexLocker lock(&s_mutex);
    if (!s_initialised || level < s_minLevel) return;

    QTextStream ts(&s_file);
    ts << QDateTime::currentDateTime().toString("hh:mm:ss.zzz")
       << " [" << levelTag(level) << "] " << msg << "\n";
    ts.flush();
}

const char* LauncherLog::levelTag(Level level)
{
    switch (level) {
    case Debug:   return "DBG";
    case Info:    return "INF";
    case Warning: return "WRN";
    case Error:   return "ERR";
    }
    return "???";
}
