// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "dj_pickup.h"

namespace limusic::house {
// Check low-frequency attacks on the grid. A steady sub under ticking
// hats has both bass and a tempo but no repeating kick.
inline double kick(const Edge &e, double t) {
    const double radius = std::min(.071,.16*e.period);
    auto it = std::lower_bound(e.drums.begin(),e.drums.end(),t-radius,
                               [](const Drum &d, double x){ return d.time < x; });
    double low = 0;
    for (; it != e.drums.end() && it->time <= t+radius; ++it)
        low = std::max(low,it->energy[0]);
    return low;
}

inline bool steady(const Edge &e, double t) {
    if (t < e.first-.10 || t+8*e.period > e.last+.05) return false;
    int count = 0;
    double sum = 0;
    for (int i=0; i<8; ++i) {
        const double strength = kick(e,t+i*e.period);
        count += strength >= .10;
        sum += std::min(.4,strength);
    }
    return count >= 6 && sum >= 1.15;
}

struct Drive {
    double level, bass;
};

inline Drive reference(const Edge &a, double x) {
    const double bar = 4*a.period;
    const auto first = outro::level(a,x-2*bar,bar);
    const auto last = outro::level(a,x-bar,bar);
    return {std::max(first.rms,last.rms)*a.rms,std::max(first.bass,last.bass)*a.rms};
}

// Check through the first two bars, even when playback has resumed by then.
inline double impact(const Edge &b, double y, Drive base) {
    if (!steady(b,y) || kick(b,y)<.10) return 0.;
    double rms = 1., low = 1.;
    for (int i=0; i<=6; ++i) {
        const auto v = outro::level(b,y+i*b.period,2*b.period);
        rms = std::min(rms,v.rms*b.rms/std::max(.012,base.level));
        low = std::min(low,v.bass*b.rms/std::max(.006,base.bass));
    }
    return std::min(rms,low*1.12);
}

// Extend only the beat-locked part. Keep the original exit beat and intro,
// reserving an extra bar on either side only where the drums continue.
template<class Shape>
Blend extend(const Edge &a, const Edge &b, Blend p, double x, double y, double length, Shape shape) {
    if (!p.layerIntro || p.beats != 8 || !p.swap || y-8*b.period < p.cue-.00001 ||
        !steady(b,y-8*b.period) || outro::level(b,y-8*b.period,8*b.period).bass <
        .70*outro::level(b,y,8*b.period).bass) return p;
    const int prefix = int(std::round((y-8*b.period-p.cue)*rate));
    const double pre = double(prefix)/rate;
    if (prefix < 0 || x-8*a.period-pre < a.first+.25) return p;
    for (int beats : {16,12}) {
        const double end = x+(beats-8)*a.period;
        if (end > a.last || (a.grooveEnd && end > a.grooveEnd+4*a.period) ||
            (beats==16 && !steady(a,x))) continue;
        auto q = p;
        q.start = x-8*a.period;
        q.leftSpan = beats*a.period;
        q.duration = q.rightSpan = beats*b.period;
        const auto conflict = shape(q,a,b,y-8*b.period,8./beats);
        if (conflict.voice>.22 || conflict.pitch>.31 || conflict.energy>.8) continue;
        q.beats = beats;
        q.start -= pre;
        q.leftSpan += pre;
        q.duration = q.rightSpan = (prefix+std::round(beats*b.period*rate))/rate;
        q.bassSwap = pre+8*b.period;
        q.center = q.bassSwap/q.duration;
        q.width *= beats*b.period/q.duration;
        if (q.duration <= 24. && q.cue+q.duration+3.25 <= b.last && pickup::earlyEnough(q,length)) return q;
    }
    return p;
}

template<class Shape>
Blend refine(const Edge &a, const Edge &b, Blend p, double length, double strength, Shape shape) {
    if (!p.swap || p.beats < 8 || p.bpm < 105 || p.bpm > 145 ||
        std::min(a.certainty,b.certainty)<.73 || std::min(a.period,b.period)<=0 ||
        std::abs(std::log(a.period/b.period))>.046) return p;
    const double beat = 60./p.bpm;
    const double lock = p.layerIntro ? p.duration-p.beats*beat : 0.;
    const double stretch = (p.leftSpan-lock)/(p.duration-lock);
    if (std::abs(beat*stretch-a.period)>.012 ||
        std::abs(beat*p.rightSpan/p.duration-b.period)>.012) return p;
    const double x = p.start+lock+(p.bassSwap-lock)*stretch;
    const double first = p.cue+p.duration-p.rightSpan;
    const double y = first+p.bassSwap*p.rightSpan/p.duration;
    if (!steady(a,x-8*a.period)) return p;
    const auto base = reference(a,x);
    if (base.level < .025 || base.bass < .012) return p;
    const double original = impact(b,y,base);
    double best = original, score = original;
    Blend winner = p;
    const double bar = 4*b.period;
    const bool roomForBar = p.layerIntro && p.beats==8 && y-p.cue < 2*bar && steady(b,y);
    for (int i=1; i<=8; ++i) {
        const double skip = std::round(i*bar*rate)/rate;
        const double take = y+skip;
        if (take+2*bar > b.last || first+skip+p.rightSpan+3.25 > b.last) break;
        // Even a good entry can borrow a bar of instrumental lead-in for a longer lock.
        const bool longer = roomForBar && i==1 && steady(b,take-2*bar) &&
                            !outro::lastLead(b,y,take,1.);
        if (original >= .78 && !longer) break;
        const double hold = impact(b,take,base);
        const double value = hold-.012*i;
        const bool stronger = value >= original+.10 && value > score;
        if (hold < .58 || (!stronger && !(longer && hold >= original-.035))) continue;
        auto q = p;
        if (p.layerIntro) {
            if (p.beats!=8 || p.duration+skip>24. || p.start-skip<a.first+.25) break;
            q = pickup::crossover(a,b,{x,take,1.},p.cue,true,strength,shape);
            if (!q.swap) continue;
            q.reason = p.reason;
        } else {
            if (outro::lastLead(b,first,first+skip,1.)) break;
            q.cue += skip;
            const auto risk = shape(q,a,b,first+skip,p.bassSwap/p.duration);
            if (risk.voice>.22 || risk.pitch>.31 || risk.energy>.8) continue;
        }
        if (!pickup::earlyEnough(q,length)) continue;
        if (p.layerIntro) {
            q = extend(a,b,q,x,take,length,shape);
            if (!stronger && q.beats==8) continue;
            const double extra = q.duration-q.beats*beat;
            if (extra > lock && outro::lastLead(b,p.cue+lock,p.cue+extra,1.)) continue;
        }
        score = value;
        winner = q;
        winner.houseShiftBars = i;
        best = hold;
        if (best>=.78) break;
    }
    if (best<.58) return p;
    winner.houseGroove = true;
    return extend(a,b,winner,x,y+winner.houseShiftBars*bar,length,shape);
}
} // namespace limusic::house
