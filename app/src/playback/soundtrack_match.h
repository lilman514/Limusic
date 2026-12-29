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

#include <QByteArrayView>
#include <array>
#include <vector>

namespace soundtrack {
using Bands = std::array<float, 7>;
using Print = std::vector<Bands>;

// Mono, 8 kHz, signed 16-bit little endian. Only the band levels are retained.
Print analyze(QByteArrayView samples);

struct Match {
  double position;
  double confidence;
};
Match locate(const Print &from, const Print &to, double position);
} // namespace soundtrack
