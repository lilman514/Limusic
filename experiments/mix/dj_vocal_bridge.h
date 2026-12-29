// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "dj_balance.h"
#include "dj_judge.h"
#include "dj_remix.h"
#include "dj_unlocked_exchange.h"

namespace limusic::layers {
namespace bridge {
// A single measured pulse sets the phrase detector's search width. The decks
// remain on their own clocks and the exchange follows an actual incoming hit.
inline double window(const Edge &x, const Edge &y) {
    for (const auto *edge : {&x, &y})
        if (edge->period >= .22 && edge->period <= 1.1 && edge->certainty >= .5)
            return edge->period;
    return 0.;
}

template<class Friction>
double findHit(const Audio &right, const Parts &a, const Parts &b, const reply::Track &singer,
               double center, double period, Friction friction) {
    const auto &line = singer.lines.back();
    const double end = line.release();
    const double start = std::max({.35, center-1.45, line.onset(), end-1.80});
    const double last = std::min(end-.52, center+.35);
    double best = 0., cut = -1.;
    for (int k = int(std::ceil(start*100)); k <= int(last*100); ++k) {
        const double t = k*.01;
        const double hit = leadRms(b.drums,t,t+.04);
        if (hit < .045 || hit < 1.9*leadRms(b.drums,t-.04,t) ||
            hit < leadRms(b.drums,t+.01,t+.05) || hit <= leadRms(b.drums,t-.01,t+.03)) continue;
        // Avoid a second kick in the wake of the outgoing attack.
        if (leadRms(a.drums,t-.13,t) > .75*hit ||
            leadRms(b.drums,t,end) < std::max(.018,.43*leadRms(a.drums,t-.34,t)) ||
            leadRms(b.bass,t,end) < .45*leadRms(a.bass,t-.34,t)) continue;
        int active = 0;
        for (int i=k; i<line.stop; ++i) {
            const auto &f = singer.frames[i];
            active += f.ratio >= 1. && f.voice >= std::max(.018,.22*f.dry);
        }
        const double density = double(active)/(line.stop-k);
        if (density < .62) continue;
        const double match = Remix::match(right,b,b.drums,a.voice,t,end,period,density,friction);
        if (match <= 0.) continue;
        const double score = match + .12*unit(hit/.14) - .12*std::abs(t-center);
        if (score > best) { best = score; cut = t; }
    }
    return cut;
}

template<class Friction>
bool render(Audio &left, const Audio &right, const Parts &a, const Parts &b,
            double center, double period, Overlap &report, Friction friction) {
    const double off = report.leadSwap, on = report.vocalIn;
    const double length = double(left.size())/rate;
    if (report.phraseFlags != 3 || off < .90 || on < off || on-off > .70 || on > length-.15) return false;
    const int count = int(left.size()/reply::tick);
    const reply::Track singer(left,a.voice,count), next(right,b.voice,count);
    if (singer.lines.empty()) return false;
    const auto &ending = singer.lines.back();
    if (!ending.clear() || ending.release() > off-.04 || ending.release() < off-.35 ||
        !singer.quiet(off-.04,off+.04,ending.level) || !next.quiet(on-.05,on+.05,.05)) return false;
    for (const auto &line : next.lines)
        if (line.onset() < on && line.release() > on) return false;
    const double cut = findHit(right,a,b,singer,center,period,friction);
    if (cut < 0.) return false;

    // Exchange the entire backing ahead of the attack. Only the outgoing
    // vocal survives it. Both vocal faders move inside measured breaths.
    const auto open = [on](double t) { return ease(.5+(t-on)/.060); };
    Meter meter;
    DeckDiagram diagram;
    Audio mix(left.size());
    const double columns = double(DeckDiagram::count)/left.size();
    double excess = 0.;
    for (int i=0; i<int(left.size()); ++i) {
        const double t = double(i)/rate;
        const double swap = ease(1.+(t-cut+.006)/.036);
        const double out = swap >= 1. ? 0. : std::cos(swap*std::numbers::pi/2);
        const double in = swap >= 1. ? 1. : std::sin(swap*std::numbers::pi/2);
        const double hold = 1.-ease(.5+(t-off)/.060);
        const double l1 = out*left[i].left + (hold-out)*a.voice[i].left;
        const double r1 = out*left[i].right + (hold-out)*a.voice[i].right;
        const double l2 = in*right[i].left + (open(t)-in)*b.voice[i].left;
        const double r2 = in*right[i].right + (open(t)-in)*b.voice[i].right;
        const double l = l1+l2, r = r1+r2;
        const double peak = std::max(std::abs(l),std::abs(r));
        const double knee = 1.-.14*ease(swap*2.)*hold;
        const double range = std::max(1.e-10,1.-knee);
        const double gain = peak > knee ? (knee+range*std::tanh((peak-knee)/range))/peak : 1.;
        if (peak > 1.) excess += (peak-1.)*(peak-1.);
        mix[i] = {float(l*gain),float(r*gain)};
        const double x = (l1*l1+r1*r1)*gain*gain, y = (l2*l2+r2*r2)*gain*gain;
        meter.record(diagram,columns,i,x,y);
    }
    if (meter.total < 5 || meter.longest < 4) return false;
    const double base = leadRms(left,cut-.34,cut);
    for (double t=cut; t<=on; t+=.125) {
        const double level = leadRms(mix,t,t+.24);
        if (level < std::max(.032,.54*base) || level > 1.75*std::max(.045,base)) return false;
    }
    auto trial = judge({Method::Carry,"vocal_bridge",0.}, {}, left,right,mix,cut,period,excess,cut,off);
    if (trial.level > .36 || trial.bass > .42 || trial.stress > .025) return false;
    report.total = trial.total = meter.total*.1;
    report.longest = trial.longest = meter.longest*.1;
    report.winner = int(report.trials.size());
    report.trials.push_back(trial);
    report.diagram = diagram;
    report.stemMix = true;
    report.outgoingVoiceMeasured = true;
    report.exchange = cut;
    report.audibleAt = cut-.042;
    if (report.measureTiming) measureLead(report,b.voice,mix,open);
    left.swap(mix);
    return true;
}
} // namespace bridge

template<class Friction>
bool vocalBridge(Audio &left, const Audio &right, const Edge &x, const Edge &y, const Blend &p,
                 Overlap &report, Friction friction) {
    if ((p.beats >= 8 && p.bpm > 0.) || report.budgetMs < 5500 || left.size() != right.size() ||
        left.size() < 2*rate || left.size() > 30*rate) return false;
    const double pulse = bridge::window(x,y);
    // With no measured pulse use a half-second phrase analysis window only.
    const double period = pulse>0. ? pulse : report.deepMix ? .50 : 0.;
    const double center = p.swap ? p.bassSwap : p.duration*p.center;
    if (!period || center < .35 || center > p.duration-.15) return false;
    Parts a, b;
    Overlap trial;
    trial.deepMix = report.deepMix;
    trial.refinementRound = report.refinementRound;
    trial.budgetMs = report.budgetMs-500;
    trial.measureTiming = report.measureTiming;
    trial.lineTimings = "[[],[]]";
    if (!separatePair(left,right,center,period,a,b,trial,{})) return false;
    report.reusedStems = trial.reusedStems;
    if ((report.avoidStemExchange || !unlocked::render(left,right,a,b,center,period,trial,friction)) &&
        (!pulse || !bridge::render(left,right,a,b,center,period,trial,friction))) return false;
    trial.budgetMs = report.budgetMs;
    report = std::move(trial);
    return true;
}
} // namespace limusic::layers
