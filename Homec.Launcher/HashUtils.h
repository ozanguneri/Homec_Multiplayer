#pragma once

#include <QString>

namespace HashUtils
{
    /// Compute the SHA-256 hex digest of a local file.
    QString computeSHA256(const QString& filePath);

    /// Return true when the file's SHA-256 matches @p expectedHash (case-insensitive).
    bool verifyFile(const QString& filePath, const QString& expectedHash);
}
