// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "dj_waveform.h"
#include "dj_variation.h"

namespace limusic::layers::roll {
enum Part { Drums, Bass, Music, Voice, Count };
using Frame=std::array<Stereo,Count>;
using Decks=std::array<Frame,2>;
constexpr int columns=DeckDiagram::count;

inline unsigned char percent(double value) {
    return static_cast<unsigned char>(std::lround(100.*unit(value)));
}

// The independent faders precede deck balancing and the master limiter.
// Sample several times per column so brief mutes and returns survive.
template<class Curve>
void automation(Overlap &o,int size,Curve curve,int omit=-1) {
    o.stemRoll.assign(Count,StemLane{});
    if (omit>=0) o.stemRoll[omit].available=false;
    constexpr int samples=12;
    for (int j=0;j<columns;++j) {
        std::array<double,Count> out{},in{};
        for (int k=0;k<samples;++k) {
            const auto g=curve((j+(k+.5)/samples)*size/(columns*rate));
            const auto add=[](auto &bucket,const Gains &v) {
                bucket[Drums]+=v.rhythm*v.rhythm;
                bucket[Bass]+=v.bass*v.bass;
                bucket[Music]+=v.tone*v.tone;
                bucket[Voice]+=v.lead*v.lead;
            };
            add(out,g.left);
            add(in,g.right);
        }
        for (int n=0;n<Count;++n) {
            auto &lane=o.stemRoll[n];
            lane.outGain[j]=percent(std::sqrt(out[n]/samples));
            lane.inGain[j]=percent(std::sqrt(in[n]/samples));
        }
    }
}

// Normalize the two recordings together per instrument. Keep inactive
// source material visible without promoting separation noise to full scale.
template<class Read>
void activity(Overlap &o,int size,Read read) {
    if (o.stemRoll.size()!=Count) return;
    std::array<std::array<double,columns>,Count> old{},next{};
    std::array<double,Count> peak{};
    peak.fill(.018*.018);
    for (int j=0;j<columns;++j) {
        const int from=j*size/columns, to=(j+1)*size/columns;
        int count=0;
        for (int i=from;i<to;i+=8) {
            const auto pair=read(i);
            for (int n=0;n<Count;++n) {
                old[n][j]+=power(pair[0][n]);
                next[n][j]+=power(pair[1][n]);
            }
            ++count;
        }
        if (!count) continue;
        for (int n=0;n<Count;++n) {
            old[n][j]/=count;
            next[n][j]/=count;
            peak[n]=std::max({peak[n],old[n][j],next[n][j]});
        }
    }
    for (int n=0;n<Count;++n) {
        auto &lane=o.stemRoll[n];
        for (int j=0;j<columns;++j) {
            lane.outLevel[j]=percent(std::sqrt(old[n][j]/peak[n]));
            lane.inLevel[j]=percent(std::sqrt(next[n][j]/peak[n]));
        }
    }
}

// Advance the same crossover as the renderer even between meter samples.
struct Source {
    waveform::Source signal;
    int cursor=0;
    Frame read(int i) {
        Stereo kit{};
        while (cursor<=i) kit=signal.sample(cursor++,true);
        const auto d=signal.kit[i], x=signal.dry[i];
        const auto v=signal.parts.voice[i], b=signal.parts.bass[i];
        const Stereo low{float(b.left+signal.l.drumBass+signal.l.bass),
                         float(b.right+signal.r.drumBass+signal.r.bass)};
        const Stereo music{float(x.left-v.left-b.left-d.left-signal.l.bass),
                           float(x.right-v.right-b.right-d.right-signal.r.bass)};
        return {kit,low,music,v};
    }
};

inline int missingPart(const Variation &insert) {
    if (insert.insert.empty()) return -1;
    return insert.vocal ? Voice : insert.drums ? Drums : Music;
}
} // namespace limusic::layers::roll
