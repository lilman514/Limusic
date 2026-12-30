// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "dj_house.h"
#include "dj_landing.h"

namespace limusic::entry {
struct Support {
    double level = 0, low = 0, drum = 0, grid = 0;
};

// Keep the full-band attacks and the separated transient evidence independent.
inline Support support(const Edge &b, double take, double beat) {
    const auto bed = outro::level(b, take, 4*beat);
    Support s{bed.rms, bed.bass};
    const double tolerance = std::min(.075, .16*beat);
    for (int i = 0; i < 4; ++i) {
        const double t = take + i*beat;
        auto it = std::lower_bound(b.drums.begin(), b.drums.end(), t-tolerance,
                                   [](const Drum &d, double x) { return d.time < x; });
        double hit = 0;
        for (; it != b.drums.end() && it->time <= t+tolerance; ++it)
            hit = std::max(hit, std::min(1., 1.25*it->strength + .45*it->energy[0]));
        s.drum += .25*hit;
        s.grid += .25*std::max(hit, pickup::pulse(b,t));
    }
    return s;
}

inline std::vector<int> offsets(const Edge &a, const Edge &b, const Blend &p,
                                double room, int capacity) {
    if (capacity < 1 || !(room > 0) || p.beats < 8 || !(p.bpm > 0) || !(p.duration > 0)
        || !(b.period >= .25 && b.period <= 1.) || b.certainty < .61 || b.rms <= 0) return {};
    const double beat = 60./p.bpm, bar = 4*b.period;
    const double clock = beat*p.rightSpan/p.duration;
    if (std::abs(clock/b.period-1.) > .08) return {};
    const double change = p.swap ? p.bassSwap : p.center*p.duration;
    const double first = p.cue + p.duration - p.rightSpan;
    const double take = first + change*p.rightSpan/p.duration;
    const double prefix = p.layerIntro ? p.duration-p.beats*beat : 0.;
    if (prefix >= p.duration || change < prefix) return {};
    const double stretch = (p.leftSpan-prefix)/(p.duration-prefix);
    const double leave = p.start + prefix + (change-prefix)*stretch;
    const auto outgoing = outro::level(a, leave-4*beat*stretch, 4*beat*stretch);
    const auto original = support(b, take, b.period);
    const double reference = std::max(.01, outgoing.rms*a.rms);
    const double bass = std::max(.005, outgoing.bass*a.rms);
    const double budget = std::min(room, 24.);
    struct Candidate { int samples; double score; };
    std::vector<Candidate> candidates;
    for (int n = 1; n*bar <= budget; ++n) {
        const int shift = int(std::lround(n*bar*rate));
        if (shift > budget*rate) break;
        const double t = take + double(shift)/rate;
        if (t + 2*bar > b.last || first + double(shift)/rate + p.rightSpan > b.last) break;
        if (p.houseGroove && house::impact(b,t,house::reference(a,leave)) < .68) continue;
        const auto x = support(b, t, b.period), y = support(b, t+bar, b.period);
        const double level = std::min(x.level, y.level);
        const double low = std::min(x.low, y.low);
        const double grid = std::min(x.grid, y.grid);
        if (level < .43 || level*b.rms < .43*reference || grid < .19 ||
            x.grid + y.grid < .65 || (p.swap && low*b.rms < .28*bass)) continue;
        if (x.level < .68*original.level || (p.swap && x.low < .65*original.low)) continue;
        const auto before = support(b, t-bar, b.period);
        const auto prior = support(b, t-2*bar, b.period);
        const double onset = std::max(0., x.drum-.65*before.drum-.35*prior.drum);
        const double sustain = .5*(x.drum+y.drum);
        auto option=p;
        option.cue+=double(shift)/rate;
        const auto landing=drop::landing(a,b,option,option.cue+option.duration);
        const double score = .24*std::min(1.,level*b.rms/reference)
                           + .18*std::min(1.,low*b.rms/bass) + .21*grid + .37*sustain
                           + .44*onset
                           - .007*n - .55*landing.risk();
        candidates.push_back({shift, score});
    }

    std::vector<int> result;
    while (!candidates.empty() && int(result.size()) < std::min(3,capacity)) {
        const auto best = std::max_element(candidates.begin(), candidates.end(),
            [](auto x, auto y) { return x.score < y.score; });
        const auto early = std::find_if(candidates.begin(), candidates.end(),
            [&](auto x) { return x.score >= best->score-.035; });
        const int selected = early->samples;
        result.push_back(selected);
        candidates.erase(early);
        for (auto &other : candidates)
            if (std::abs(other.samples-selected) < 1.5*bar*rate) other.score -= .04;
    }
    return result;
}
} // namespace limusic::entry
