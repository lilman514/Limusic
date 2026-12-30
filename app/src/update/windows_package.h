// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <QString>
#include <QVersionNumber>
#include <atomic>
#include <memory>

namespace Limusic::Packages {

inline constexpr qint64 maxArchiveSize = 768LL * 1024 * 1024;
QString root();
bool packaged(const QString &directory);
QVersionNumber parseTag(const QString &tag);
QString directory(const QString &root, const QVersionNumber &version);
QVersionNumber latest(const QString &root);

// The caller verifies the release digest before handing off the archive.
QString install(const QString &root, const QVersionNumber &version, const QString &archive,
                const std::shared_ptr<std::atomic_bool> &cancel);

} // namespace Limusic::Packages
