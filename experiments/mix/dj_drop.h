// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "dj_house.h"
#include "dj_drums.h"
#include "dj_tempo.h"
#include <stdexcept>

namespace limusic::drop {
// Keep the opening clock and normalization independent of the later drop.
// Only the drop search can see beyond the end of that first analysis.
inline void extend(Edge &edge, const Audio &data, int window) {
    if (data.size() < (window+4)*rate || edge.rms < 1.e-6) return;
    const int offset = window-2;
    Audio rest(data.begin()+offset*rate,data.end());
    try {
        const auto extra = inspect(rest,false);
        const double scale = extra.rms/edge.rms;
        for (size_t i=16; i<extra.slices.size(); ++i) {
            auto slice = extra.slices[i];
            slice.energy *= scale;
            slice.bass *= scale;
            edge.slices.push_back(slice);
        }
        for (auto hit : drums::extract(rest)) {
            if (hit.time < 2.) continue;
            hit.time += offset;
            edge.drums.push_back(hit);
        }
    } catch (const std::runtime_error &) {
        // Silence after the opening does not invalidate the opening.
    }
}

struct Energy {
    double level = 0, low = 0;
};

inline Energy power(const Edge &e, double start, double span) {
    Energy s;
    int n = 0;
    for (double t=start+.0625; t<start+span; t+=.125) {
        const auto &v = e.at(t);
        s.level += v.energy*v.energy;
        s.low += v.bass*v.bass;
        ++n;
    }
    return {e.rms*std::sqrt(s.level/std::max(1,n)), e.rms*std::sqrt(s.low/std::max(1,n))};
}

struct Grid {
    int count = 0;
    double first = 0, strength = 0;
    bool strong() const { return count >= 6 && strength >= .95; }
};

// A tick over a continuous bass note is not a kick. Check transient energy
// in the actual low band at each expected attack.
inline Grid grid(const Edge &e, double t, double step) {
    Grid g;
    for (int k=0; k<8; ++k) {
        const double hit = house::kick(e,t+k*step);
        if (!k) g.first = hit;
        g.count += hit >= .085;
        g.strength += std::min(.4,hit);
    }
    return g;
}

inline double floor(const Edge &e, double t, double step, Energy ref) {
    double level=1.15, low=1.15;
    for (int j=0;j<16;j+=2) {
        const auto bar = power(e,t+j*step,2*step);
        level = std::min(level,bar.level/ref.level);
        low = std::min(low,bar.low/ref.low);
    }
    return std::min(level,1.12*low);
}

inline double snap(const Edge &e, double t, double step) {
    return e.anchor+std::round((t-e.anchor)/step)*step;
}

inline double localBeat(const Edge &e, double time, double step) {
    std::array<double,16> delta{};
    int n=0;
    for (int i=0;i<16;++i) {
        const double x=time+i*step, r=.12*step;
        auto it=std::lower_bound(e.drums.begin(),e.drums.end(),x-r,
                                 [](const Drum &d,double v){return d.time<v;});
        for (;it!=e.drums.end() && it->time<=x+r;++it)
            if (it->energy[0]>=.085) {
                delta[n++]=it->time-x;
                break;
            }
    }
    if (n<10) return time;
    std::sort(delta.begin(),delta.begin()+n);
    return time+delta[n/2];
}

inline double pulsePeriod(const Edge &e) {
    return e.period >= .62 && e.period <= .84 ? e.period*.5 : e.period;
}

inline Blend bracket(double x, double y, double da, double db, int before, int after) {
    Blend p;
    p.beats = before+after;
    p.leftSpan = std::round(p.beats*da*rate)/rate;
    p.rightSpan = std::round(p.beats*db*rate)/rate;
    p.duration = std::round(.5*(p.leftSpan+p.rightSpan)*rate)/rate;
    p.start = std::round((x-before*da)*rate)/rate;
    p.cue = std::round((y+after*db)*rate)/rate - p.duration;
    p.bpm = 60.*p.beats/p.duration;
    p.tempoRamp = std::abs(da-db) > .00025;
    p.dropAt = y;
    p.swap = true;
    p.bassSwap = tempo::beatTime(p,before);
    p.center = p.bassSwap/p.duration;
    p.bassDepth = 1.;
    p.style = "bass swap";
    p.reason = "phrase";
    return p;
}

// A quieter build can carry a vocal or percussion. Require an independent
// pulse on that side and a solid outgoing groove throughout each added bar.
inline bool usableBar(const Edge &a, const Edge &b, double x, double y, double da, double db, Energy ref) {
    if (x<a.first+.20 || y<b.first+.08) return false;
    const auto left=power(a,x,4*da), right=power(b,y,4*db);
    if (left.level<.62*ref.level || left.low<.45*ref.low ||
        right.level<std::max(.028,.18*ref.level)) return false;
    int kicks=0, pulses=0;
    for (int i=0;i<4;++i) {
        kicks+=house::kick(a,x+i*da)>=.075;
        const double t=y+i*db, tolerance=std::min(.048,.13*db);
        auto hit=std::lower_bound(b.drums.begin(),b.drums.end(),t-tolerance,
                                  [](const Drum &d,double v){return d.time<v;});
        for (;hit!=b.drums.end() && hit->time<=t+tolerance;++hit) {
            if (hit->strength<.16) continue;
            ++pulses;
            break;
        }
    }
    return kicks>=3 && pulses>=2;
}

template<class Shape>
Blend runway(const Edge &a, const Edge &b, const Blend &base, double length,
             double x, double da, double db, Energy ref, Shape shape) {
    if (!(base.dropAt>0.) || std::min(a.certainty,b.certainty)<.68) return base;
    const int before=int(std::lround(tempo::fraction(base,base.bassSwap)*base.beats));
    const int after=base.beats-before;
    Blend best=base;
    for (int n=before+4;n+after<=32 && n<=24;n+=4) {
        if (!usableBar(a,b,x-n*da,base.dropAt-n*db,da,db,ref)) break;
        // Only prepend. Both source downbeats, the end of A and the dry
        // resume frame on B stay fixed even with a changing tempo.
        auto q=bracket(x,base.dropAt,da,db,n,after);
        const double start=q.cue+q.duration-q.rightSpan;
        if (q.start<a.first+.20 || q.cue<0 || start<0 || q.duration>23. ||
            q.start+q.leftSpan>length || !pickup::earlyEnough(q,length) ||
            drums::similarity(a,b,q)<.38) break;
        auto probe=q;
        const auto risk=shape(probe,a,b,start,double(n)/q.beats);
        if (risk.voice>.22 || risk.pitch>.31 || risk.energy>.8) break;
        q.dropFloor=base.dropFloor;
        q.prependedBeats=n-before;
        best=q;
    }
    return best;
}

// A seek or slow preparation may miss the extra bars. Preserve both
// source downbeats and the exact dry resume when shortening the approach.
inline Blend inTime(const Blend &plan, double da, double db, double earliest) {
    auto shorter=plan;
    if (!plan.prependedBeats || plan.start>=earliest) return shorter;
    const int before=int(std::lround(tempo::fraction(plan,plan.bassSwap)*plan.beats));
    for (int cut=4;cut<=plan.prependedBeats && shorter.start<earliest;cut+=4) {
        shorter=bracket(plan.start+before*da,plan.dropAt,da,db,before-cut,plan.beats-before);
        shorter.start=plan.start+plan.leftSpan-shorter.leftSpan;
        shorter.cue=plan.cue+plan.duration-shorter.duration;
        shorter.dropFloor=plan.dropFloor;
        shorter.prependedBeats=plan.prependedBeats-cut;
    }
    return shorter;
}

template<class Shape>
Blend refine(const Edge &a, const Edge &b, const Blend &initial, double length, double strength, Shape shape) {
    if (!a.period || !b.period || std::min(a.certainty,b.certainty)<.61 ||
        a.drums.size()<12 || b.drums.size()<16 || b.dropLimit<=0) return initial;
    const double da = pulsePeriod(a), db = pulsePeriod(b);
    if (std::min(da,db)<.305 || std::max(da,db)>.55 ||
        std::abs(std::log(da/db))>std::min(.065,.053+.03*strength)) return initial;
    const bool fast = std::max(da,db) <= .43;
    const double end = std::min(a.last+.16,length);
    const bool matched = initial.beats >= 8 && initial.bpm>0;
    double x=0, y=0;
    if (matched) {
        const double prefix = initial.layerIntro ? initial.duration-initial.beats*60./initial.bpm : 0.;
        const double change = initial.swap ? initial.bassSwap : initial.center*initial.duration;
        x = initial.start + prefix + (change-prefix)*(initial.leftSpan-prefix)/(initial.duration-prefix);
        y = initial.cue + initial.duration - initial.rightSpan + change*initial.rightSpan/initial.duration;
    } else {
        if (!fast) return initial;
        const double leave = a.grooveEnd>0 ? a.grooveEnd : outro::drop(a,end,strength);
        x = snap(a,std::min(leave>0 ? leave : end,end-3.5),da);
        if (outro::lastLead(a,x-.35,end,1.)>x) return initial;
    }

    // Move by whole bars only if the exit is already fading and no lead
    // would be amputated. Keep the original cut if no active bar is found.
    const double original = x;
    Energy ref;
    for (int j=0; j<=7; ++j) {
        x = original-j*4*da;
        if (x-8*da<a.first-.06 || (j && outro::lastLead(a,x-.35,original+.1,1.)>x)) return initial;
        const auto prev = power(a,x-8*da,4*da), last = power(a,x-4*da,4*da);
        ref = {std::max(prev.level,last.level),std::max(prev.low,last.low)};
        const auto tail = power(a,x-2*da,2*da);
        const auto pulse = grid(a,x-8*da,da);
        if ((pulse.strong() || (pulse.count>=4 && pulse.strength>=.78 && matched)) && ref.level>=.035 && ref.low>=.014 &&
            tail.level>=.67*ref.level && tail.low>=.58*ref.low && house::kick(a,x-da)>=.075) break;
        if (j==7) return initial;
    }
    const auto opening = power(b,y,4*db);
    const auto resume = power(b,initial.cue+initial.duration,4*db);
    const double current = matched ? std::min({floor(b,y,db,ref),resume.level/ref.level,
                                                 1.12*resume.low/ref.low}) : 0.;
    if (matched && current>=.71 && grid(b,y,db).strong() && grid(b,y+8*db,db).strong()) return initial;
    if (!fast && (current>.50 || initial.houseGroove)) return initial;

    double best = -1;
    Blend winner = initial;
    const double last = std::min(b.dropLimit,double(b.slices.size())/8.-16*db);
    const double first = std::max(y+2*db,4*db+b.first);
    for (const auto &candidate : b.drums) {
        if (candidate.time < first || candidate.energy[0]<.10) continue;
        if (candidate.time > last+.05) break;
        // A build and drop can have different beat phases. Fit the phase
        // to the drop itself rather than extrapolating from the intro.
        const double t = localBeat(b,candidate.time,db);
        if (t<first-.03 || t>last) continue;
        const auto kit = grid(b,t,db);
        if (!kit.strong() || kit.first<.10 || !grid(b,t+8*db,db).strong()) continue;
        const double hold = floor(b,t,db,ref);
        if (hold < .47 || hold < current+.10) continue;
        const auto hit = power(b,t,db), body = power(b,t,4*db), prior = power(b,t-4*db,4*db);
        if (hit.level<.48*ref.level || hit.low<.41*ref.low || body.level<.56*ref.level ||
            body.low<.48*ref.low || (matched && body.level<.80*opening.level)) continue;
        const bool onset = prior.low<.68*body.low || prior.level<.67*body.level;
        const int phase = int(std::round((t-(matched ? y : b.strongBeat))/db));
        if (phase%4 && !onset) continue;
        // Avoid joining the middle of a sustained incoming line.
        if (outro::lastLead(b,t-.32,t+.20,1.)>t && b.at(t-.16).voice>.35) continue;
        const int before = x-8*da>a.first+.25 && t-8*db>b.first+.08 ? 8 : 4;
        const int after = x+8*da<end && grid(a,x,da).strong() ? 8 : 4;
        auto q = bracket(x,t,da,db,before,after);
        if (q.start<a.first+.20 || q.start+q.leftSpan>end || q.cue<0 ||
            q.cue+q.duration-q.rightSpan<0 || !pickup::earlyEnough(q,length)) continue;
        const double similarity = drums::similarity(a,b,q);
        if (similarity<.33) continue;
        auto test = q;
        const auto risk = shape(test,a,b,q.cue+q.duration-q.rightSpan,q.center);
        if (risk.voice>.22 || risk.pitch>.31 || risk.energy>.8) continue;
        const double score = .52*std::min(1.,hold) + .21*similarity + .13*onset
                           + .14*std::min(1.,body.low/ref.low) - .0018*t
                           - .12*risk.voice - .23*risk.pitch - .045*(phase%4!=0);
        if (score<=best) continue;
        best = score;
        q.dropFloor = hold;
        winner = q;
    }
    return runway(a,b,winner,length,x,da,db,ref,shape);
}
// Score a link using the music that survives the handoff and the first
// unmodified bar. A positive score requires energy on both sides.
inline double continuity(const Edge &a, const Edge &b, const Blend &p) {
    const double beat=60./p.bpm;
    const double prefix=p.layerIntro ? p.duration-p.beats*beat : 0.;
    const double swap=p.swap ? p.bassSwap : p.center*p.duration;
    const double at=p.tempoRamp ? tempo::fraction(p,swap)*p.duration : swap;
    const double da=beat*(p.leftSpan-prefix)/(p.duration-prefix), db=beat*p.rightSpan/p.duration;
    const double exit=p.start+prefix+(at-prefix)*da/beat;
    const double enter=p.cue+p.duration-p.rightSpan+at*db/beat;
    const double resume=p.cue+p.duration;
    if (std::min(da,db)<=0 || enter+8*db>b.slices.size()/8. || resume+4*db>b.slices.size()/8.) return .5;
    const auto ref=power(a,exit-8*da,8*da);
    if (ref.low<.02 || ref.level<.05 || ref.low<.34*ref.level) return .5;
    const auto opening=power(b,enter,8*db), next=power(b,resume,4*db);
    const auto fit=[](double ratio){ return std::min({1.,ratio,1.45/std::max(.01,ratio)}); };
    return std::min({fit(opening.level/ref.level), fit(next.level/ref.level),
                     fit(opening.low/ref.low), fit(next.low/ref.low)});
}
} // namespace limusic::drop
