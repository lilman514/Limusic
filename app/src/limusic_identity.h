#pragma once

#include <QCoreApplication>

namespace Limusic {
inline constexpr char id[] = "local.limusic.desktop";
inline constexpr wchar_t windowsId[] = L"local.limusic.desktop";

inline void configureIdentity()
{
    QCoreApplication::setOrganizationDomain(QStringLiteral("limusic.local"));
    QCoreApplication::setOrganizationName(QStringLiteral("Limusic"));
    QCoreApplication::setApplicationName(QStringLiteral("Limusic"));
}
}
