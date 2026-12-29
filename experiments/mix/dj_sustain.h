// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "dj_methods.h"

namespace limusic::layers {
// Count near-continuous beats around the exchange. A single loud kick
// may mask a layer briefly, but separate bursts cannot form a longer run.
struct Together {
    static constexpr int extent = 72;
    std::array<int,2*extent> windows{}, shared{};
    int total = 0, current = 0, longest = 0, through = 0;
    double first = 0;
    void add(double relativeBeat, bool audible) {
        const int i = extent + int(std::floor(relativeBeat));
        if (i < 0 || i >= 2*extent) return;
        ++windows[i];
        if (audible) {
            ++shared[i];
            ++total;
            if (!current) first = relativeBeat;
            longest = std::max(longest, ++current);
            if (first <= -.4 && relativeBeat >= .4) through = current;
        } else current = 0;
    }
    int run(double beat) const {
        int count = 0;
        for (int d : {-1,1}) {
            for (int i = d < 0 ? extent-1 : extent; i >= 0 && i < 2*extent; i+=d) {
                if (windows[i]*.1 < .55*beat || shared[i]*3 < windows[i]*2) break;
                ++count;
            }
        }
        return count;
    }
};

// Favor time actually spent together on the grid. Separate vocal tails
// and time spent preparing an intro do not earn this credit.
inline double audibleCredit(const MixTrial &t, double beat) {
    const double value = .40*unit(t.lockedRun/(4*beat)) + .29*unit(t.locked/(6*beat))
                       + .24*unit(t.shared/6.);
    return value * (1.-ease((t.stress-.045)/.05));
}

// A matched groove can cover the whole phrase. Transfer the sub first,
// keep the quieter upper kit through the change and leave room for the lead.
inline Envelope layeredHandoff(double t,double center,double beat,double common,
                                double start,double end,double vocalA,double vocalB,bool hasLead,double clash) {
    const double in=ease((t-start)/(1.35*beat)), out=ease((end-t)/(1.6*beat));
    const double tone=.56-.50*clash;
    const auto pair=[common](double x,double y) {
        const double norm=1./std::sqrt(std::max(1.,x*x+y*y+2*common*x*y));
        return std::array{x*norm,y*norm};
    };
    const double cut=ease(1.+(t-center+.002)/.024)*std::numbers::pi/2;
    const double pulse=ease(1.+(t-center+.002)/.010);
    const double body=ease(1.+(t-center+.002)/.018);
    const double tail=ease((center+2*beat-t)/(1.5*beat));
    const auto kit=pair(std::lerp(1.,.72*out*tail,pulse),std::lerp(.72*in,1.,pulse));
    const auto music=pair(std::lerp(1.,.60*tone*out,body),std::lerp(tone*in,1.,body));
    const auto bass=pair(std::cos(cut),std::sin(cut));
    const auto lead=hasLead ? pair(vocalA,vocalB) : music;
    return {{kit[0],music[0],bass[0],lead[0]}, {kit[1],music[1],bass[1],lead[1]},in*out};
}

struct Sustain {
    double start = 0, finish = 0;
    double compatibility = 0, color = 0;
    bool house = false, percussion = false, lateLead = false, separateLead = false;

    // Stay inside the clocked bars and leave the dry edges and vocal
    // extension alone. An asymmetric handoff can have more room on one side.
    template<class Friction>
    bool plan(Treatment m, const PairFit &pair, const Edge &a, const Edge &b, const Blend &p,
              double begin, double end, double center, double beat, double lock,
              int cue, int gaps, Friction friction) {
        lateLead = pair.delayed && pair.canIsolate && (gaps & 1) && pair.similarity >= .40;
        const bool isolatedBeat = pair.canIsolate && pair.similarity >= .40 && gaps;
        if (p.beats < m.beats || (pair.delayed && !lateLead) || pair.aligned > .85 ||
            std::min(a.certainty,b.certainty) < (isolatedBeat ? .61 : pair.similarity > .55 ? .65 : .68)) return false;
        separateLead = pair.canIsolate;
        house = p.houseGroove || p.dropAt>0.;
        percussion = house && pair.phrase > .33 && !pair.canIsolate && !pair.protect && !pair.pickup &&
                     pair.voiceAtCut < .35 && pair.similarity >= .50;
        if (pair.canIsolate) {
            // With no vocal gap, keep both lead gates fixed and allow
            // at most two bars of support on a closely matched rhythm.
            if (!gaps && pair.phrase > .25 && (pair.similarity < .45 || m.beats > 8)) return false;
        } else if (pair.protect || pair.pickup || (!percussion && pair.phrase > .33) || pair.clash > .62) return false;
        if (m.method != Method::Exchange && (m.method == Method::Carry) != (pair.canIsolate && pair.crossesBeat)) return false;
        if (!house && pair.similarity < .36 && pair.harmony < .32 &&
            !(pair.canIsolate && gaps && pair.similarity >= .22 && pair.clash < .38)) return false;
        const double span = m.beats*beat;
        const bool extendedKit=m.method==Method::Bridge && m.beats>16;
        if (end-begin < span-(extendedKit ? 1.6 : 1.35)*beat) return false;
        const double pre = m.beats == 4 ? 2. : m.beats == 12 && center-begin >= end-center ? 8. : std::floor(m.beats/8.)*4.;
        start = std::max(begin,std::min(center-pre*beat,end-span));
        finish = std::min(end,start+span);
        if (lateLead) {
            if (center-start < 1.9*beat || finish-center+.00001 < beat) return false;
        } else if (std::min(center-start,finish-center)+.00001 < (m.beats==4 ? 1.65 : 2.5)*beat) return false;

        // Inspect both sides of the handoff, including any bars beyond
        // the normal scoring window. A sustained clash vetoes this length.
        double pitch=0, active=0, conflict=0;
        int frames=0;
        for (double t=start+.05; t<finish; t+=.10) {
            const double at = p.tempoRamp ? tempo::fraction(p,t)*p.duration : t;
            const auto &x = a.at(p.start+lock+(at-lock)*(p.leftSpan-lock)/(p.duration-lock));
            const auto &y = b.at(double(cue)/rate+at*p.rightSpan/p.duration);
            const double clash = friction(x,y);
            pitch += clash;
            conflict = clash > .16 ? conflict+.10 : 0.;
            if (!pair.canIsolate && (conflict > beat ||
                (std::abs(t-center)>4*beat && std::min(x.voice,y.voice)>.23))) return false;
            const double floor = pair.canIsolate ? .16 : .25;
            if (std::min(x.energy,y.energy) >= floor*std::max({.2,x.energy,y.energy})) ++active;
            ++frames;
        }
        if (!frames || active < (pair.canIsolate ? .48 : .60)*frames || (!pair.canIsolate && pitch > .085*frames)) return false;
        color = 1.-ease((pitch/frames-.015)/.075);
        compatibility = .32*color+.36*pair.similarity+.32*active/frames;
        return pair.canIsolate || compatibility >= .55;
    }

    Envelope curve(double t, double center, double beat, double common, double similarity,
                   double vocalA, double vocalB, bool hasLead, bool overlay) const {
        const double in = ease((t-start)/(.86*beat));
        const double out = ease((finish-t)/(.95*beat));
        const double cross = ease(.5+(t-center)/(percussion ? .5*beat : overlay ? 1.5*beat : 2.5*beat));
        const double attack = ease(1.+(t-center+.002)/.018);
        const double pulse = .69+.22*similarity;
        const double tone = percussion ? .18*color : separateLead ? .56+.35*color : (.46+.36*color)*(overlay ? .93 : 1.);
        // Trade percussion first and last. Keep the middle register out
        // of the way until the next bar, especially under an exposed lead.
        const double ramp = std::min(2.*beat,.5*std::min(center-start,finish-center));
        const double inBed = lateLead ? ease((t-center+beat)/beat)
                           : house ? ease((t-start-.55*beat)/ramp) : in;
        const double outBed = house ? ease((finish-t-.55*beat)/ramp) : out;
        const auto stage = [common](double a, double b) {
            const double norm = 1./std::sqrt(std::max(1.,a*a+b*b+2.*common*a*b));
            return std::array{a*norm,b*norm};
        };
        const auto kit = stage(std::lerp(1.,pulse*out,attack),std::lerp(pulse*in,1.,attack));
        const auto bed = stage(std::lerp(1.,tone*outBed,cross),std::lerp(tone*inBed,1.,cross));
        const auto low = stage(std::cos(attack*std::numbers::pi/2),std::sin(attack*std::numbers::pi/2));
        const auto lead = stage(vocalA,vocalB);
        return {{kit[0],bed[0],low[0],hasLead ? lead[0] : bed[0]},
                {kit[1],bed[1],low[1],hasLead ? lead[1] : bed[1]},in*out};
    }

    // The original recordings include both singers. Check harmony again
    // with only the parts and gains that are actually present in this mix.
    template<class Friction>
    bool compatible(const Audio &a, const Audio &b, double beat, Friction friction) {
        double total=0, run=0;
        int count=0;
        for (double t=start+.075; t<finish; t+=.125) {
            const int frame = int(t*rate);
            // Pitch classes are normalized. A nearly silent fragment must
            // not veto the whole bar as if the two parts were equally loud.
            double x=0, y=0;
            for (int i=std::max(0,frame-rate/16); i<std::min(int(a.size()),frame+rate/16); i+=8) {
                x += power(a[i]);
                y += power(b[i]);
            }
            const double presence = ease(std::sqrt(std::min(x,y)/(.075+std::max(x,y)))/.42);
            const double clash = presence * friction(pitchAt(a,frame),pitchAt(b,frame));
            total += clash;
            ++count;
            run = clash > .19 ? run+.125 : 0.;
            if (run > std::max(.5,beat)) return false;
        }
        const double mean = total/std::max(1,count);
        compatibility = unit(compatibility+.32*(1.-ease((mean-.02)/.09)-color));
        return mean < .105 && compatibility >= .48;
    }

    // The supporting deck must actually be audible around the exchange,
    // with no material regression in bass, headroom or combined level.
    double preference(MixTrial &trial, const MixTrial &shortMix, double beat, double through, double affinity) const {
        const double length = (finish-start)/beat;
        if (!trial.veto) {
            const bool connected = through >= std::max(2.,.36*length)*beat && through >= shortMix.lockedRun+.5*beat;
            // A staggered stem handoff can improve continuity or avoid a
            // dip even if a compact mix already fills the available bars.
            const bool smoother = affinity>=.72 && trial.shared>=.65*length &&
                trial.lockedRun>=shortMix.lockedRun && trial.locked>=shortMix.locked-.25*beat &&
                trial.level+trial.bass<=shortMix.level+shortMix.bass+.01;
            if (!connected && trial.shared < (trial.beats==4 ? 3. : std::max(4.,.50*length))) trial.veto = "fragmented";
            else if (trial.locked < (connected ? .58 : .62)*length*beat ||
                     (!smoother && trial.locked < shortMix.locked+(connected ? .5 : 1.)*beat)) trial.veto = "coverage";
            else if (trial.level > shortMix.level+.085) trial.veto = "level";
            else if (trial.bass > shortMix.bass+.10) trial.veto = "bass";
            else if (trial.stress > shortMix.stress+.026) trial.veto = "peaks";
        }
        if (trial.veto) return -1.;
        const double duration = unit((trial.shared-shortMix.shared)/12.);
        const double coverage = unit(trial.locked/(length*beat));
        const double clean = unit((trial.lockedRun-shortMix.lockedRun)/(12.*beat));
        const double rhythm = house ? .40*coverage*unit(trial.shared/8.) : 0.;
        return compatibility*(.38*coverage+.68*duration+rhythm)+.32*clean;
    }
};
} // namespace limusic::layers
