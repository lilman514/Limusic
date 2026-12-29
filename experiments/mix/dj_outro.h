// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "engine.h"
#include <algorithm>
#include <cmath>

namespace limusic::outro {
struct Level {
    double rms = 0, bass = 0, hits = 0;
};

inline Level level(const Edge &edge, double start, double length) {
    Level value;
    int n = 0;
    for (double t = start + .0625; t < start + length; t += .125) {
        const auto &s = edge.at(t);
        value.rms += s.energy * s.energy;
        value.bass += s.bass * s.bass;
        ++n;
    }
    value.rms = std::sqrt(value.rms / std::max(1, n));
    value.bass = std::sqrt(value.bass / std::max(1, n));
    for (auto hit : edge.attacks)
        if (hit.time >= start && hit.time < start + length)
            value.hits += (edge.attacks.size() < 16 ? .5 : std::min(1., hit.weight)) / length;
    return value;
}

// Stay anchored to a sustained loud section even as a slow fade weakens the last bar.
inline Level reference(const Edge &edge, double t, double bar) {
    auto base = level(edge, t - 2 * bar, 2 * bar);
    for (int i = 3; i <= 6 && t - i * bar >= edge.first; ++i) {
        const auto earlier = level(edge, t - i * bar, 2 * bar);
        if (earlier.rms > base.rms) base = earlier;
    }
    return base;
}

inline double lastLead(const Edge &edge, double start, double end, double baseline) {
    double release = 0;
    int sustained = 0;
    for (double x = start; x < end; x += .125) {
        const auto &s = edge.at(x);
        const bool foreground = s.voice > .32 && s.energy > .36 * baseline;
        sustained = foreground ? sustained + 1 : 0;
        if (sustained >= 2) release = x + .375;
    }
    return release;
}

// Let a soft pickup play from the beginning. Look for drive at the handoff.
inline double pickup(const Edge &edge, double cue, double limit, double outgoingRms = 0.) {
    double best = -1., bestScore = 0.;
    const double target = std::clamp(.6 * outgoingRms / std::max(1.e-6, edge.rms), .58, 1.1);
    for (double offset = 0; offset <= limit; offset += .25) {
        const double start = cue + offset;
        const auto v = level(edge, start, 1.5);
        if (v.rms <= .42 || (v.hits <= .1 && edge.attacks.size() >= 16 && v.bass <= .42)) continue;
        // Reject a lone opening accent followed by a hole in the first few bars.
        double sustain = v.rms;
        for (double t : {1., 2., 3., 4., 5., 6.})
            sustain = std::min(sustain, level(edge, start + t, 1.25).rms);
        if (sustain >= target) return offset;
        double score = .7 * sustain + .3 * std::min(target, v.rms) - .012 * offset;
        if (score > bestScore) { best = offset; bestScore = score; }
    }
    return best;
}

// Require both a near-term decline and a weak finish. Veto a returning chorus.
inline double drop(const Edge &edge, double end, double strength, double *leadEnd = nullptr) {
    if (end - edge.first < 11 || edge.slices.empty()) return 0;
    const bool timed = edge.period > 0 && edge.certainty >= .65;
    const double bar = timed ? std::clamp(4 * edge.period, 1.5, 3.) : 2.;
    const double earliest = std::max(edge.first + 3 * bar, end - (20 + 14 * strength));
    for (double t = earliest; t + 2.25 < end; t += .25) {
        const auto base = reference(edge, t, bar);
        if (base.rms < .55 || (base.hits < .35 && base.bass < .23)) continue;
        auto loss = [&](const Level &v) {
            double r = v.rms / base.rms;
            double bass = base.bass > .17 ? v.bass / base.bass : r;
            double pulse = base.hits > .45 ? v.hits / base.hits : r;
            return .60 * r + .24 * std::min(1.2, bass) + .16 * std::min(1.2, pulse);
        };
        const double span = std::min(bar, (end - t) / 2);
        const auto at = level(edge, t, span);
        const auto next = level(edge, t + span, span);
        const auto finish = level(edge, end - span, span);
        if (loss(at) > .84 || loss(next) > .74 || loss(finish) > .67) continue;
        if (at.rms > .91 * base.rms && next.bass > .57 * base.bass) continue;
        bool returns = false;
        for (double x = t + span; x <= end - span; x += .5 * span) {
            const auto v = level(edge, x, span);
            if (loss(v) > .84 || v.rms > .9 * base.rms) { returns = true; break; }
        }
        if (returns) continue;

        // Walk back to the last strong half bar before the sustained loss.
        double onset = t;
        while (onset > std::max(earliest, t - 2 * bar) &&
               loss(level(edge, onset - .5 * bar, .5 * bar)) < .87) onset -= .25;
        const double lead = lastLead(edge, onset - 2 * bar, end, base.rms);
        if (leadEnd) *leadEnd = lead;
        if (lead + .6 >= end) return 0;
        double release = std::max(onset, lead);
        if (timed) {
            const bool bars = edge.barConfidence >= .25;
            const double step = bars ? 4 * edge.period : edge.period;
            const double first = bars ? edge.strongBeat : edge.anchor;
            const double grid = first + std::round((release - first) / step) * step;
            if (grid >= lead && grid + .6 < end) release = grid;
        }
        return std::clamp(release, earliest, end - .6);
    }
    return 0;
}
} // namespace limusic::outro
