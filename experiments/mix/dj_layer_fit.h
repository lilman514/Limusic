// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "dj_audition.h"
#include "dj_drums.h"

namespace limusic::layerfit {
// Rank a possible audition from the measured edges. Only the renderer
// can verify which parts are isolated and audible in the finished mix.
inline double window(const Edge &a, const Edge &b, const Blend &p, double similarity, double energy) {
    if (p.beats < 8 || p.beats > 64 || !(p.bpm > 0. && p.duration > 0.) ||
        a.slices.empty() || b.slices.empty()) return .5;
    const double prefix = p.layerIntro ? p.duration - p.beats*60./p.bpm : 0.;
    if (!(prefix >= -.001 && prefix < p.duration)) return .5;
    const double da = (p.leftSpan-prefix)/p.beats;
    const double db = (p.duration-prefix)*p.rightSpan/(p.duration*p.beats);
    if (!(da >= .25 && da <= 1. && db >= .25 && db <= 1.)) return .5;
    const auto [x, y] = refine::pivot(p);
    const double before = (x-p.start-prefix)/da, after = p.beats-before;
    if (!(before >= 2.5 && after >= 2.5)) return .22;

    // Count supported time on each side of the pivot. A distant loud bar
    // cannot stand in for the missing backing of a quiet entrance.
    double active = 0., leadA = 0., leadB = 0., collision = 0.;
    const auto reach = [&](double beats, double direction) {
        double gap = 0., length = 0.;
        for (double t = .125; t < beats; t += .25) {
            const auto &u = a.at(x+direction*t*da), &v = b.at(y+direction*t*db);
            if (std::min(u.energy,v.energy) < .16*std::max({.2,u.energy,v.energy})) {
                gap += .25;
                if (gap > .5) break;
                continue;
            }
            gap = 0.;
            length = t+.125;
            active += .25;
            leadA += .25*std::max(0.,u.voice-v.voice)*phrase::unit(v.energy/.55);
            leadB += .25*std::max(0.,v.voice-u.voice)*phrase::unit(u.energy/.55);
            collision += .25*std::min(u.voice,v.voice);
        }
        return length;
    };
    const double pre = reach(before,-1.);
    const double post = reach(after,1.);
    if (active < .48*p.beats || std::min(pre,post) < 2.5 || energy < .38) return .24;

    const auto outgoing = entry::support(a,x-4*da,da), incoming = entry::support(b,y,db);
    const double grid = phrase::unit(std::min(outgoing.grid,incoming.grid)/.56);
    const double pulse = phrase::unit(std::min(outgoing.drum,incoming.drum)/.38);
    const double rhythm = .55*similarity + .25*grid + .20*pulse;
    const double room = phrase::unit(std::min(pre,post)/4.)*phrase::unit(active/16.);
    const double harmony = phrase::compatibility(a,b,x,y,da,db,pre,post);
    const double lead = std::max(leadA,leadB) + .4*std::min(leadA,leadB);
    const double space = phrase::unit(.5 + (lead-1.5*collision)/active);
    const double confidence = std::min(a.certainty,b.certainty);
    const double score = .28*room + .24*rhythm + .17*energy + .12*space +
                         .11*phrase::unit(.5+3.*harmony) + .08*phrase::unit((confidence-.55)/.25);
    if (!std::isfinite(score)) return .5;
    if (confidence < .61 || similarity < .30 || harmony < -.25 || collision > .22*active)
        return std::min(.49,score);
    // Break close ties with uninterrupted vocal space. A possible cycle
    // only helps when the pivot has support on both decks.
    const double live=phrase::complement(a,b,x,y,da,db,pre,post);
    const double repeated=p.swap && grid>=.50 && pulse>=.45 && before>=4. ?
        phrase::loopFit(a,b,x,y,da,db) : 0.;
    return phrase::unit(score+.055*live+.035*repeated);
}

inline double estimate(const Edge &a, const Edge &b, const Blend &plan, double similarity, double energy) {
    if (similarity < 0.) return .5;
    const double base = window(a,b,plan,similarity,energy);
    auto longer = plan;
    if (!audition::extendSection(longer,a,b,0.,0)) return base;
    return std::max(base,window(a,b,longer,similarity,energy)-.04);
}

inline void append(QJsonArray &link, const Edge &a, const Edge &b, const Blend &plan, const QJsonObject &req) {
    const double similarity = drums::similarity(a,b,plan);
    const bool remix = req["remixFit"].toBool();
    const bool energy = remix || req["energyFit"].toBool();
    if (similarity < 0. && !energy) return;
    link.append(similarity >= 0. ? similarity : .5);
    const bool groove = plan.houseGroove || plan.dropAt > 0.;
    if (energy || (groove && req["houseGrooves"].toBool())) link.append(groove);
    if (!energy) return;
    const double hold = drop::continuity(a,b,plan);
    link.append(hold);
    if (remix) link.append(estimate(a,b,plan,similarity,hold));
}
} // namespace limusic::layerfit
