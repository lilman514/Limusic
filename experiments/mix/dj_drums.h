// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "dj_percussion.h"
#include "dj_pickup.h"
#include "dj_tempo.h"

namespace limusic::drums {
// A low-resolution HPSS pass for search. Keep only onset times and relative
// low/middle/high attack strengths. The renderer separates the stereo audio.
constexpr int bands = 24, fps = 100;
using Frame = std::array<float, bands>;
using Accent = std::array<double, 3>;

inline std::vector<Drum> extract(const Audio &audio) {
    constexpr int n = 512;
    static const layers::FFT<n> transform;
    std::array<std::complex<float>,n> block;
    std::vector<Frame> bank(audio.size() / (rate/fps));
    constexpr int boundaries[] = {1,3,5,7,10,13,16,20,25,31,38,46,55,65,76,88,101,115,131,148,166,185,206,230,256};
    float loudest = 0;
    for (int t = 0; t < int(bank.size()); ++t) {
        for (int i = 0; i < n; ++i) {
            const int j = t*(rate/fps) + (i-n/2)*4;
            float sum = 0;
            if (j >= 0 && j+4 <= int(audio.size()))
                for (int k = j; k < j+4; ++k) sum += audio[k].left + audio[k].right;
            block[i] = {sum*transform.window[i], 0.f};
        }
        transform.run(block);
        for (int k = 0; k < bands; ++k) {
            float power = 0;
            for (int i = boundaries[k]; i < boundaries[k+1]; ++i) power += std::norm(block[i]);
            bank[t][k] = std::sqrt(power/(boundaries[k+1]-boundaries[k]));
            loudest = std::max(loudest,bank[t][k]);
        }
    }
    // Compare the neighborhood across frequency with the persistent energy
    // at this frequency. Stationary pitched notes lose weight in this mask.
    std::vector<Accent> flux(bank.size());
    Accent peak{};
    for (int t = 6; t+6 < int(bank.size()); ++t) {
        for (int k = 0; k < bands; ++k) {
            const float increase = bank[t][k]-bank[t-2][k];
            if (increase <= 0) continue;
            const auto bed = layers::median<13>([&](int i){return bank[t+i][k];});
            const auto hit = layers::median<5>([&](int i){return bank[t][std::clamp(k+i,0,bands-1)];});
            const auto mask = hit*hit/(hit*hit+bed*bed+1.e-9f);
            const int lane = k < 3 ? 0 : k < 14 ? 1 : 2;
            flux[t][lane] += mask*increase;
        }
        for (int i=0; i<3; ++i) peak[i] = std::max(peak[i],flux[t][i]);
    }
    // Normalizing a steady tone's tiny spectral leakage fabricates periodic attacks.
    const double largest = *std::max_element(peak.begin(),peak.end());
    if (largest < .025*loudest) return {};
    const double floor = std::max(.03*largest,.012*loudest);
    std::vector<double> strength(flux.size());
    for (int t=0; t<int(flux.size()); ++t) {
        for (int i=0; i<3; ++i) flux[t][i] /= peak[i]+floor+1.e-8;
        strength[t] = flux[t][0]+.75*flux[t][1]+.6*flux[t][2];
    }
    std::vector<Drum> hits;
    for (int i=4; i+4<int(strength.size()); ++i) {
        if (strength[i] < .12 || std::max_element(strength.begin()+i-4,strength.begin()+i+5) != strength.begin()+i)
            continue;
        hits.push_back({i/double(fps),flux[i],strength[i]});
    }
    return hits;
}

inline Edge analyze(const Audio &sound, Edge edge, bool ending) {
    auto events = extract(sound);
    if (events.size() >= 16 && (!edge.period || edge.certainty < .61)) {
        Edge drums = edge;
        drums.attacks.clear();
        for (const auto &hit : events) drums.attacks.push_back({hit.time,hit.strength});
        drums.hits = int(events.size());
        auto fit = clubClock(drums, ending);
        if (fit.period && fit.certainty >= .66) edge = std::move(fit);
    }
    edge.drums = std::move(events);
    return edge;
}

// Fold two bars onto the actual handoff, retaining syncopation, backbeats
// and the difference between bass, snare-range and high-frequency events.
struct Pattern {
    std::array<Accent,16> slots{};
    int hits = 0;
    Pattern(const Edge &edge, double at, double period, bool ending) {
        const double start = ending ? at-8*period : at;
        for (const auto &hit : edge.drums) {
            const double phase = (hit.time-start)*4/period;
            if (phase < -.5 || phase >= 31.5) continue;
            const int bin = int(std::round(phase)) % 16;
            const double weight = 1.-std::abs(phase-std::round(phase));
            for (int k=0; k<3; ++k) slots[bin][k] += weight*hit.energy[k];
            ++hits;
        }
    }
};

inline double similarity(const Edge &a, const Edge &b, const Blend &p) {
    if (p.beats < 8 || p.bpm <= 0 || a.drums.empty() || b.drums.empty()) return -1;
    const double t = p.swap ? p.bassSwap : p.center*p.duration;
    const double beat = 60./p.bpm;
    const double lock = p.layerIntro ? p.duration-p.beats*beat : 0.;
    const double step = beat*(p.leftSpan-lock)/(p.duration-lock);
    const double elapsed = p.tempoRamp ? tempo::fraction(p,t)*p.duration : t;
    const Pattern x(a,p.start+lock+(elapsed-lock)*step/beat,step,true);
    const Pattern y(b,p.cue+p.duration-p.rightSpan+elapsed*p.rightSpan/p.duration,beat*p.rightSpan/p.duration,false);
    if (std::min(x.hits,y.hits) < 4) return -1;
    double xx=0, yy=0, xy=0;
    for (int i=0; i<16; ++i) for (int k=0; k<3; ++k) {
        const double u=x.slots[i][k], v=y.slots[i][k], w=k==0 ? 1.5 : 1.;
        xx+=w*u*u; yy+=w*v*v; xy+=w*u*v;
    }
    return std::clamp(xy/std::sqrt(xx*yy+1.e-16),0.,1.);
}

// Try the isolated transients when the full-band clock has a valid tempo
// but the mix is too busy for the normal attack detector at the boundary.
template<class Lead, class Shape>
Blend bridge(const Edge &a, const Edge &b, double length, double push, Shape shape) {
    if (a.grooveEnd || a.melodic || b.melodic || !a.period || !b.period ||
        a.drums.size()<16 || b.drums.size()<16 || std::min(a.certainty,b.certainty)<.65 ||
        std::abs(std::log(a.period/b.period)) > .053+.03*push || 8*b.period > 8.) return {};
    const auto percussive = [](const Edge &edge) {
        Edge out = edge;
        out.attacks.clear();
        for (const auto &h : edge.drums)
            if (h.strength >= .21) out.attacks.push_back({h.time,h.strength});
        return out;
    };
    const auto left = percussive(a), right = percussive(b);
    const double end = std::min(length,a.last+.16), cue = std::max(0.,b.first-.09);
    const double drop = outro::drop(a,end,push);
    const double leave = std::min(drop>0 ? drop : end,length-3.25);
    const double entry = outro::pickup(b,cue,16.,a.rms);
    if (entry<0) return {};
    Blend best;
    double bestScore = 0;
    for (int i=0; i<3; ++i) {
        const double x = leave-i*4*a.period;
        if (x<a.first+4*a.period) break;
        for (int j=0; j<4; ++j) {
            const double y = std::max(entry+.65,5*b.period)+j*4*b.period;
            if (y+4*b.period>23.) break;
            const auto lock = pickup::align(left,right,end,cue,x,y,0.,push);
            if (lock.score<=0 || !pickup::safeExit(a,b,lock,end)) continue;
            Lead intro;
            bool buried = false;
            for (double t=cue; t<lock.right-4*b.period; t+=.125)
                if (intro.present(b.at(t))) { buried=true; break; }
            if (buried) continue;
            auto p = pickup::crossover(a,b,lock,cue,true,push,shape);
            if (!pickup::earlyEnough(p,length) || p.duration>24.) continue;
            const double match = similarity(a,b,p);
            if (match < .50) continue;
            const double score = match+.1*lock.score-.025*j-.02*i;
            if (score > bestScore) {
                bestScore = score;
                best = p;
            }
        }
    }
    return best;
}
} // namespace limusic::drums
