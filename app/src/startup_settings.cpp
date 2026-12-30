/*
 * Copyright (C) 2026 SFG545
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "startup_settings.h"

#include <QCoreApplication>
#include <QDir>
#include <QRegularExpression>
#include <QVersionNumber>

namespace {

std::unique_ptr<QSettings> registration() {
#ifdef Q_OS_WIN
  return std::make_unique<QSettings>(
      QStringLiteral("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run"),
      QSettings::NativeFormat);
#else
  return nullptr;
#endif
}

#ifdef Q_OS_WIN
QVersionNumber installedVersion(const QString &command) {
  const QString local = qEnvironmentVariable("LOCALAPPDATA");
  if (!QDir::isAbsolutePath(local)) return {};
  const auto prefix = "\"" + QDir(local).filePath("Limusic/Launcher/versions/limusic-v");
  const auto path = QDir::fromNativeSeparators(command);
  if (!path.startsWith(prefix, Qt::CaseInsensitive)) return {};
  static const QRegularExpression player(
      QStringLiteral("\\A([0-9]{1,5}\\.[0-9]{1,5}\\.[0-9]{1,5})/Limusic\\.exe\"\\z"),
      QRegularExpression::CaseInsensitiveOption);
  return QVersionNumber::fromString(player.match(path.mid(prefix.size())).captured(1));
}
#endif

} // namespace

StartupSettings::StartupSettings(QObject *parent)
    : StartupSettings(QCoreApplication::applicationFilePath(), registration(), parent) {}

StartupSettings::StartupSettings(const QString &launcher,
                                 std::unique_ptr<QSettings> registration,
                                 QObject *parent)
    : QObject(parent),
      m_command(QStringLiteral("\"%1\"").arg(QDir::toNativeSeparators(launcher))),
      m_registration(std::move(registration)) {
  if (!available()) return;
  const QString stored = m_registration->value(QStringLiteral("Limusic")).toString();
  m_enabled = stored == m_command;
#ifdef Q_OS_WIN
  // Keep an existing sign-in preference when a managed update changes the player path.
  const auto previous = installedVersion(stored);
  if (!previous.isNull() && installedVersion(m_command) > previous)
    setEnabled(true);
#endif
}

void StartupSettings::setEnabled(bool value) {
  if (!available())
    return;
  // QSettings retains its first error, so retries need a fresh handle.
  m_registration = std::make_unique<QSettings>(m_registration->fileName(), m_registration->format());
  m_error.clear();
  if (value)
    m_registration->setValue(QStringLiteral("Limusic"), m_command);
  else if (m_registration->value(QStringLiteral("Limusic")).toString() == m_command)
    m_registration->remove(QStringLiteral("Limusic"));
  m_registration->sync();
  if (m_registration->status() != QSettings::NoError)
    m_error = tr("Could not change Windows startup. Check that your account can change startup apps.");
  else
    m_enabled = value;
  emit changed();
}
