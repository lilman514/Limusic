/*
 * Copyright (C) 2026 SFG545
 *
 * This file is part of Orchard.
 *
 * Orchard is free software: you can redistribute it and/or modify it under the
 * terms of the GNU Affero General Public License as published by the Free
 * Software Foundation, either version 3 of the License, or (at your option) any
 * later version.
 *
 * Orchard is distributed in the hope that it will be useful, but WITHOUT ANY
 * WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A
 * PARTICULAR PURPOSE. See the GNU Affero General Public License for more
 * details.
 *
 * You should have received a copy of the GNU Affero General Public License
 * along with Orchard. If not, see <https://www.gnu.org/licenses/>.
 */

#pragma once

#include <QJsonObject>
#include <QObject>
#include <QSet>
#include <QVariantMap>

class ProviderRuntime;

class YouTubeProvider final : public QObject
{
    Q_OBJECT

public:
    explicit YouTubeProvider(QObject *parent = nullptr);

    quint64 invoke(const QString &method, const QJsonValue &payload);
    quint64 loadAccountProfile(const QJsonObject &session);
    quint64 enrichAccountProfile(const QJsonObject &profile);
    void cancelAll();

    static bool unavailableError(const QString &message) {
        return message.contains(QStringLiteral("[YT_UNAVAILABLE]"));
    }
    bool unavailable(const QVariantMap &track) const {
        return track.value(QStringLiteral("unplayable")).toBool() ||
               m_unavailable.contains(track.value(QStringLiteral("id")).toString());
    }
    void markUnavailable(const QString &id) {
        if (id.isEmpty() || m_unavailable.contains(id)) return;
        m_unavailable.insert(id);
        emit availabilityChanged();
    }
    void resetAvailability() {
        m_unavailable.clear();
        blockedVideos.clear();
    }
    QSet<QString> blockedVideos;

signals:
    void availabilityChanged();
    void resultReady(quint64 requestId, const QJsonValue &result);
    void requestFailed(quint64 requestId, const QString &message);

private:
    QSet<QString> m_unavailable;
    ProviderRuntime *m_runtime;
};

