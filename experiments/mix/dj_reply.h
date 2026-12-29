// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "dj_methods.h"
#include "dj_tempo.h"
#include <span>

namespace limusic::layers {
struct Reply {
    double from = 0, to = 0, source = 0, strength = 0;
    int wordplay = 0;
};

namespace reply {
constexpr int tick = rate/100;
constexpr double guard = .05;

struct Frame {
    double voice, dry, ratio;
};

struct Line {
    int start, stop;
    double level, presence, density;
    double onset() const { return start*.01; }
    double release() const { return stop*.01; }
    double duration() const { return (stop-start)*.01; }
    bool clear() const {
        return duration() >= .18 && level >= .016 && presence >= .15 && density >= .42;
    }
};

struct Track {
    std::vector<Frame> frames;
    std::vector<Line> lines;

    Track(const Audio &dry, const Audio &voice, int locked, std::span<const Stereo> tail={}) {
        const int count=tail.empty() ? locked : int(std::min(dry.size()+tail.size(),voice.size())/tick);
        frames.resize(count);
        std::vector<double> levels(count);
        for (int i=0; i<count; ++i) {
            double v=0, d=0;
            for (int k=i*tick; k<(i+1)*tick; ++k) {
                v += power(voice[k]);
                d += power(k<int(dry.size()) ? dry[k] : tail[k-dry.size()]);
            }
            levels[i] = std::sqrt(v/tick);
            frames[i] = {levels[i],std::sqrt(d/tick),0};
        }
        // A louder continuation must not move the threshold for earlier words.
        auto high = levels.begin()+locked*9/10;
        std::nth_element(levels.begin(),high,levels.begin()+locked);
        const double floor = std::max(.008,.14 * *high);
        for (auto &f : frames) f.ratio = f.voice/std::max(floor,.10*f.dry);

        // Close syllable gaps before looking for rests. Keep consonants
        // just outside the main activity mask inside each phrase.
        int start=-1, stop=0;
        for (int i=0; i<count; ++i) {
            int heard=0;
            for (int k=std::max(0,i-2); k<std::min(count,i+3); ++k)
                heard += frames[k].ratio >= 1.;
            if (heard<3) continue;
            if (start>=0 && i-stop>.24*100) {
                append(start,stop);
                start=-1;
            }
            if (start<0) start=i;
            stop=i+1;
        }
        if (start>=0) append(start,stop);
    }

    void append(int first, int last) {
        while (first>0 && frames[first-1].ratio>=.7) --first;
        while (last<int(frames.size()) && frames[last].ratio>=.7) ++last;
        double v=0, d=0, present=0;
        for (int i=first;i<last;++i) {
            const auto &f=frames[i];
            v+=f.voice*f.voice;
            d+=f.dry*f.dry;
            present += f.ratio>=1. && f.voice>=std::max(.010,.13*f.dry);
        }
        lines.push_back({first,last,std::sqrt(v/(last-first)),std::sqrt(v/(d+1.e-10)),
                         present/(last-first)});
    }

    bool quiet(double from, double to, double reference) const {
        const int first=int(std::floor(from*100+1.e-8)), last=int(std::ceil(to*100-1.e-8));
        if (first<0 || first>=last || last>int(frames.size())) return false;
        double power=0;
        for (int i=first;i<last;++i) {
            const auto &f=frames[i];
            if (f.ratio>=1. || f.voice>std::max(.008,.30*reference)) return false;
            power += f.voice*f.voice;
        }
        const double floor=std::max(.005,.17*reference);
        return power <= floor*floor*(last-first);
    }

    double backing(double from, double to) const {
        const int first=int(from*100), last=std::min(int(frames.size()),int(to*100));
        double power=0;
        for (int i=first;i<last;++i) power += frames[i].dry*frames[i].dry;
        return std::sqrt(power/std::max(1,last-first));
    }
};

// Move a complete phrase without moving its syllables. A tempo ramp
// must keep both ends aligned to within 10 ms over the whole answer.
inline double advance(const Blend &p, const Line &line, int shift, double beat) {
    if (!shift) return 0.;
    if (!p.tempoRamp) return std::round(shift*beat*rate)/rate;
    const double first=tempo::fraction(p,line.onset())*p.beats;
    const double last=tempo::fraction(p,line.release())*p.beats;
    if (first<shift) return -1.;
    const double delta=line.onset()-tempo::beatTime(p,first-shift);
    if (std::abs(line.release()-tempo::beatTime(p,last-shift)-delta) >
        std::min(.010,.010*line.duration())) return -1.;
    return std::round(delta*rate)/rate;
}
} // namespace reply

template<class WordMatch>
Reply findReply(const Audio &a, const Audio &b, const Audio &voiceA, const Audio &voiceB,
                const Blend &p, double begin, double end, double center, double beat,
                double off, double on, WordMatch words, std::span<const Stereo> tail={},
                ReplyEvidence *evidence=nullptr) {
    ReplyEvidence ignored;
    auto &check=evidence ? *evidence : ignored;
    check={"insufficient aligned audio"};
    // The vocal arrays may include lookahead beyond the retained decks.
    const int count=int(std::min({a.size(),b.size(),voiceA.size(),voiceB.size()})/reply::tick);
    if (count<100 || !(beat>=.2 && beat<=1. && begin>=0 && begin<end &&
        center>=begin && center<=end && off>begin && on>=off && on<count*.01)) return {};
    if (p.tempoRamp && !(p.duration>0 && p.leftSpan>0 && p.rightSpan>0 && p.beats>0)) return {};
    begin=std::max(.10,begin);
    end=std::min(end,count*.01-.10);
    if (p.duration>0) end=std::min(end,p.duration-.10);
    if (end-begin<beat || off-begin<beat) return {};

    // The final singer may enter after playback has resumed on the dry deck.
    // Use only paired, measured audio for that check. The insert still has
    // to fit entirely within the original aligned window.
    const reply::Track right(b,voiceB,count,tail);
    check.afterGate=std::max(0.,right.frames.size()*.01-on);
    check.status="insufficient post-gate audio";
    if (check.afterGate+1.e-8<.03+.18) return {};
    check.status="no incoming phrase within six beats";
    const auto entry=std::find_if(right.lines.begin(),right.lines.end(),
        [on](const auto &line){ return line.release()>on; });
    if (entry==right.lines.end() || entry->onset()>on+6*beat) return {};
    check.status="weak or incomplete incoming phrase";
    if (!entry->clear()) return {};
    check.status="incoming vocal crosses the cue";
    if (entry->onset()<on+.03 || !right.quiet(on-.03,on+.03,entry->level)) return {};
    check.status="no safe outgoing pause";
    const reply::Track left(a,voiceA,count);

    Reply best;
    double score=0;
    for (size_t i=1;i<left.lines.size();++i) {
        const auto &call=left.lines[i-1], &answer=left.lines[i];
        const double gap=answer.onset()-call.release();
        if (!call.clear() || !answer.clear() || answer.release()>off-.03 ||
            gap<std::max(.44,.9*beat) || gap>8*beat || call.release()>end ||
            answer.onset()<begin || !left.quiet(off-.03,off+.03,answer.level)) continue;

        ++check.gaps;
        check.status="no complete phrase fits";
        for (const auto &line:right.lines) {
            constexpr double pad=reply::guard;
            const double source=line.onset()-pad, finish=line.release()+pad;
            if (source<begin || finish>end || !line.clear() ||
                line.duration()<std::max(.26,.62*beat) || line.duration()>4.5*beat ||
                line.duration()+2*pad>gap || line.presence<.22 || line.density<.55 ||
                line.level<std::max(.021,.32*std::max(call.level,answer.level))) continue;
            if (source<on && finish>on) continue;
            if (!right.quiet(source-.03,line.onset(),line.level) ||
                !right.quiet(line.release(),finish+.03,line.level)) continue;

            for (int n : {0,2,4,8,12,16}) {
                const double shift=reply::advance(p,line,n,beat);
                if (shift<0 || (n && line.duration()+.5*beat>shift)) continue;
                const double from=source-shift, to=finish-shift;
                if (from<begin || from<call.release()+.03) break;
                if (to>answer.onset()-.03) continue;
                const double before=from+pad-call.release(), after=answer.onset()-to+pad;
                if (std::max(before,after)>2.5*beat ||
                    !left.quiet(from,to,std::min({line.level,call.level,answer.level}))) continue;
                const double ratio=line.level/std::max(.01,left.backing(from,to));
                if (ratio<.16) continue;

                const double clarity=unit((line.presence-.16)/.35);
                const double room=unit(std::min(before,after)/(.45*beat));
                const double timing=1.-unit(std::abs(before-after)/(2.*beat));
                const double near=1.-unit(std::abs(.5*(from+to)-center)/(8*beat));
                const double quality=.22*clarity+.20*unit(ratio/.45)+.16*line.density+
                    .14*room+.12*timing+.10*near+.06*unit(line.duration()/beat);
                const double strength=quality-(n ? .035+.002*n : 0.);
                if (strength<.55 || strength+.02<=score) continue;
                const int hint=std::clamp(int(words(call.release(),line.onset())),0,2);
                const double rank=strength+.01*hint;
                if (rank<=score) continue;
                best={from,to,source,strength,hint};
                score=rank;
            }
        }
    }
    if (best.strength) check.status="candidate";
    return best;
}
} // namespace limusic::layers
