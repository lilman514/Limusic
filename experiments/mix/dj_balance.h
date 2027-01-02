// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "dj_methods.h"

namespace limusic::layers {
struct Channel {
    double bass = 0, drumBass = 0;
    bool highPassBacking = false;
    double stems(double dry, double drums, double voice, double low, const Gains &g) {
        // Switch the kick's sub with the bass guitar or synth. Retain the original
        // residual as backing so equal gains always reproduce the dry recording.
        drumBass += .017 * (drums - drumBass);
        if (highPassBacking) bass += .017 * (dry-voice-low-drums-bass);
        return dry*g.tone + (drums-drumBass)*(g.rhythm-g.tone)
             + (low+drumBass+bass)*(g.bass-g.tone) + voice*(g.lead-g.tone);
    }
    double mix(double dry, double drums, double lead, const Gains &g) {
        // Complementary split at about 130 Hz. Only one deck carries the sub at a time.
        bass += .017 * (dry - bass);
        drumBass += .017 * (drums - drumBass);
        return bass * g.bass + (dry - bass) * g.tone
             + (drums - drumBass) * (g.rhythm - g.tone) + lead * (g.lead - g.tone);
    }
};

inline Gains interpolate(Gains a, Gains b, double ratio) {
    return {std::lerp(a.rhythm, b.rhythm, ratio), std::lerp(a.tone, b.tone, ratio),
            std::lerp(a.bass, b.bass, ratio), std::lerp(a.lead, b.lead, ratio)};
}

struct Meter {
    double left = 0, right = 0;
    int frames = 0, total = 0, run = 0, longest = 0;
    void record(DeckDiagram &diagram, double columns, int i, double a, double b) {
        const int bin = std::min(DeckDiagram::count-1,int(i*columns));
        diagram.outgoing[bin] += a;
        diagram.incoming[bin] += b;
        sample(a,b);
        if (frames || !run) return;
        const double lo = (i+1-rate/10)*columns, hi = (i+1)*columns;
        for (int j=int(lo); j<DeckDiagram::count && j<hi; ++j)
            diagram.shared[j] += std::min(hi,j+1.)-std::max(lo,double(j));
    }
    void sample(double a, double b) {
        left += a;
        right += b;
        if (++frames < rate / 10) return;
        const double small = std::min(left, right);
        if (small >= frames * 2.e-4 && small >= .063096 * std::max(left, right)) {
            ++total;
            longest = std::max(longest, ++run);
        } else run = 0;
        frames = 0;
        left = right = 0;
    }
};

// Look ahead one beat at the separated signals. Lift only a real supporting
// part, then correct modest power losses from the crossover or phase cancellation.
struct Balance {
    double a = 1, b = 1;
};

inline std::array<double,2> leadLevels(const std::vector<Balance> &levels,double pos,double a,double b) {
    const int j=int(pos);
    return {a*std::lerp(levels[j].a,levels[j+1].a,pos-j),b*std::lerp(levels[j].b,levels[j+1].b,pos-j)};
}

inline Balance balance(const Audio &dryA, const Audio &dryB, const Audio &a, const Audio &b,
                       int index, double beat, double common, double center, double amount, bool held, double focus=1.) {
    if (amount <= 0 || common >= .96) return {};
    const int half = int(.5 * (held ? std::clamp(.55*beat,.18,.34) : std::clamp(beat,.36,.65)) * rate);
    const int start = std::max(0, index - half), end = std::min(int(a.size()), index + half);
    double aa = 0, bb = 0, ab = 0, xx = 0, yy = 0;
    const auto dot = [](Stereo u, Stereo v) { return u.left*v.left + u.right*v.right; };
    for (int i = start; i < end; i += 4) {
        aa += dot(a[i], a[i]);
        bb += dot(b[i], b[i]);
        ab += dot(a[i], b[i]);
        xx += dot(dryA[i], dryA[i]);
        yy += dot(dryB[i], dryB[i]);
    }
    const double noise = .0001 * (end - start) / 2;
    const auto support = [&](double main, double part) {
        if (focus<=0.) return 1.;
        // A sustained second part should sit about 5 dB under the main deck.
        // Limit makeup gain and leave noise or missing material alone.
        const double present = ease((part - .25*noise) / (held ? 1.25*noise : 2*noise));
        const double target = (held ? .32 : .16)*focus;
        return std::lerp(1., std::clamp(std::sqrt(target*main/(part+.1*noise)), 1., held ? 2.65 : 2.),
                         amount * present * (1.-common));
    };
    const double t = (double(index)/rate - center)/beat;
    const double aGain = std::lerp(1., support(bb, aa), held ? ease(t*3.+.8) : ease(t+.5));
    const double bGain = std::lerp(1., support(aa, bb), held ? ease(.8-t*3.) : ease(.5-t));
    const double power = aa*aGain*aGain + bb*bGain*bGain + 2*ab*aGain*bGain;
    const double reference = std::lerp(xx, yy, ease(.5 + t/3.));
    const double target = std::lerp(reference, std::max(xx,yy), .75*ease(1.-std::abs(t)/2.));
    const double gain = std::lerp(1., std::clamp(std::sqrt((target+noise)/(power+noise)), held ? .89 : .96, 1.25), amount);
    return {gain*aGain, gain*bGain};
}

// Limit fast makeup-gain spikes under an exposed line. Work both ways
// through the 20 ms controls so the fade anticipates a loud incoming hit.
inline void smoothLeadBalance(std::vector<Balance> &gains,double start,double finish,double Balance::*side) {
    if (finish-start<.15 || gains.size()<3) return;
    const int first=std::max(1,int((start-.30)*50));
    const int last=std::min(int(gains.size())-2,int((finish+.30)*50));
    const auto limit=[&](int i,int neighbour) {
        const double t=i*.02;
        const double outside=ease(std::max(start-t, t-finish)/.30);
        auto &g=gains[i].*side;
        const double step=.045+2.5*outside*outside;
        const double ceiling=std::min(1.34+2.*outside,gains[neighbour].*side+step);
        g=std::min(g,std::max(1.,ceiling));
    };
    for (int i=first;i<=last;++i) limit(i,i-1);
    for (int i=last;i>=first;--i) limit(i,i+1);
}

// Anticipate peaks in the combined stems. Apply the same small trim to
// both decks so a loud hit cannot change their relative balance.
template<class Correction>
inline void reserveHeadroom(std::vector<Balance> &gains, const Audio &a, const Audio &b,
                            double start, double finish, Correction correction) {
    constexpr int step=rate/50;
    std::vector<double> scale(gains.size(),1.);
    const int end=std::min(int(std::min(a.size(),b.size())),int(finish*rate));
    for (int i=std::max(0,int(start*rate)); i<end; i+=2) {
        const int j=i/step;
        const double t=double(i%step)/step;
        const double x=std::lerp(gains[j].a,gains[j+1].a,t);
        const double y=std::lerp(gains[j].b,gains[j+1].b,t);
        const double peak=std::max(std::abs(x*a[i].left+y*b[i].left),
                                   std::abs(x*a[i].right+y*b[i].right))*correction(double(i)/rate);
        if (peak<=.96) continue;
        const double ratio=std::max(.93,.96/peak);
        scale[j]=std::min(scale[j],ratio);
        scale[j+1]=std::min(scale[j+1],ratio);
    }
    for (int i=1;i<int(scale.size());++i) scale[i]=std::min(scale[i],scale[i-1]+.018);
    for (int i=int(scale.size())-2;i>=0;--i) scale[i]=std::min(scale[i],scale[i+1]+.03);
    for (int i=0;i<int(scale.size());++i) {
        const double t=i*.02;
        const double factor=std::lerp(1.,scale[i],ease(std::min(t-start,finish-t)/.15));
        gains[i].a*=factor;
        gains[i].b*=factor;
    }
}

// Match the first beat after separation. Measure the actual sum so that
// cancellation and leftover parts from the other deck count toward the trim.
inline double beatTrim(const Audio &a, const Audio &b, const std::vector<Balance> &gains,
                       int step, double center, double beat) {
    const int at = int(std::lround(center*rate)), span = int(std::lround(beat*rate));
    if (at < span || at+span+rate/8 > int(a.size())) return 1.;
    const auto rms = [&](int from) {
        double power = 0;
        for (int i = from; i < from+span; i += 4) {
            const auto &g = gains[i/step], &h = gains[i/step+1];
            const double t = double(i%step)/step;
            const double ga = std::lerp(g.a,h.a,t), gb = std::lerp(g.b,h.b,t);
            const double l = a[i].left*ga + b[i].left*gb;
            const double r = a[i].right*ga + b[i].right*gb;
            power += l*l+r*r;
        }
        return std::sqrt(2.*power/span);
    };
    const double before = rms(at-span), after = rms(at);
    if (std::min(before,after) < .04) return 1.;
    if (before > after) return std::clamp(.93*before/after, 1., 1.65);
    // A fading bar is a poor reference for turning down a new kick.
    const double prior = at >= 2*span ? rms(at-2*span) : before;
    return std::clamp(1.25*std::max(prior,before)/after, .78, 1.);
}

} // namespace limusic::layers
