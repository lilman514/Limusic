// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "dj_stems.h"
#include "dj_tempo.h"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace limusic::layers {
enum class Method { Cut, Trade, Bridge, Carry, Blend, Sweep, Exchange };

enum class Arrangement { Standard, Vocal, Percussion, OutgoingMelody, IncomingMelody, Return, Interlude };

struct Treatment {
    Method method;
    const char *name;
    double beats;
    Arrangement arrangement = Arrangement::Standard;
    bool melody() const {
        return arrangement == Arrangement::OutgoingMelody || arrangement == Arrangement::IncomingMelody;
    }
    bool sustained() const { return separated() && beats >= 4; }
    bool separated() const { return method == Method::Bridge || method == Method::Carry || method == Method::Exchange; }
};

// Published order is also the tie breaker. Durations refer to the musical
// exchange, independent of the audio window reserved for alignment.
inline constexpr Treatment treatments[] = {
    {Method::Cut, "beat_cut", 0.},
    {Method::Trade, "bass_trade", 2.},
    {Method::Trade, "bass_trade", 4.},
    {Method::Carry, "vocal_carry", 0.},
    {Method::Blend, "harmonic_blend", 4.},
    {Method::Blend, "harmonic_blend", 8.},
    {Method::Sweep, "eq_sweep", 3.},
    {Method::Bridge, "drum_bridge", 8.}, {Method::Carry, "vocal_carry", 8.},
    {Method::Bridge, "drum_bridge", 12.}, {Method::Carry, "vocal_carry", 12.},
    {Method::Bridge, "drum_bridge", 16.}, {Method::Carry, "vocal_carry", 16.},
    {Method::Bridge, "drum_bridge", 24.}, {Method::Bridge, "drum_bridge", 32.},
    {Method::Exchange, "stem_exchange", 8.}, {Method::Exchange, "stem_exchange", 12.},
    {Method::Exchange, "stem_exchange", 16.},
    {Method::Carry, "vocal_carry", 4.},
    {Method::Exchange, "stem_exchange", 20.},
    {Method::Exchange, "stem_exchange", 24.},
    {Method::Exchange, "stem_exchange", 28.},
    {Method::Exchange, "stem_exchange", 32.},
    {Method::Exchange, "live_remix", 8., Arrangement::Vocal},
    {Method::Exchange, "live_remix", 12., Arrangement::Vocal},
    {Method::Exchange, "percussion_relay", 12., Arrangement::Percussion},
    {Method::Exchange, "live_remix", 16., Arrangement::Vocal},
    {Method::Exchange, "percussion_relay", 16., Arrangement::Percussion},
    {Method::Exchange, "live_remix", 20., Arrangement::Vocal},
    {Method::Exchange, "percussion_relay", 20., Arrangement::Percussion},
    {Method::Exchange, "live_remix", 24., Arrangement::Vocal},
    {Method::Exchange, "percussion_relay", 24., Arrangement::Percussion},
    {Method::Exchange, "live_remix", 28., Arrangement::Vocal},
    {Method::Exchange, "percussion_relay", 28., Arrangement::Percussion},
    {Method::Exchange, "live_remix", 32., Arrangement::Vocal},
    {Method::Exchange, "percussion_relay", 32., Arrangement::Percussion},
    {Method::Exchange, "melody_swap", 8., Arrangement::OutgoingMelody},
    {Method::Exchange, "melody_swap", 8., Arrangement::IncomingMelody},
    {Method::Exchange, "melody_swap", 12., Arrangement::OutgoingMelody},
    {Method::Exchange, "melody_swap", 12., Arrangement::IncomingMelody},
    {Method::Exchange, "melody_swap", 16., Arrangement::OutgoingMelody},
    {Method::Exchange, "melody_swap", 16., Arrangement::IncomingMelody},
    {Method::Exchange, "melody_swap", 24., Arrangement::OutgoingMelody},
    {Method::Exchange, "melody_swap", 24., Arrangement::IncomingMelody},
    {Method::Exchange, "melody_swap", 32., Arrangement::OutgoingMelody},
    {Method::Exchange, "melody_swap", 32., Arrangement::IncomingMelody},
};

struct Gains { double rhythm, tone, bass, lead; };
struct Envelope { Gains left, right; double overlap; };

inline double unit(double v) { return std::clamp(v, 0., 1.); }
inline double ease(double t) {
    t = unit(t);
    return t*t*(3.-2.*t);
}

struct PairFit {
    double phrase = 0, clash = 0, harmony = 0, difference = 0, rhythm = 0, similarity = 0;
    double bass = 0, aligned = 0, voiceAtCut = 0;
    bool protect = false, delayed = false, pickup = false, canIsolate = false;
    bool clearCut = false, crossesBeat = false, splitLead = false;
    double clearBeats = 4.;

    bool needsVoice(Treatment m) const {
        return canIsolate && !m.separated() && m.method != Method::Cut &&
               (!clearCut || clearBeats < m.beats*.5);
    }

    bool allows(Treatment m, double room) const {
        if (aligned >= .9999) return m.method == Method::Cut;
        if (m.melody()) return canIsolate && !delayed && rhythm>.24 && similarity>=.30;
        if (m.method == Method::Exchange) return canIsolate && rhythm>.30 && similarity>=.38;
        // A folded rhythm match only qualifies for an audition. Check the
        // actual attacks and summed audio before a drum bridge can win.
        if (m.method == Method::Bridge)
            return m.beats>=8. && similarity>=(m.beats>16 ? .90 : .80) && !pickup && !protect && !splitLead &&
                   (canIsolate ? !crossesBeat && clearCut && phrase<.28 : voiceAtCut<.35);
        if (m.method == Method::Carry) return canIsolate ? crossesBeat : splitLead || phrase > .08 || protect;
        // Keep a safe, non-percussion reference even with a free-time intro
        // or a very short window. An active lead gets its own gate instead.
        if (m.method==Method::Trade && m.beats==2. &&
            (canIsolate || (!protect && phrase<=.08))) return true;
        if (pickup && !canIsolate) return false;
        if (m.method == Method::Cut) return clearCut;
        if (m.beats > room+.05 || (!canIsolate && (protect || voiceAtCut > .52))) return false;
        if (m.method == Method::Blend) return clash < .48 && bass < .88;
        return true;
    }

    // Costs model audible tradeoffs that a level meter alone cannot detect.
    double cost(Treatment m) const {
        const double length = m.beats/4.;
        // With independent vocal gates, the backing can cross hands while
        // a singer finishes. Penalize residual bleed rather than two leads.
        const double conflict = needsVoice(m) ? .10+.17*phrase : phrase;
        switch (m.method) {
        case Method::Cut:
            return .22 + .70*difference + 1.9*voiceAtCut + .36*(1-rhythm)
                   + .20*(1-similarity) - .38*clash - .12*aligned;
        case Method::Trade:
            return .31 + .53*clash*length + .56*conflict + .25*(1-bass)
                   + .14*(1-similarity) + .13*std::abs(length-(1.-.55*difference));
        case Method::Bridge:
            return .51 + .57*(1-rhythm) + .34*clash + .36*phrase;
        case Method::Exchange:
            // The two lead gates remain independent of the instrument changes.
            return .34 + .44*(1.-rhythm) + .30*(1.-similarity) + .41*clash + .11*phrase;
        case Method::Carry:
            if (splitLead && !m.sustained()) return .17 + .24*clash;
            return .29 + .70*(1-phrase) + .17*(1-rhythm) - .16*delayed;
        case Method::Blend:
            return .12 + .26*(1-harmony) + .91*clash*length + .29*rhythm
                   + .53*bass + 1.2*conflict + .23*std::abs(length-(1.+harmony));
        case Method::Sweep:
            return .48 + .19*(1-difference) + .16*rhythm + .62*conflict
                   + .23*clash - .24*std::max(difference,clash);
        }
        return 1.e6;
    }
};

inline double power(Stereo s) { return .5*(s.left*s.left+s.right*s.right); }

// Estimate foreground occupancy from the separated signals and compare
// the harmonic material at corresponding points on the two fitted clocks.
template<class Friction>
PairFit inspectPair(const Audio &left, const Audio &right, const Audio &kitA, const Audio &kitB,
                const Parts &first, const Parts &second, const std::vector<float> &leadA,
                const std::vector<float> &leadB, const Edge &a, const Edge &b, const Blend &p,
                double center, double beat, double lock, int cue, double common, bool ai,
                const Overlap &report, double similarity, Friction friction) {
    PairFit f;
    f.aligned = common;
    f.similarity = similarity < 0 ? .5 : similarity;
    f.delayed = report.exchange > (p.swap ? p.bassSwap : p.duration*p.center);
    f.pickup = lock > .25*beat;
    double n = 0, kit = 0, dry = 0, voice = 0, voicePeak = 0;
    const int step = rate/20;
    for (int i=std::max(0,int((center-4*beat)*rate)); i+step<=int(left.size())
            && i<(center+4*beat)*rate; i+=step) {
        const double t = (i+.5*step)/rate;
        const double at = p.tempoRamp ? tempo::fraction(p,t)*p.duration : t;
        const auto &x = a.at(p.start+std::min(at,lock)+std::max(0.,at-lock)*(p.leftSpan-lock)/(p.duration-lock));
        const auto &y = b.at(double(cue)/rate + at*p.rightSpan/p.duration);
        double da=0, db=0, va=0, vb=0;
        for (int j=i; j<i+step; j+=8) {
            da += power(left[j]);
            db += power(right[j]);
            va += ai ? power(first.voice[j]) : leadA[j]*leadA[j];
            vb += ai ? power(second.voice[j]) : leadB[j]*leadB[j];
            kit += power(kitA[j]) + power(kitB[j]);
        }
        dry += da+db;
        const auto occupied = [ai](double v, double d, double likely) {
            const double local = unit((std::sqrt(v/(.04+d))-.10)*2.4);
            return ai ? local : std::max(.80*local, .76*likely);
        };
        const double ua=occupied(va,da,x.voice), ub=occupied(vb,db,y.voice);
        const double both = std::min(ua,ub), any = std::max(ua,ub);
        voice += .42*any+.58*both;
        voicePeak = std::max(voicePeak,both);
        if (any > .14) f.clearBeats = std::min(f.clearBeats,std::max(0.,std::abs(t-center)-.025)/beat);
        if (std::abs(t-center)<.30*beat) f.voiceAtCut=std::max(f.voiceAtCut,any);
        f.clash += unit(4*friction(x,y));
        double shared=0;
        for (int k=0;k<12;++k) shared+=std::min(x.chroma[k],y.chroma[k]);
        f.harmony += unit(shared*1.5)*std::min(x.tonal,y.tonal);
        f.difference += std::abs(std::sqrt(da)-std::sqrt(db))/(.15+std::sqrt(da)+std::sqrt(db));
        f.bass += std::min(x.bass,y.bass);
        ++n;
    }
    n = std::max(1.,n);
    f.phrase = unit(1.55*voice/n+.21*voicePeak);
    f.rhythm = unit(1.6*std::sqrt(kit/(dry+.01)));
    f.clash = unit(2.1*f.clash/n);
    f.harmony = unit(f.harmony/n);
    f.difference = unit(2*f.difference/n);
    f.bass = unit(1.5*f.bass/n);
    f.protect = f.delayed || (ai && (report.vocalIn+.17>p.duration ||
                (f.phrase>.13 && (report.vocalIn-report.leadSwap>.12 ||
                std::abs(report.leadSwap-center)>.45*beat)))) || f.phrase>.46;
    f.canIsolate = ai;
    f.crossesBeat = f.delayed || report.leadSwap > center + .20*beat || report.vocalIn < center - .20*beat;
    f.clearCut = ai ? !f.delayed && report.phraseFlags == 3 && f.voiceAtCut < .30 &&
                        std::abs(center-report.leadSwap) < .12 && std::abs(center-report.vocalIn) < .12
                    : !f.protect && f.voiceAtCut < .35;
    return f;
}

// During an unclocked build, preview only the top of the new recording.
// The outgoing low end stays at full level until the first locked kick.
inline Envelope pickupTrade(double t, double center, double beat, double gate, double common) {
    const double swap=ease(1.+(t-center+.002)/.032);
    const double amount=.32*ease((t-gate)/(1.5*beat))*(1.-swap);
    const double a=std::cos(swap*std::numbers::pi/2), b=std::sin(swap*std::numbers::pi/2);
    const double norm=1./std::sqrt(1.+2.*common*a*b);
    const double high=std::min(1.,b+amount);
    return {{a*norm,a*norm,a*norm,a*norm},{high*norm,high*norm,b*norm,high*norm},amount};
}

inline Envelope masterCurve(Treatment m, double t, double center, double beat, double common) {
    const double span = m.beats*beat;
    const bool cut = m.method == Method::Cut;
    const double body = cut ? ease(1.+(t-center+.002)/.020) : ease(.5+(t-center)/span);
    const double sub = cut || m.method == Method::Blend ? body : ease(1.+(t-center+.002)/.034);
    const auto pair = [common](double position) {
        const double x = std::cos(position*std::numbers::pi/2);
        const double y = std::sin(position*std::numbers::pi/2);
        const double norm = 1./std::sqrt(1.+2.*common*x*y);
        return std::array{x*norm,y*norm};
    };
    const auto h=pair(body), l=pair(sub);
    return {{h[0],h[0],l[0],h[0]}, {h[1],h[1],l[1],h[1]}, 4*body*(1-body)};
}

// Complementary shelves transfer the low end independently. On a sweep,
// narrow the quieter side to its upper harmonics as it crosses the mix.
struct Shelf {
    double bass=0, lowMid=0;
    double apply(double source, const Gains &g, bool sweep) {
        bass += .017*(source-bass);
        const double high = source-bass;
        if (!sweep) return g.bass == g.tone ? g.tone*source : g.bass*bass + g.tone*high;
        const double amount = (1.-g.tone)*(1.-g.tone);
        lowMid += (.025+.24*amount)*(high-lowMid);
        return g.bass*bass + g.tone*(high-.91*amount*lowMid);
    }
};
} // namespace limusic::layers
