// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "dj_tempo.h"
#include "dj_methods.h"
#include <stdexcept>

namespace limusic {
namespace {
// Reposition short stereo grains. Find one shared offset to keep both channels in phase.
Audio fit(const Audio &source, int start, int span, int count, int prefix = 0, const Blend *rampClock = nullptr) {
    if (start < 0 || start + span > int(source.size()) + 1 || span < rate / 2)
        throw std::runtime_error("Unsafe source interval");
    start = std::min(start, int(source.size()) - span);
    if (start < 0) throw std::runtime_error("Short input");
    auto src = source.data() + start;
    if (span == count) return Audio(src, src + count);
    if (prefix > 0) {
        auto tail = fit(source, start + prefix, span - prefix, count - prefix);
        tail.insert(tail.begin(), src, src + prefix);
        return tail;
    }
    constexpr int hop = 1056, seam = 480, margin = 6720;
    Audio out(count);
    std::copy_n(src, margin + seam, out.begin());
    for (int at = margin; at < count - margin; at += hop) {
        int n = std::min(hop, count - margin - at);
        int ideal = at + int(std::round(double(span - count) * (at - margin) / (count - 2 * margin)));
        if (rampClock) {
            const auto &p = *rampClock;
            ideal = int(std::round(span*tempo::fraction(p,double(at)/rate)));
            ideal = std::clamp(ideal,0,span-n-seam);
        }
        double best = -2;
        int selected = ideal;
        auto tryOffset = [&](int shift, int step) {
            int index = ideal + shift;
            if (index < 0 || index + n + seam > span) return;
            double dot = 0, energy = 1e-10;
            for (int j = 0; j < seam; j += step) {
                auto a = out[at + j], b = src[index + j];
                dot += a.left*b.left + a.right*b.right;
                energy += a.left*a.left + a.right*a.right + b.left*b.left + b.right*b.right;
            }
            double score = 2 * dot / energy - 0.0003 * std::abs(shift);
            if (score > best) { best = score; selected = index; }
        };
        for (int k = -264; k <= 264; k += 6) tryOffset(k, 6);
        int guess = selected - ideal;
        best = -2;
        for (int k = guess - 5; k <= guess + 5; ++k) tryOffset(k, 2);
        for (int i = 0; i < seam; ++i) {
            float p = float(layers::ease(double(i) / seam));
            Stereo &a = out[at + i];
            auto b = src[selected + i];
            a.left += p * (b.left - a.left);
            a.right += p * (b.right - a.right);
        }
        std::copy_n(src + selected + seam, n, out.begin() + at + seam);
    }
    for (int i = 0; i < margin; ++i) {
        float w = float(layers::ease(double(i) / seam));
        auto &a = out[count - margin + i];
        auto b = src[span - margin + i];
        if (i >= seam) { a = b; continue; }
        a.left += w * (b.left - a.left);
        a.right += w * (b.right - a.right);
    }
    return out;
}

}
} // namespace limusic
