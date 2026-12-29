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

#include "music_video_controller.h"

#include <QSettings>
#include <QVideoSink>

namespace {

const QString kMiniCornerKey = QStringLiteral("musicVideo/miniCorner");

} // namespace

void MusicVideoController::loadPipSettings() {
  m_miniCorner = qBound(0, QSettings().value(kMiniCornerKey, m_miniCorner).toInt(), 3);
}

void MusicVideoController::setMini(bool enabled) {
  enabled = enabled && m_open;
  if (enabled == m_mini)
    return;
  m_mini = enabled;
  emit changed();
}

void MusicVideoController::setMiniCorner(int corner) {
  corner = qBound(0, corner, 3);
  if (corner == m_miniCorner)
    return;
  m_miniCorner = corner;
  QSettings().setValue(kMiniCornerKey, corner);
  emit changed();
}

void MusicVideoController::releaseFrames(QObject *sink) {
  if (sink && sink == m_sink)
    watchFrames(nullptr);
}
