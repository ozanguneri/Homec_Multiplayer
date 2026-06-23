#pragma once

#include <QString>
#include <QFile>
#include <QMutex>
#include <QDateTime>

/// Simple thread-safe file logger for the launcher.
/// Usage:
///   LauncherLog::init("launcher.log");
///   LauncherLog::info("Patch started");
///   LauncherLog::error("Download failed: %1", reply->errorString());
class LauncherLog
{
public:
    enum Level { Debug, Info, Warning, Error };

    static void init(const QString& filePath);
    static void shutdown();

    static void debug(const QString& msg);
    static void info(const QString& msg);
    static void warning(const QString& msg);
    static void error(const QString& msg);

    static void setMinLevel(Level level);

private:
    static void write(Level level, const QString& msg);
    static const char* levelTag(Level level);

    static QFile   s_file;
    static QMutex  s_mutex;
    static Level   s_minLevel;
    static bool    s_initialised;
};
