// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "dj_methods.h"

namespace limusic::layers {
// Choose a gap in the two foreground lines within the locked bars. When
// both stay active, prefer keeping the first lead over the new drum pattern.
inline double exchangeLead(const std::vector<float> &a, const std::vector<float> &b,
                           double beat, double center, double start, double end) {
    const auto level = [](const std::vector<float> &v, double t, double width) {
        const int begin = std::max(0, int((t-width*.5)*rate));
        const int stop = std::min(int(v.size()), int((t+width*.5)*rate));
        double power = 0;
        for (int i=begin; i<stop; i+=4) power += v[i]*v[i];
        return std::sqrt(4.*power/std::max(1,stop-begin));
    };
    const double main = level(a,center,4*beat), next = level(b,center,4*beat);
    if (std::max(main,next) < .007) return -1;
    double best = 1.e9, choice = center;
    for (int i=-6; i<=6; ++i) {
        const double t = center+i*beat*.25;
        if (t < start+.45*beat || t > end-.45*beat) continue;
        const double leaving = level(a,t+.08,.24)/(.008+main);
        const double entering = level(b,t-.08,.24)/(.008+next);
        const double cost = .66*leaving+.55*entering+.05*std::abs(i-2)+.04*(i%2!=0);
        if (cost < best) { best=cost; choice=t; }
    }
    return choice;
}

inline double leadRms(const Audio &track, double from, double to) {
    const int first=std::max(0,int(std::lround(from*rate)));
    const int last=std::min(int(track.size()),int(std::lround(to*rate)));
    double sum=0;
    for (int i=first;i<last;++i) {
        const auto &s=track[i];
        sum+=s.left*s.left+s.right*s.right;
    }
    return std::sqrt(sum/(2*std::max(1,last-first)));
}

struct LeadFade {
    double start, finish;
    bool sustained = false;

    double fall(double t) const {
        if (t>=finish) return 0.;
        const double x=ease((t-start)/(finish-start));
        return sustained ? 1.-x : std::cos(x*std::numbers::pi/2);
    }

    double gain(double t) const {
        const double x=ease((t-start)/(finish-start));
        return sustained ? x : std::sin(x*std::numbers::pi/2);
    }
};

// A breath can hide a short edit. An already audible vowel cannot.
// Limit pre-roll against the outgoing voice, and settle before the dry tail.
inline LeadFade incomingLead(const Audio &voice, double at, double off, double beat,
                             double gate, double end, bool ai, bool gap) {
    const double span=ai && !gap ? .105 : .024;
    const LeadFade normal{at-.5*span,at+.5*span};
    if (!ai || at<=gate || at>=end || voice.empty()) return normal;
    const double before=leadRms(voice,at-.065,at);
    const double after=leadRms(voice,at,at+.065);
    const double across=leadRms(voice,at-.015,at+.015);
    const double active=std::max({before,after,across});
    if (active<.012 || (gap && across<.009 && before<.012)) return normal;
    if (before<.009 && after>.022 && before<.22*after) {
        // The new line starts on the cue. Open during the measured breath.
        return {std::max(gate,at-.060),at};
    }
    if (across<.008 && after<.012) return normal;
    const double length=std::clamp(.95*beat,.275,.440);
    const double post=std::min(end-at,.55*length);
    const double pre=std::min({length-post,.55*length,std::max(0.,at-off)+1.35*post});
    if (post<.01 || at-std::max(gate,at-pre)+post<span) return normal;
    return {std::max(gate,at-pre),at+post,true};
}

// Keep short edits inside real breaths. For a held note the release follows
// the backing tail. Two voices crossing the same cue share one power curve.
inline LeadFade outgoingLead(const Audio &leaving,const Audio &arriving,LeadFade proposed,
                             LeadFade &lead,double on,double beat,double gate,double end) {
    const double off=.5*(proposed.start+proposed.finish);
    if (leaving.empty() || off<=gate || off>=end) return proposed;
    if (leadRms(leaving,proposed.start,proposed.finish)<.008) return proposed;
    if (leadRms(leaving,off-.012,off+.012)<.008) return {off-.012,off+.012};
    if (leadRms(leaving,off,off+.024)<.008) return {off,std::min(end,off+.024)};
    if (leadRms(leaving,off-.024,off)<.008) return {std::max(gate,off-.024),off};

    const bool paired=std::abs(on-off)<=.020 && leadRms(arriving,on-.025,on)>=.012 &&
                      leadRms(arriving,on,on+.025)>=.012;
    const double length=std::max({std::clamp(1.6*beat,.440,.850),proposed.finish-proposed.start,
                                  paired ? lead.finish-lead.start : 0.});
    double stop=std::min(end,off+.5*length);
    // Do not carry another word through a rest or cover a fresh attack.
    for (double t=off;t+.040<=stop;t+=.020) {
        if (leadRms(leaving,t,t+.040)<.008) { stop=t+.020; break; }
        if (!paired && t+.020>=on && leadRms(arriving,t,t+.020)>=.012) { stop=t; break; }
    }
    double start=std::max(gate,stop-length);
    if (paired) {
        for (double t=on;t-.040>=start;t-=.020)
            if (leadRms(arriving,t-.040,t)<.008) { start=t-.020; break; }
        lead={start,stop};
    }
    return {start,stop,!paired};
}

// Sample the actual incoming fader including deck balance and beat trim,
// before the stereo limiter. Ignore movement during a silent breath.
template<class Gain>
void measureLead(Overlap &report, const Audio &voice, const Audio &output, Gain value) {
    report.leadRise=report.leadLevel=report.cueChange=0;
    if (!report.stemMix || voice.empty() || report.vocalIn<0.) return;
    const double at=report.vocalIn;
    report.leadLevel=leadRms(voice,at-.055,at+.055);
    report.cueChange=20.*std::log10((.0001+leadRms(output,at,at+.05))/
                                     (.0001+leadRms(output,at-.05,at)));
    for (int k=-500;k<=480;k+=5) {
        const double start=at+k*.001;
        if (start<0 || (start+.021)*rate>=output.size()) continue;
        if (leadRms(voice,start,start+.02)<.012) continue;
        report.leadRise=std::max(report.leadRise,value(start+.02)-value(start));
    }
}

template<class GainsAt>
void measureLeads(Overlap &report,const Audio &a,const Audio &b,const Audio &output,
                  LeadFade release,GainsAt gains) {
    measureLead(report,b,output,[&](double t){return gains(t)[1];});
    report.leadFall=report.exitLevel=report.exitFade=0.;
    const double off=report.leadSwap;
    if (!report.stemMix || off<0. || a.empty()) return;
    report.exitLevel=leadRms(a,off-.055,off+.055);
    report.exitFade=release.finish-release.start;
    for (double t=release.start-.02;t<=release.finish;t+=.005) {
        if (t<0. || (t+.021)*rate>=output.size() || leadRms(a,t,t+.02)<.012) continue;
        report.leadFall=std::max(report.leadFall,gains(t)[0]-gains(t+.02)[0]);
    }
}
} // namespace limusic::layers
