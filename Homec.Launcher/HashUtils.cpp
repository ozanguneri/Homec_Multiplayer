#include "HashUtils.h"

#include <QFile>
#include <QCryptographicHash>

namespace HashUtils
{

QString computeSHA256(const QString& filePath)
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly))
        return {};

    QCryptographicHash hash(QCryptographicHash::Sha256);
    // Read in 64 KB chunks to keep memory usage low on large files
    constexpr qint64 ChunkSize = 65536;
    while (!file.atEnd()) {
        const QByteArray chunk = file.read(ChunkSize);
        if (chunk.isEmpty())
            break;
        hash.addData(chunk);
    }
    return QString::fromLatin1(hash.result().toHex());
}

bool verifyFile(const QString& filePath, const QString& expectedHash)
{
    if (expectedHash.isEmpty())
        return true;
    return computeSHA256(filePath).compare(expectedHash, Qt::CaseInsensitive) == 0;
}

} // namespace HashUtils
