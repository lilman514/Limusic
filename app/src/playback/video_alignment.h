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

#include "audio_stream_proxy.h"
#include "soundtrack_match.h"

#include <functional>

class VideoAlignment final : public QObject {
public:
  void prepare(const QJsonObject &album, const QJsonObject &video, double at, std::function<void()> ready);
  double position(double at, bool toVideo) const;
  void cancel();
  void reset();

private:
  AudioStreamProxy m_album, m_video;
  QObject *m_job{nullptr};
  double m_start{0};
  soundtrack::Print m_songPrint, m_videoPrint;
};
