// SPDX-License-Identifier: AGPL-3.0-or-later
#include "windows_package.h"

#include <QtCore/private/qzipreader_p.h>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QMap>
#include <QScopeGuard>
#include <QSet>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QUuid>
#include <QtEndian>
#include <qt_windows.h>
#include <winver.h>

namespace Limusic::Packages {
namespace {
constexpr qint64 MiB = 1024 * 1024;
constexpr qint64 MaxFile = 256 * MiB;
constexpr qint64 MaxPayload = 2 * 1024 * MiB;
constexpr int MaxEntries = 16384;
using Cancel = std::shared_ptr<std::atomic_bool>;

QString message(const char *text)
{
    return QCoreApplication::translate("WindowsPackage", text);
}

QString invalid()
{
    return message("This update is invalid or incomplete. Your installed version is unchanged.");
}

bool stopped(const Cancel &cancel)
{
    return cancel && cancel->load(std::memory_order_relaxed);
}

QString cancelled()
{
    return message("Update cancelled.");
}

bool valid(const QVersionNumber &version)
{
    if (version.segmentCount() != 3) return false;
    for (int part : version)
        if (part < 0 || part > 65535) return false;
    return true;
}

std::wstring native(const QString &path)
{
    return QDir::toNativeSeparators(path).toStdWString();
}

bool matchesVersion(const QString &folder, const QVersionNumber &version)
{
    if (!packaged(folder)) return false;
    const auto file = native(QDir(folder).filePath("Limusic.exe"));
    DWORD ignored = 0;
    const DWORD size = GetFileVersionInfoSizeW(file.c_str(), &ignored);
    if (!size || size > MiB) return false;
    QByteArray data(size, Qt::Uninitialized);
    if (!GetFileVersionInfoW(file.c_str(), 0, size, data.data())) return false;
    void *value = nullptr;
    UINT length = 0;
    if (!VerQueryValueW(data.constData(), L"\\", &value, &length) || length < sizeof(VS_FIXEDFILEINFO))
        return false;
    const auto *info = static_cast<const VS_FIXEDFILEINFO *>(value);
    const DWORD ms = MAKELONG(version.minorVersion(), version.majorVersion());
    const DWORD ls = MAKELONG(0, version.microVersion());
    return info->dwSignature == VS_FFI_SIGNATURE && info->dwFileType == VFT_APP
        && info->dwFileVersionMS == ms && info->dwFileVersionLS == ls
        && info->dwProductVersionMS == ms && info->dwProductVersionLS == ls;
}

bool safePath(const QString &name)
{
    static const QRegularExpression reserved(
        R"(\A(?:CON|PRN|AUX|NUL|CLOCK\$|CONIN\$|CONOUT\$|COM[0-9\x{b9}\x{b2}\x{b3}]|LPT[0-9\x{b9}\x{b2}\x{b3}]) *(?:\.|\z))",
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression forbidden(R"([\\:<>|?*"~\x00-\x1f])");
    if (name.isEmpty() || name.size() > 512 || name.contains(forbidden)) return false;
    for (const auto &part : name.split('/')) {
        if (part.isEmpty() || part.size() > 255 || part.endsWith('.') || part.endsWith(' ')
            || part.contains(reserved)) return false;
    }
    return true;
}

quint16 word(const char *data) { return qFromLittleEndian<quint16>(data); }
quint32 dword(const char *data) { return qFromLittleEndian<quint32>(data); }

// Qt normalizes ZIP paths. Inspect the original names and sizes first, including
// the local headers. The release packager writes single-disk, file-only ZIPs.
bool manifest(QFile &file, QStringList &names, const Cancel &cancel)
{
    const auto size = file.size();
    if (size < 22 || size > maxArchiveSize || !file.seek(size - 22)) return false;
    const auto tail = file.read(22);
    if (tail.size() != 22) return false;
    const char *end = tail.constData();
    const auto count = word(end + 10);
    const qint64 bytes = dword(end + 12);
    const qint64 offset = dword(end + 16);
    if (dword(end) != 0x06054b50 || dword(end + 4) || word(end + 20) || !count
        || count > MaxEntries || word(end + 8) != count || bytes > 16 * MiB
        || offset + bytes != size - 22 || !file.seek(offset)) return false;
    const auto index = file.read(bytes);
    if (index.size() != bytes) return false;

    QSet<QString> seen;
    qint64 cursor = 0, total = 0;
    for (int i = 0; i < count; ++i) {
        if (stopped(cancel) || cursor + 46 > bytes) return false;
        const char *entry = index.constData() + cursor;
        const auto flags = word(entry + 8);
        const auto method = word(entry + 10);
        const auto length = word(entry + 28);
        const auto attr = dword(entry + 38);
        const auto type = (attr >> 16) & 0170000;
        const qint64 packed = dword(entry + 20), unpacked = dword(entry + 24);
        const qint64 local = dword(entry + 42);
        cursor += 46 + length + word(entry + 30) + word(entry + 32);
        total += unpacked;
        if (dword(entry) != 0x02014b50 || cursor > bytes || length > 2048 || word(entry + 34)
            || (flags & ~0x806) || (method != 0 && method != 8) || (method == 0 && packed != unpacked)
            || (type && type != 0100000) || (attr & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY))
            || packed > MaxFile || unpacked > MaxFile || total > MaxPayload
            || local + 30 + length + packed > offset) return false;

        const QByteArray raw(entry + 46, length);
        const QString path = QString::fromUtf8(raw);
        const QString key = path.toCaseFolded();
        if (path.toUtf8() != raw || !safePath(path) || seen.contains(key)) return false;
        seen.insert(key);
        if (!file.seek(local)) return false;
        const auto header = file.read(30);
        if (header.size() != 30) return false;
        const char *h = header.constData();
        if (dword(h) != 0x04034b50 || word(h + 6) != flags || word(h + 8) != method
            || dword(h + 14) != dword(entry + 16) || dword(h + 18) != packed || dword(h + 22) != unpacked
            || word(h + 26) != length || local + 30 + length + word(h + 28) + packed > offset
            || file.read(length) != raw) return false;
        names.append(path);
    }
    return cursor == bytes && file.seek(0);
}

QString extract(const QString &archive, const QString &folder, const Cancel &cancel)
{
    QFile file(archive);
    QStringList names;
    if (!file.open(QIODevice::ReadOnly) || !manifest(file, names, cancel))
        return stopped(cancel) ? cancelled() : invalid();
    QZipReader zip(&file);
    const auto entries = zip.fileInfoList();
    if (zip.status() != QZipReader::NoError || entries.size() != names.size()) return invalid();
    const QDir destination(folder);
    for (qsizetype i = 0; i < entries.size(); ++i) {
        if (stopped(cancel)) return cancelled();
        const auto &entry = entries[i];
        if (entry.filePath != names[i] || !entry.isFile || entry.isDir || entry.isSymLink
            || entry.size < 0 || entry.size > MaxFile) return invalid();
        const auto data = zip.fileData(names[i]);
        if (zip.status() != QZipReader::NoError || data.size() != entry.size) return invalid();
        if (stopped(cancel)) return cancelled();
        QFile output(destination.filePath(names[i]));
        if (!QDir().mkpath(QFileInfo(output).absolutePath())
            || !output.open(QIODevice::WriteOnly | QIODevice::NewOnly)
            || output.write(data) != data.size() || !output.flush())
            return message("Limusic couldn't unpack the update. Check available space and folder permissions.");
    }
    return {};
}
} // namespace

QString root()
{
    const QString local = qEnvironmentVariable("LOCALAPPDATA",
        QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation));
    return QDir(local).filePath("Limusic/Launcher");
}

bool packaged(const QString &directory)
{
    if (!QDir::isAbsolutePath(directory)) return false;
    const QDir folder(directory);
    for (const char *name : {"Limusic.exe", "limusic-mix-preview.exe", "Qt6Core.dll", "platforms/qwindows.dll"}) {
        const QFileInfo file(folder.filePath(name));
        if (!file.isFile() || file.isSymLink() || file.size() <= 0) return false;
    }
    return true;
}

QVersionNumber parseTag(const QString &tag)
{
    if (!tag.startsWith("limusic-v") || tag.size() > 26) return {};
    const QString number = tag.mid(9);
    const auto version = QVersionNumber::fromString(number);
    return valid(version) && number == version.toString() ? version : QVersionNumber();
}

QString directory(const QString &root, const QVersionNumber &version)
{
    if (!QDir::isAbsolutePath(root) || !valid(version)) return {};
    return QDir(root).filePath("versions/limusic-v" + version.toString());
}

QVersionNumber latest(const QString &root)
{
    if (!QDir::isAbsolutePath(root)) return {};
    const QDir versions(QDir(root).filePath("versions"));
    QMap<QVersionNumber, QString> candidates;
    for (const auto &name : versions.entryList({"limusic-v*"}, QDir::Dirs | QDir::NoDotAndDotDot)) {
        const auto version = parseTag(name);
        if (!version.isNull()) candidates.insert(version, versions.filePath(name));
    }
    for (auto it = candidates.cend(); it != candidates.cbegin();) {
        --it;
        if (matchesVersion(it.value(), it.key())) return it.key();
    }
    return {};
}

QString install(const QString &root, const QVersionNumber &version, const QString &archive,
                const Cancel &cancel)
{
    if (stopped(cancel)) return cancelled();
    const auto target = directory(root, version);
    if (target.isEmpty()) return invalid();
    const QDir versions(QDir(root).filePath("versions"));
    if (!QDir().mkpath(versions.absolutePath()))
        return message("Limusic couldn't create the update folder.");

    const auto path = native(QDir(root).filePath("update.lock"));
    const HANDLE lock = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr,
                                    OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (lock == INVALID_HANDLE_VALUE)
        return message("Limusic couldn't lock the update folder. Another update may be in progress.");
    const auto unlock = qScopeGuard([lock] { CloseHandle(lock); });
    if (latest(root) >= version) return {};

    QTemporaryDir stage(versions.filePath(".staging-XXXXXX"));
    if (!stage.isValid()) return message("Limusic couldn't prepare a temporary update folder.");
    const QString error = extract(archive, stage.path(), cancel);
    if (!error.isEmpty()) return error;
    if (!matchesVersion(stage.path(), version))
        return message("The Windows package does not match the requested Limusic version.");
    if (stopped(cancel)) return cancelled();

    const QString backup = target + ".incomplete-" + QUuid::createUuid().toString(QUuid::Id128);
    const bool preserve = QFileInfo::exists(target);
    if (preserve && !QDir().rename(target, backup))
        return message("Limusic couldn't move an incomplete installation aside. Close it and try again.");
    if (!QDir().rename(stage.path(), target)) {
        if (preserve) QDir().rename(backup, target);
        return message("Limusic couldn't finish installing the update. You can keep using this version.");
    }
    stage.setAutoRemove(false);
    return {};
}

} // namespace Limusic::Packages
