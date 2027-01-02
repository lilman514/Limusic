// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "dj_percussion.h"
#include "dj_judge.h"
#include "dj_exchange.h"
#include "dj_drums.h"
#include "dj_house.h"
#include "dj_variation.h"
#include "dj_balance.h"
#include "dj_remix.h"
#include "dj_melody_swap.h"
#include "dj_mashup.h"
#include "dj_trade.h"
#include "dj_waveform.h"
#include "dj_structure.h"
#include "dj_stem_roll.h"

namespace limusic::layers {
// Retain high percussion when the new bed thins beneath a held vocal.
// Neither this layer nor the gain correction may reintroduce the outgoing sub.
inline double rhythmCarry(const Audio &a, const Audio &b, double center, double release, double beat) {
    const int first = int(std::round(center*rate));
    const int last = std::min(int(a.size()), int(std::round(release*rate)));
    if (last-first < 2*beat*rate || first < 0) return 0.;
    double left = 0., right = 0.;
    for (int i=first; i<last; i+=8) {
        left += a[i].left*a[i].left + a[i].right*a[i].right;
        right += b[i].left*b[i].left + b[i].right*b[i].right;
    }
    if (left < .0004*(last-first)) return 0.;
    return ease(1.-std::sqrt(right/left)/.65);
}

// A long exposed instrumental can sound like the singer has been muted.
// Keep the outgoing groove until a supported beat close to the vocal exchange.
inline double vocalExchange(const Audio &a, const Audio &b, const Parts &first, const Parts &second,
                             const Overlap &report, double center, double beat, double duration) {
    const double stop = report.leadSwap;
    const double latest = std::min({report.latestExchange, stop, duration - beat - .10});
    if (!(report.phraseFlags & 1) || latest < center + beat || stop-center < 2.5*beat)
        return center;

    const auto level = [](const Audio &track, const Audio *omit, double from, double to) {
        const int begin = std::max(0, int(std::round(from*rate)));
        const int end = std::min(int(track.size()), int(std::round(to*rate)));
        double power = 0.;
        int count = 0;
        for (int i = begin; i < end; i+=8) {
            const auto sample = track[i];
            const auto sub = omit ? (*omit)[i] : Stereo{};
            const double l = sample.left-sub.left, r = sample.right-sub.right;
            power += l*l + r*r;
            ++count;
        }
        return std::sqrt(power / (2*std::max(1, count)));
    };
    if (level(first.voice, nullptr, center, stop) < .018 ||
        level(second.voice, nullptr, center, stop) < .018) return center;
    const double base = level(a, &first.voice, center-beat, center);
    const double bass = level(first.bass, nullptr, center-beat, center);
    const double drums = level(first.drums, nullptr, center-beat, center);
    double choice = center;
    for (int i=1; center+i*beat <= latest; ++i) {
        const double t = center+i*beat;
        const double body = level(a, &first.voice, t-beat, t);
        const double pulse = level(first.drums, nullptr, t-beat, t);
        // Do not wait through a breakdown or a fading tail for a later beat.
        if (body < std::max(.025,.48*base) || (drums > .04 && pulse < .24*drums)) break;
        const double take = level(b, &second.voice, t, t+beat);
        if (take < std::max(.035,.54*body)) continue;
        if (bass > .04 && level(second.bass, nullptr, t, t+beat) < .38*bass) continue;
        if (level(b, &second.voice, t, t+.5*beat) < .32*body) continue;
        choice = t;
    }
    return choice;
}

template<class Friction, class Fit>
void mix(Audio &left, Audio &right, Parts &first, Parts &second, bool ai,
         const Edge &a, const Edge &b, const Blend &p,
         int prefix, int cue, double common, Friction friction, Overlap &report, Fit fit) {
    const double beat = 60. / p.bpm;
    const double planned = p.swap ? p.bassSwap : p.duration * p.center;
    const double lock = double(prefix) / rate;
    const double guard = .1, bedEnd = p.duration - guard;
    const double explore=report.fineTune ? std::fmod(.618033988749895*report.refinementRound,1.) : .5;
    std::vector<float> leadA, leadB;
    double center = ai && p.swap && !p.dropAt
        ? vocalExchange(left, right, first, second, report, planned, beat, p.duration) : planned;
    if (p.houseGroove && center > planned) {
        const double x = p.start+lock+(planned-lock)*(p.leftSpan-lock)/(p.duration-lock);
        const double y = double(cue)/rate+center*p.rightSpan/p.duration;
        if (house::impact(b,y,house::reference(a,x)) < .68) center = planned;
    }
    const bool delayed = center > planned;
    const double baseGate = delayed ? std::max(guard, center-beat) : guard;
    report.audibleAt = baseGate;
    report.exchange = center;
    const double end = double(left.size())/rate - guard;
    const Audio kitA = ai ? std::move(first.drums) : separate(left,beat,leadA);
    const Audio kitB = ai ? std::move(second.drums) : separate(right,beat,leadB);
    const double leadSwap = ai ? report.leadSwap : exchangeLead(leadA,leadB,beat,center,std::max(baseGate,lock),end);
    const double vocalIn = ai ? report.vocalIn : leadSwap;
    auto lead = incomingLead(second.voice,vocalIn,leadSwap,beat,baseGate,end,ai,report.phraseFlags & 2);
    const double half = ai && !(report.phraseFlags & 1) ? .0525 : .012;
    const LeadFade splice{leadSwap-half,leadSwap+half};
    const auto exit = ai ? outgoingLead(first.voice,second.voice,splice,lead,vocalIn,beat,baseGate,end) : splice;
    const double carry = ai ? rhythmCarry(kitA, kitB, center, leadSwap, beat) : 0.;
    auto actual = p;
    if (report.selected) actual.cue += double(report.entryOffsets.at(report.selected-1))/rate;
    if (p.swap) actual.bassSwap = center;
    auto pair = inspectPair(left,right,kitA,kitB,first,second,leadA,leadB,a,b,p,center,
                                  beat,lock,cue,common,ai,report,drums::similarity(a,b,actual),friction);
    // With no model, a measured foreground handoff can still have a
    // different clock from bass and percussion. Do not expose both leads.
    pair.splitLead=!ai && leadSwap>=0 && !pair.pickup && pair.similarity>=.85 &&
                   std::abs(leadSwap-center)<=1.5*beat && std::abs(leadSwap-center)>.10*beat;
    const bool melodyReady = report.deepMix && ai && p.beats>=8 && lead.start>=leadSwap-.05 &&
        MelodySwap::clean(left,first.voice,leadSwap,report.phraseFlags & 1) &&
        MelodySwap::clean(right,second.voice,vocalIn,report.phraseFlags & 2);
    const double room = 2.*std::min(center-std::max(baseGate,lock),bedEnd-center)/beat;
    Audio drumsA(left.size()), drumsB(left.size()), output(left.size()), best(left.size());
    structure::Faders faders;
    int compact = -1;
    const auto alternatives=backingOptions(staggered(left,right,kitA,kitB,first,second,a,b,pair,p,
                                      std::max(guard,lock),bedEnd,center,beat,lock,cue,report,friction,common));
    constexpr int standard = int(std::size(treatments));
    const auto phrases=phraseStages(alternatives,left,right,kitA,kitB,first,second,a,b,pair,p,
                                     std::max(guard,lock),bedEnd,center,beat,lock,cue,report,friction);
    Mashup mash;
    if (ai && report.deepMix)
        mash.plan(phrases,left,right,kitA,kitB,first,second,p,center,beat,leadSwap,vocalIn,
                  std::min(1250,report.budgetMs-report.stemMs-800),friction);
    const int solo=standard+int(alternatives.size());
    const auto shape=texture(pair,p,a,b);
    Trade trade;
    trade.plan(phrases,left,right,kitA,kitB,first,second,pair,p,shape,center,beat);
    Interlude interlude;
    interlude.plan(left,right,kitA,kitB,first,second,pair,p,center,beat,lock,report,fit);
    const int turn=solo+!mash.isolated.empty(), intro=turn+(trade.quality>0), count=intro+(interlude.beats>0);
    const Stagger *winningStage=nullptr;
    Treatment winning = treatments[0], base = winning;
    int parent = -1;
    Audio unchanged;
    std::array<Audio,9> exchanges;
    for (int pass=0; pass<count+3; ++pass) {
        const bool variant = pass>=count;
        if (pass==count) {
            if (!ai || pair.aligned>=.9999 || report.winner<0 ||
                winning.arrangement!=Arrangement::Standard) break;
            parent = report.winner;
            base = winning;
        }
        const bool borrowed = !variant && pass==intro;
        const bool returning = pass==turn && pass<intro;
        const bool hybrid = pass==solo && pass<turn;
        const Stagger *stage = variant ? winningStage : pass<standard ? nullptr :
                               borrowed ? &interlude.stage : hybrid ? &mash.stage :
                               returning ? &trade.stage : &alternatives[pass-standard];
        const auto method = variant ? base : stage ? stage->method : treatments[pass];
        const bool basicExchange = !variant && method.method==Method::Exchange &&
                                   method.arrangement==Arrangement::Standard;
        if (compact<0 && method.sustained()) compact=report.winner;
        if (method.melody() && !melodyReady) continue;
        if (!stage && !pair.allows(method,room)) continue;
        if (!stage && method.beats>16 && method.beats!=p.beats && method.beats!=24) continue;
        const double gate = method.sustained() ? guard : baseGate;
        const double begin = std::max(gate, lock);
        Sustain sustain;
        if (stage) {
            if (compact<0) continue;
            sustain=stage->span;
        } else if (method.sustained()) {
            if (!variant && method.beats == 4 && report.winner != compact) continue;
            if (compact < 0 || !sustain.plan(method,pair,a,b,p,begin,bedEnd,center,
                                            beat,lock,cue,report.phraseFlags,friction)) continue;
        }
        Exchange exchange;
        Remix remix;
        remix.kind=method.arrangement;
        if (stage) {
            exchange=stage->swap;
            if (pass<solo && !exchange.carryBacking && std::any_of(report.trials.begin(),report.trials.end(),[&](const MixTrial &t) {
                return t.beats==method.beats && std::string_view(t.method)==method.name &&
                    std::abs(t.drumsAt-exchange.drums)<.001 && std::abs(t.musicAt-exchange.music)<.001;
            })) continue;
        } else if (method.melody()) {
            if (!MelodySwap::plan(exchange,remix,left,right,first,second,kitA,kitB,sustain,p,pair,
                                  center,beat,leadSwap,vocalIn,friction)) continue;
        } else if (method.method==Method::Exchange &&
                   !exchange.plan(left,right,kitA,kitB,first,second,sustain,pair,p,center,beat)) continue;
        if (hybrid) {
            remix.from=mash.from;
            remix.to=mash.to;
            remix.outgoing=mash.outgoing;
            remix.quality=mash.quality;
        } else if (remix.kind==Arrangement::Vocal &&
            !remix.vocal(left,right,first,second,kitA,sustain,exchange.music,leadSwap,vocalIn,beat,friction) &&
            !remix.carry(left,right,first,second,kitB,sustain,p,center,exchange.music,
                         leadSwap,vocalIn,beat,friction))
            continue;
        if (remix.kind==Arrangement::Percussion &&
            !remix.relay(kitA,kitB,p,sustain,exchange,center,beat) &&
            !remix.upcoming(left,right,first,second,kitB,sustain,exchange,p,center,beat,pair,fit)) continue;
        const bool isolate = pair.needsVoice(method);
        Variation extra;
        if (variant) {
            if (pass==count && !(method.separated() || isolate)) continue;
            if (!extra.prepare(pass-count,left,right,kitB,first,second,p,std::max(guard,lock),
                               bedEnd,center,beat,leadSwap,vocalIn,lock,cue,report,pair,fit)) continue;
        }
        const auto curve = [&](double t) -> Envelope {
            if (t <= gate) return {{1,1,1,1}, {0,0,0,0}, 0};
            if (t >= end) return {{0,0,0,0}, {1,1,1,1}, 0};
            const double vocalA = exit.fall(t);
            const double vocalB = lead.gain(t);
            if (borrowed) return interlude.curve(t,center,beat,common,vocalA,vocalB);
            if (method.melody())
                return MelodySwap::curve(exchange,sustain,t,center,beat,common,vocalA,vocalB);
            if (method.method==Method::Exchange) {
                auto g=exchange.curve(sustain,t,center,beat,common,vocalA,vocalB,basicExchange);
                if (hybrid) mash.apply(g,t,beat);
                else if (returning) trade.apply(g,t,common);
                else remix.apply(g,t,beat,common);
                return g;
            }
            if ((method.method==Method::Bridge && method.beats>16) ||
                (pair.splitLead && method.method==Method::Carry && !method.sustained()))
                return layeredHandoff(t,center,beat,common,method.sustained() ? sustain.start : std::max(gate,center-3*beat),
                                       method.sustained() ? sustain.finish : std::min(bedEnd,center+3*beat),
                                       vocalA,vocalB,leadSwap>=0,pair.clash);
            if (method.sustained())
                return sustain.curve(t,center,beat,common,pair.similarity,vocalA,vocalB,
                                     leadSwap >= 0,method.method == Method::Carry);
            if (!method.separated()) {
                // Try a gentler or tighter backing change inside the verified
                // window. Keep both the bass hit and isolated vocals anchored.
                if (!ai && pair.pickup && method.method==Method::Trade)
                    return pickupTrade(t,center,beat,gate,common);
                const double width=report.fineTune ? .8+.2*explore : 1.;
                auto g = masterCurve(method,t,center,beat*width,common);
                if (isolate) {
                    g.left.lead = vocalA;
                    g.right.lead = vocalB;
                }
                return g;
            }
            const double in = ease((t-begin)/std::max(.05, std::min(1.35*beat, center-begin)));
            const double out = ease((bedEnd-t)/std::max(.05, std::min(1.6*beat, bedEnd-center)));
            const double pickup = delayed ? in : ease((t-guard)/std::min(beat*1.6, std::max(.1, lock)));
            const double pulse = ai ? ease(1.+(t-center+.002)/(.32*beat)) : ease(1. + (t-center+.002)/.010);
            const double cut = ease(1. + (t-center+.002)/.024);
            const double amount = out*std::max(in, .65*pickup);
            const double held = carry*ease((leadSwap-t)/beat)*ease((end-t)/beat);
            const auto norm = [common](double u, double v) {
                return 1./std::sqrt(std::max(1., u*u + v*v + 2*common*u*v));
            };
            const double bassA = std::cos(cut*std::numbers::pi/2), bassB = std::sin(cut*std::numbers::pi/2);
            const double low = norm(bassA, bassB);
            const double voice = norm(vocalA,vocalB);
            // Clear the backing under the lead over one beat. The voice
            // keeps its own phrase boundary even when the kick moves.
            const double backing = ease(.5+(t-center)/beat);
            const double a = std::cos(backing*std::numbers::pi/2);
            const double b = std::sin(backing*std::numbers::pi/2);
            const double bed = norm(a,b);
            const double highA = std::lerp(1.,.72*held,pulse);
            const double highB = std::lerp(.34*in,1.,pulse);
            const double kit = norm(highA,highB);
            return {{highA*kit,a*bed,bassA*low,leadSwap < 0 ? a*bed : vocalA*voice},
                    {highB*kit,b*bed,bassB*low,leadSwap < 0 ? b*bed : vocalB*voice},
                    amount*ease(1.-std::abs(t-center)/std::max(beat,leadSwap-center+beat))};
        };
        double timingGain=0.;
        if (ai && method.method==Method::Exchange && !method.melody() &&
            report.retime.matches(exchange.drums,exchange.music)) {
            auto &swap=borrowed ? interlude.stage.swap : exchange;
            timingGain=waveform::adjust(report,swap,sustain,center,beat,
                {left,kitA,first,nullptr},{right,kitB,second,borrowed ? &interlude : nullptr},curve);
            exchange=swap;
        }
        Channel al, ar, bl, br;
        DoubleHitMeter hits(method,ai,int(left.size()));
        for (auto channel : {&al,&ar,&bl,&br}) channel->highPassBacking = method.sustained();
        Shelf xl, xr, yl, yr;
        const bool sweep = method.method == Method::Sweep;
        // A 20 ms level meter cannot resolve a 10 ms attack.
        constexpr int spliceStep = rate / 1000;
        Envelope next = curve(0.);
        for (int base = 0; base < int(left.size()); base += spliceStep) {
            const auto last = next;
            next = curve(double(base+spliceStep)/rate);
            for (int i = base; i < std::min(base+spliceStep, int(left.size())); ++i) {
                const double t = double(i-base)/spliceStep;
                const auto ga = interpolate(last.left, next.left, t), gb = interpolate(last.right, next.right, t);
                if (!method.separated()) {
                    // A protected vocal bypasses every EQ and backing fade.
                    const auto v = isolate ? first.voice[i] : Stereo{};
                    const auto w = isolate ? second.voice[i] : Stereo{};
                    drumsA[i] = {float(xl.apply(double(left[i].left)-v.left,ga,sweep)+ga.lead*v.left),
                                 float(xr.apply(double(left[i].right)-v.right,ga,sweep)+ga.lead*v.right)};
                    drumsB[i] = {float(yl.apply(double(right[i].left)-w.left,gb,sweep)+gb.lead*w.left),
                                 float(yr.apply(double(right[i].right)-w.right,gb,sweep)+gb.lead*w.right)};
                    continue;
                }
                if (ai) {
                    const auto &v = first.voice[i], &w = second.voice[i];
                    const auto &x = first.bass[i], &y = second.bass[i];
                    drumsA[i] = {float(al.stems(left[i].left, kitA[i].left, v.left, x.left, ga)),
                                 float(ar.stems(left[i].right, kitA[i].right, v.right, x.right, ga))};
                    drumsB[i] = {float(bl.stems(right[i].left, kitB[i].left, w.left, y.left, gb)),
                                 float(br.stems(right[i].right, kitB[i].right, w.right, y.right, gb))};
                    if (hits.samples(i)) hits.capture(i,kitA[i],kitB[i],ga.rhythm,gb.rhythm,al,ar,bl,br);
                    if (borrowed)
                        interlude.replace(i,drumsB[i],kitB[i],bl.drumBass,br.drumBass,gb.rhythm);
                    if (returning && !(i%Trade::stride))
                        trade.energy[i/Trade::stride]={trade.part(left[i],kitA[i],v,x,ga,al,ar),
                                                      trade.part(right[i],kitB[i],w,y,gb,bl,br)};
                    if (hybrid) {
                        if (mash.outgoing) mash.replace(i,drumsA[i],v,ga.lead);
                        else mash.replace(i,drumsB[i],w,gb.lead);
                    }
                    continue;
                }
                const double l1 = al.mix(left[i].left, kitA[i].left, leadA[i], ga);
                const double r1 = ar.mix(left[i].right, kitA[i].right, leadA[i], ga);
                const double l2 = bl.mix(right[i].left, kitB[i].left, leadB[i], gb);
                const double r2 = br.mix(right[i].right, kitB[i].right, leadB[i], gb);
                drumsA[i] = {float(l1), float(r1)};
                drumsB[i] = {float(l2), float(r2)};
            }
        }
        if (!remix.pickup.insert.empty() && !remix.pickup.apply(drumsA,drumsB,friction)) continue;
        if (variant && !extra.apply(drumsA,drumsB,friction)) {
            if (extra.vocal) report.replyEvidence.status="incompatible level or harmony";
            continue;
        }
        double excess = 0;
        Meter meter;
        DeckDiagram diagram;
        const double columns = double(DeckDiagram::count)/left.size();
        Together together;
        constexpr int step = rate / 50;
        const double focus = report.fineTune && method.separated() ? .76+.56*explore : 1.;
        std::vector<Balance> gains(1);
        const bool fullKit=method.method==Method::Bridge && method.beats>16;
        for (int i = step; i < int(left.size())+step; i += step) {
            const double t=double(i)/rate;
            const double support=fullKit ? 1.-.48*ease(1.-std::abs(t-center)/(.55*beat)) : 1.;
            const auto g=curve(t);
            const double presence=basicExchange ? exchangeSupport(g) : 1.;
            gains.push_back(balance(left, right, drumsA, drumsB, i, beat, common, center,
                                    g.overlap, method.sustained(),focus*support*presence));
        }
        if (ai && (method.separated() || isolate)) {
            smoothLeadBalance(gains,exit.start,exit.finish,&Balance::a);
            smoothLeadBalance(gains,lead.start,lead.finish,&Balance::b);
        }
        const double trim = common > .96 ? 1. : beatTrim(drumsA,drumsB,gains,step,center,beat);
        const double release = std::max(.01, std::min(3*beat, bedEnd-center-beat));
        const double attack = ai && method.method!=Method::Cut
            ? std::clamp(std::min(.45*beat,center-gate-.002),.010,.20) : .010;
        const auto correction = [&](double offset) {
            const double hold = ease(1.+(offset+.002)/attack) * ease(1.-(offset-beat)/release);
            return std::lerp(1.,trim,hold);
        };
        if (stage && basicExchange)
            reserveHeadroom(gains,drumsA,drumsB,sustain.start,sustain.finish,[&](double t){return correction(t-center);});
        next = curve(0.);
        for (int base = 0; base < int(left.size()); base += step) {
            const auto last = next;
            next = curve(double(base+step)/rate);
            const auto prev = gains[base/step], current = gains[base/step+1];
            for (int i = base; i < std::min(base+step, int(left.size())); ++i) {
                const double t = double(i-base)/step;
                const double offset = double(i)/rate-center;
                const double match = correction(offset);
                const double ag = match*std::lerp(prev.a, current.a, t), bg = match*std::lerp(prev.b, current.b, t);
                const double l1 = ag*drumsA[i].left, r1 = ag*drumsA[i].right;
                const double l2 = bg*drumsB[i].left, r2 = bg*drumsB[i].right;
                const double l = l1+l2, r = r1+r2;
                const double peak = std::max(std::abs(l), std::abs(r));
                const double knee = 1. - .16*std::lerp(last.overlap, next.overlap, t);
                const double gain = peak > knee ? (knee + (1.-knee)*std::tanh((peak-knee)/std::max(1.e-10,1.-knee)))/peak : 1.;
                const double a2 = (l1*l1+r1*r1)*gain*gain, b2 = (l2*l2+r2*r2)*gain*gain;
                meter.record(diagram,columns,i,a2,b2);
                if (hits.samples(i)) hits.measure(i,ag*gain,bg*gain,.5*(a2+b2));
                remix.measure(i,a2,b2);
                if (returning) trade.measure(i,ag*gain,bg*gain,.5*(a2+b2));
                if (hybrid) mash.measure(i,(mash.outgoing ? ag : bg)*gain);
                if (!meter.frames) {
                    const double from = double(i+1)/rate-.10;
                    const double stop = from+.10;
                    if (from >= (variant ? std::min(begin,extra.part.from) : begin)-.00001 && stop <= bedEnd+.00001)
                        together.add((from+.05-center)/beat, meter.run > 0);
                }
                if (peak > 1.) excess += (peak-1.)*(peak-1.);
                output[i] = {float(l*gain), float(r*gain)};
            }
        }
        auto trial = judge(method,pair,left,right,output,center,beat,excess,sustain.start,sustain.finish);
        if (returning) {
            trial.tradePart=trade.drums ? "drums" : "music";
            trial.tradeFrom=trade.from;
            trial.tradeTo=trade.back;
        }
        trial.hybrid=hybrid;
        trial.vocalShift=hybrid ? mash.shift : 0;
        trial.melodyOutgoing = method.melody() && remix.outgoing;
        trial.timingGain=timingGain;
        trial.drumsAt=exchange.drums;
        trial.musicAt=exchange.music;
        trial.total = meter.total*.1;
        trial.longest = meter.longest*.1;
        trial.shared = together.run(beat);
        trial.locked = together.total*.1;
        trial.lockedRun = together.longest*.1;
        // Compare audible parts only when the backing is isolated.
        if (ai || method.sustained())
            trial.score = std::round((trial.score-audibleCredit(trial,beat))*1000.)/1000.;
        if (method.sustained()) {
            if (!sustain.compatible(drumsA,drumsB,beat,friction)) trial.veto = "harmony";
            const auto &shortMix = report.trials[compact];
            if (basicExchange && !trial.veto) trial.veto=exchangeCheck(trial,shortMix,beat,together.through*.1);
            if (method.method==Method::Bridge && !trial.veto)
                trial.veto=bridgeCheck(trial,shortMix,kitA,kitB,center,beat,together.through*.1,sustain.compatibility);
            if (borrowed) interlude.compare(trial,beat);
            else if (returning) trade.compare(trial);
            else if (hybrid) mash.compare(trial,remix);
            else if (method.melody())
                MelodySwap::compare(trial,remix,remix.outgoing ? right : left,output,best,beat);
            else if (method.method==Method::Exchange && !variant && !stage)
                remix.compare(trial,shortMix,output,exchanges.at(int(method.beats)/4));
            if (report.avoidStemExchange && std::string_view(method.name)=="stem_exchange") trial.veto="listener rating";
            if (!trial.veto) trial.score+=hits.penalty(p,center,beat,sustain.start,sustain.finish);
            double credit = sustain.preference(trial,shortMix,beat,together.through*.1,exchange.affinity);
            if (method.method==Method::Bridge && credit>=0)
                credit=std::max(0.,credit-.35); // Require a clear advantage over the compact mix.
            if (credit>=0 && method.method==Method::Exchange)
                credit += exchange.affinity*(.32*unit(trial.shared/8.) + .48*unit(trial.lockedRun/(6*beat)));
            if (report.deepMix && ai && credit>=0 && method.method==Method::Exchange)
                credit += stagedCredit(trial,exchange,beat,together.through*.1) +
                    preference(shape,trial,pair,beat,hybrid,returning,returning ? trade.drums :
                               borrowed || method.arrangement==Arrangement::Percussion);
            trial.score = credit < 0 ? std::max(trial.score,shortMix.score+2.) :
                std::round((trial.score-credit)*1000.)/1000.;
            if (method.method==Method::Bridge && !trial.veto && trial.score+.15>=shortMix.score)
                trial.veto="no clear advantage";
        }
        if (variant) extra.compare(trial,report.trials[parent],output,unchanged.empty()?best:unchanged);
        report.trials.push_back(trial);
        if (trial.veto || (report.winner >= 0 && trial.score >= report.trials[report.winner].score)) continue;
        winningStage=stage;
        winning = method;
        report.winner = int(report.trials.size())-1;
        report.diagram = diagram;
        report.drumsAt = exchange.drums;
        report.musicAt = exchange.music;
        report.stemAffinity = exchange.affinity;
        remix.publish(report);
        report.vocalSource=hybrid ? mash.source : -1.;
        report.stemMix = method.separated() || isolate;
        report.total = meter.total*.1;
        report.longest = meter.longest*.1;
        report.leadSwap = report.stemMix ? leadSwap : -1.;
        report.audibleAt = method.sustained() ? sustain.start : method.separated() ? gate : center-std::max(.022,method.beats*beat*.5);
        if (variant) {
            extra.publish(report,method.name);
            report.stemMix = true;
            if (unchanged.empty() && pass<count+2) unchanged=best;
        }
        if (ai && report.measureTiming) measureLeads(report,first.voice,second.voice,output,exit,[&](double t) {
            const auto g=curve(t);
            const double match=correction(t-center);
            return leadLevels(gains,t*rate/step,g.left.lead*match,g.right.lead*match);
        });
        if (ai && report.stemMix) faders.capture(int(left.size()),curve);
        if (ai && method.method==Method::Exchange)
            roll::automation(report,int(left.size()),curve,roll::missingPart(variant ? extra : remix.pickup));
        else report.stemRoll.clear();
        best.swap(output);
    }
    if (ai && report.stemMix && report.winner>=0)
        structure::assess(report,actual,a,b,left,right,first.voice,second.voice,kitA,{},0,kitB,
                          center,beat,cue,&faders,report.trials[report.winner].hybrid ? &mash.isolated : nullptr,
                          mash.firstFrame);
    if (!report.stemRoll.empty()) {
        const auto &pick=report.trials[report.winner];
        roll::Source old{{left,kitA,first,nullptr}}, next{{right,kitB,second,pick.interludeBeats ? &interlude : nullptr}};
        roll::activity(report,int(left.size()),[&](int i) {
            roll::Decks parts{old.read(i),next.read(i)};
            auto &voice=parts[mash.outgoing ? 0 : 1][roll::Voice];
            if (pick.hybrid) mash.replace(i,voice,voice,1.);
            return parts;
        });
    }
    left.swap(best);
}
} // namespace limusic::layers
