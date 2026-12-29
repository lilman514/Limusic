// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "dj_outro.h"
#include <algorithm>
#include <cmath>

namespace limusic::pickup {
inline double pulse(const Edge &edge, double time) {
    auto it = std::lower_bound(edge.attacks.begin(), edge.attacks.end(), time - 0.05,
                               [](Hit h, double t) { return h.time < t; });
    if (it == edge.attacks.end() || it->time > time + 0.05) return 0;
    double bass = std::min(1., edge.at(it->time + 0.025).bass);
    return std::min(1., it->weight * 1.5) * (0.65 + 0.35 * bass);
}

// Choose the center beat on each deck using the kicks that will carry the handoff.
struct Lock {
    double left = 0., right = 0., score = 0.;
};

inline Lock align(const Edge &a, const Edge &b, double end, double cue, double exchange,
                  double approach, double leadEnd, double push) {
    if (!a.period || !b.period || std::min(a.certainty, b.certainty) < .61 ||
        a.attacks.size() < 16 || b.attacks.size() < 16 ||
        std::abs(std::log(a.period / b.period)) > .053 + .03 * push) return {};
    const auto snap = [](const Edge &e, double t) {
        return e.anchor + std::round((t - e.anchor) / e.period) * e.period;
    };
    const auto phase = [](const Edge &e, double t) {
        return (int(std::round((t - e.strongBeat) / e.period)) % 4 + 4) % 4;
    };
    const double x0 = snap(a, exchange), y0 = snap(b, cue + approach);
    const bool bars = std::min(a.barConfidence, b.barConfidence) >= .25;
    leadEnd = std::max(leadEnd, outro::lastLead(a, exchange - 2 * a.period, end, 1.));
    Lock best;
    for (int i = -1; i <= 1; ++i) {
        const double x = x0 + i * a.period;
        if (x < leadEnd || x + 4 * a.period > end || pulse(a, x - a.period) < .35) continue;
        double before = 0;
        for (int k = 1; k <= 4; ++k) before += pulse(a, x - k * a.period);
        if (before < 1.5) continue;
        for (int j = -1; j <= 2; ++j) {
            const double y = y0 + j * b.period;
            const double prefix = y - 4 * b.period - cue;
            if (prefix < .1 || x - 4 * a.period - prefix < a.first + .25 ||
                y + 8 * b.period > b.last || pulse(b, y) < .35) continue;
            if (bars && phase(a, x) != phase(b, y)) continue;
            double after = 0;
            for (int k = 0; k < 8; ++k) after += pulse(b, y + k * b.period);
            if (after < 3.5) continue;
            const double strength = before / 4 + after / 8;
            const double cost = .2 * std::abs(x - exchange) + .12 * std::abs(y - cue - approach);
            if (strength - cost > best.score) best = {x, y, strength - cost};
        }
    }
    return best;
}

// Evaluate the eight stretched beats independently of the unwarped pickup.
template<class Shape>
Blend crossover(const Edge &a, const Edge &b, Lock lock, double cue, bool early, double push, Shape shape) {
    if (lock.score <= 0) return {};
    Blend plan;
    plan.start = lock.left - 4 * a.period;
    plan.leftSpan = 8 * a.period;
    plan.duration = plan.rightSpan = 8 * b.period;
    const double entry = lock.right - 4 * b.period;
    const auto overlap = shape(plan, a, b, entry, .5);
    if (overlap.voice > .22 || overlap.pitch > .31 || overlap.energy > .8) return {};
    const double prefix = std::round((entry - cue) * rate) / rate;
    plan.start -= prefix;
    plan.leftSpan += prefix;
    plan.rightSpan += prefix;
    plan.duration = plan.rightSpan;
    plan.cue = cue;
    plan.beats = 8;
    plan.bpm = 60. / b.period;
    plan.layerIntro = true;
    plan.center = (prefix + 4 * b.period) / plan.duration;
    plan.width *= 8 * b.period / plan.duration;
    plan.swap = std::min(a.bass, b.bass) >= .26 &&
                std::min(a.at(lock.left - a.period + .025).bass, b.at(lock.right + .025).bass) > .25;
    if (plan.swap) {
        plan.bassSwap = prefix + 4 * b.period;
        plan.bassDepth = .78 + .22 * push;
    }
    plan.reason = early ? "outro" : "beat";
    plan.style = plan.swap ? "bass swap" : "beatmatched crossfade";
    return plan;
}

inline bool earlyEnough(const Blend &p, double length) {
    const double left = length - p.start;
    const double transfer = p.swap ? p.bassSwap : p.center * p.duration;
    return p.beats >= 8 && p.bpm > 0 && left >= 6. && left - transfer >= 3.;
}

inline bool safeExit(const Edge &a, const Edge &b, Lock lock, double end) {
    const double bar = 4 * a.period;
    const auto before = outro::level(a, lock.left - bar, bar);
    if (before.rms < .5 || outro::lastLead(a, lock.left - .5, end, before.rms) > lock.left) return false;
    // Don't leave during a breakdown if the beat returns before the recording ends.
    bool quiet = false;
    for (double t = lock.left; t + bar <= end; t += .5 * bar) {
        const auto v = outro::level(a, t, bar);
        if (v.rms > 1.35 * before.rms || (quiet && v.rms > .85 * before.rms)) return false;
        quiet |= v.rms < .60 * before.rms;
    }
    for (int i = 0; i < 3; ++i) {
        const auto after = outro::level(b, lock.right + i * 2 * b.period, 4 * b.period);
        if (after.rms < .42 || after.rms * b.rms < .4 * before.rms * a.rms) return false;
    }
    return true;
}

// A late vocal or melody can outlast the driving rhythm. Find the last
// strong bar before a sustained loss, rejecting temporary breakdowns.
template<class Lead, class Shape>
Blend phraseBreak(const Edge &a, const Edge &b, double end, double cue, double pickup,
                  double length, double push, Shape shape) {
    if (a.grooveEnd || std::min(a.certainty, b.certainty) < .66 ||
        a.attacks.size() < 16 || b.attacks.size() < 16 || end < 14.) return {};
    const double bar = 4 * a.period;
    const auto phase = [](const Edge &e, double t) {
        return (int(std::round((t - e.strongBeat) / e.period)) % 4 + 4) % 4;
    };
    const bool bars = std::min(a.barConfidence, b.barConfidence) >= .25;
    const double last = a.anchor + std::floor((end - std::max(4., 2 * bar) - a.anchor) / a.period) * a.period;
    const double first = b.anchor + std::ceil((cue + std::max(pickup, 4 * b.period) - b.anchor) / b.period) * b.period;
    double best = -1e9;
    Blend winner;
    for (double x = last; x >= std::max(a.first + 2 * bar, end - (20 + 14 * push)); x -= a.period) {
        double before = 0;
        for (int k = 1; k <= 4; ++k) before += pulse(a, x - k * a.period);
        if (before < 1.5 || pulse(a, x - a.period) < .35) continue;
        const auto base = outro::level(a, x - bar, bar);
        if (base.rms < .65 || outro::lastLead(a, x - a.period, x + a.period, base.rms)) continue;
        const auto next = outro::level(a, x + .5 * bar, bar);
        if (next.rms > .68 * base.rms || next.hits > .6 * base.hits) continue;
        bool returns = false;
        for (double t = end - bar; t > x + .5 * bar; t -= .5 * bar) {
            const auto v = outro::level(a, t, bar);
            if (v.rms > .8 * base.rms || v.hits > .85 * base.hits) { returns = true; break; }
        }
        if (returns) continue;
        for (int j = 0; j < 8; ++j) {
            const double y = first + j * b.period, prefix = y - 4 * b.period - cue;
            if (prefix < 0 || x - bar - prefix < a.first + .25 || y + 8 * b.period > b.last ||
                (bars && phase(a, x) != phase(b, y)) || pulse(b, y) < .35) continue;
            // Allow a short instrumental pickup under the outgoing bar. A foreground
            // voice or a longer changing melody needs an exposed entrance.
            if (outro::lastLead(b, cue, cue + prefix, 1.)) continue;
            if (prefix > 4 * b.period + .125) {
                Lead intro;
                bool buried = false;
                for (double t = cue; t < cue + prefix; t += .125)
                    if (intro.present(b.at(t))) { buried = true; break; }
                if (buried) continue;
            }
            double after = 0;
            for (int k = 0; k < 8; ++k) after += pulse(b, y + k * b.period);
            if (after < 3.5) continue;
            const auto entry = outro::level(b, y, 4 * b.period);
            if (entry.rms < .48 || entry.rms * b.rms < .52 * base.rms * a.rms) continue;
            auto plan = crossover(a, b, {x, y, 1.}, cue, true, push, shape);
            if (!earlyEnough(plan, length)) continue;
            const double score = before / 4 + after / 8 - .12 * prefix
                               - .12 * (end - x) + (bars && !phase(a, x) ? .35 : 0.);
            if (score <= best) continue;
            best = score;
            plan.width = std::min(plan.width, 2.5 * b.period / plan.duration);
            winner = plan;
        }
    }
    return winner;
}

template<class Lead, class Shape>
Blend earlier(const Edge &a, const Edge &b, double totalA, double seconds, double push, Shape shape,
              double extraTail) {
    if (!a.period || !b.period || std::min(a.certainty, b.certainty) < .61) return {};
    const double tolerance = .053 + .03 * push;
    const double gap = std::log(a.period / b.period);
    if (std::abs(gap) > tolerance) {
        // Count alternate pulses on the faster deck. The measured attacks must still line up.
        if (std::abs(std::abs(gap) - std::log(2.)) > tolerance) return {};
        Edge half = gap > 0 ? b : a;
        half.period *= 2;
        return earlier<Lead>(gap > 0 ? a : half, gap > 0 ? half : b,
                             totalA, seconds, push, shape, extraTail);
    }
    // Allow two complete bars down to 60 BPM for a standard DJ transition.
    if (8 * b.period > (seconds >= 6. ? std::max(seconds, 8.) : seconds)) return {};
    const double end = std::min(totalA, a.last + .16);
    const double cue = std::max(0., b.first - .09);
    const double pickup = outro::pickup(b, cue, 16., a.rms);
    if (pickup < 0) return {};
    const double approach = std::max({.5 * seconds, pickup + .65, 5 * b.period});
    double leadEnd = 0;
    const double drop = a.grooveEnd > 0 ? a.grooveEnd : outro::drop(a, end, push, &leadEnd);
    const double boundary = std::min(drop > 0 ? drop : end, totalA - 3.25);
    // A verified melodic clock can meet a stronger pulse a few bars into B.
    // Try the original entry first and keep the same vocal and energy vetoes.
    const int shifts = seconds >= 6. && (a.melodic || b.melodic) ? 3 : 0;
    for (int shift = 0; shift <= shifts; ++shift) {
        const double aim = approach + shift * 4 * b.period;
        if (shift && aim + 4 * b.period > 23.) break;
        for (int bar = 0; bar <= 2; ++bar) {
            const double x = boundary - bar * 4 * a.period;
            if (x < a.first + 4 * a.period || x < leadEnd || (a.grooveEnd && bar > 1)) break;
            const auto lock = align(a, b, end, cue, x, aim, leadEnd, push);
            if (lock.score <= 0 || !safeExit(a, b, lock, end)) continue;
            Lead intro;
            bool buried = false;
            for (double t = cue; t < lock.right - 4 * b.period; t += .125)
                if (intro.present(b.at(t))) { buried = true; break; }
            if (buried) continue;
            auto plan = crossover(a, b, lock, cue, drop > 0, push, shape);
            if ((!shift || plan.duration <= 24.) && earlyEnough(plan, totalA + extraTail)) return plan;
        }
    }
    if (seconds >= 6. && extraTail == 0.)
        return phraseBreak<Lead>(a, b, end, cue, pickup, totalA, push, shape);
    return {};
}
} // namespace limusic::pickup
