// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <QObject>
#include <QUrl>
#include <QVariantMap>

class DjSetFile final : public QObject {
  Q_OBJECT
public:
  using QObject::QObject;
  Q_INVOKABLE QVariantMap read(const QUrl &file) const;
  Q_INVOKABLE QVariantMap write(const QUrl &file, const QString &name, const QVariantList &tracks) const;
};
