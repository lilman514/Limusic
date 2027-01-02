// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "dj_outro.h"
#include "dj_reply.h"

namespace limusic::layers::loop {
// Keep the full instrumental history. Extend a long loop's analysis only
// when the dry signal suggests a sung response beyond the post-roll.
inline int vocalTail(Audio &deck,const Audio &src,const Edge &edge,int original,int old,
                     int history,int tail,int beats) {
    if (beats<=16 || tail!=3*rate || old<0 || original<0 || history<0 || edge.slices.empty()) return tail;
    const int available=std::min({int(src.size())-old,int(deck.size())-original,
                                  30*rate-history-original,13*rate/2});
    if (available<=tail) return tail;
    const double origin=double(old)/rate;
    const double end=outro::lastLead(edge,origin+2.75,origin+double(available)/rate,1.);
    if (end<=origin+3.) return tail;
    const int length=std::min(available,int(std::ceil((end-origin+.25)*rate)));
    std::copy(src.begin()+old+tail,src.begin()+old+length,deck.begin()+original+tail);
    return length;
}

// The separator sees zeros after the last decoded frame. An apparent
// breath there is valid only if the rest already spans real samples.
inline void recoverGates(const reply::Track &leaving,const reply::Track &singer,double beat,
                         double finish,double available,Overlap &o) {
    const double latest=finish-2.*beat;
    if (o.leadSwap+.06<=available && o.vocalIn<=latest) return;
    const double end=std::min(available,leaving.frames.size()*.01);
    double off=o.leadSwap, on=o.vocalIn;
    int flags=o.phraseFlags;
    if (off+.06>available || off>latest) {
        const double cue=std::min(end-.085,latest-.05);
        if (cue<.2 || cue<off-beat || leaving.lines.empty()) return;
        const auto &line=leaving.lines.back();
        if (!line.clear() || line.release()>cue-.08 ||
            !leaving.quiet(cue-.08,std::min(end,off+.06),line.level)) return;
        off=cue;
        flags|=1;
    }
    if (on>latest) {
        // Open only before a measured onset, never partway through a line.
        for (const auto &line:singer.lines) {
            if (!line.clear()) continue;
            const double cue=line.onset()-.065;
            if (cue<off+.04 || cue<on-4.*beat || cue>latest) continue;
            if (!singer.quiet(cue-.08,line.onset(),line.level)) continue;
            on=cue;
            flags|=2;
            break;
        }
    }
    if (off>on || on>latest) return;
    o.leadSwap=off;
    o.vocalIn=on;
    o.phraseFlags=flags;
}
} // namespace limusic::layers::loop
