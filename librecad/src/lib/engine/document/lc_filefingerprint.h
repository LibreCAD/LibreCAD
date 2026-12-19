// SPDX-License-Identifier: GPL-2.0-or-later
// File ownership checks for LibreCAD recovery copies.
#pragma once

#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>

#ifdef Q_OS_WIN
#include <io.h>
#include <qt_windows.h>
#else
#include <sys/stat.h>
#endif

namespace lc::file {

// File identifiers are local to a volume. Reject aliases with more than one name.
inline QByteArray identity(QFileDevice& file) {
    const int descriptor = file.handle();
    if (descriptor < 0) {
        return {};
    }
#ifdef Q_OS_WIN
    BY_HANDLE_FILE_INFORMATION data{};
    const auto handle = reinterpret_cast<HANDLE>(_get_osfhandle(descriptor));
    if (!GetFileInformationByHandle(handle, &data) || data.nNumberOfLinks != 1) {
        return {};
    }
    const quint64 volume = data.dwVolumeSerialNumber;
    const quint64 id = (quint64(data.nFileIndexHigh) << 32) | data.nFileIndexLow;
#else
    struct stat data{};
    if (fstat(descriptor, &data) != 0 || !S_ISREG(data.st_mode) || data.st_nlink != 1) {
        return {};
    }
    const quint64 volume = data.st_dev;
    const quint64 id = data.st_ino;
#endif
    if (id == 0) {
        return {};
    }
    return QByteArray::number(volume) + ':' + QByteArray::number(id) + ':';
}

// Stream once, optionally copying the same bytes to a staged backup.
inline QByteArray contentDigest(QFile& source, QIODevice* copy = nullptr) {
    QCryptographicHash hash(QCryptographicHash::Sha256);
    const qint64 size = source.size();
    if (size < 0 || source.pos() != 0) {
        return {};
    }
    QByteArray buffer(qMin<qint64>(size, 256 * 1024), Qt::Uninitialized);
    while (source.pos() < size) {
        const qint64 count = source.read(buffer.data(), buffer.size());
        if (count <= 0 || (copy && copy->write(buffer.constData(), count) != count)) {
            return {};
        }
        hash.addData(QByteArrayView(buffer.constData(), count));
    }
    if (source.error() != QFileDevice::NoError || source.pos() != size || source.size() != size) {
        return {};
    }
    return hash.result();
}

// A replacement can have identical bytes. An in-place edit can have identical
// size and modification time. Reject a new identity before reading any bytes.
inline QByteArray fingerprint(const QFileInfo& info, const QByteArray& expected = {}) {
    if (!info.isFile() || info.isSymLink()) {
        return {};
    }
    QFile file(info.filePath());
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    const QByteArray id = identity(file);
    if (id.isEmpty() || (!expected.isEmpty() && !expected.startsWith(id))) {
        return {};
    }
    const QByteArray digest = contentDigest(file);
    if (digest.isEmpty()) {
        return {};
    }
    return id + digest;
}

} // namespace lc::file
