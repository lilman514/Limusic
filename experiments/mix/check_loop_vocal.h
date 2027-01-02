// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "dj_loop_vocal.h"

inline bool checkLoopVocal() {
    using namespace limusic;
    namespace loop=limusic::layers::loop;
    {
        Audio src(10*rate), deck(8*rate);
        Edge edge;
        edge.slices.resize(80);
        const auto tail=[&](int history,int beats) {
            return loop::vocalTail(deck,src,edge,rate,2*rate,history,3*rate,beats);
        };
        if (tail(0,32)!=3*rate) return false;
        for (int i=42;i<50;++i) edge.slices[i].energy=edge.slices[i].voice=.75;
        src[5*rate]={.04f,-.02f};
        src[6*rate]={.03f,.03f};
        if (tail(0,16)!=3*rate || tail(26*rate,32)!=3*rate || deck[4*rate].left!=0.) return false;
        if (tail(25*rate,32)!=4*rate || deck[4*rate].left!=.04f || deck[4*rate].right!=-.02f ||
            deck[5*rate].left!=0. || tail(0,32)<=4*rate || deck[5*rate].left!=.03f) return false;
    }
    using layers::reply::Track;
    Audio dry(6*rate,{.1f,.1f}), voice(6*rate);
    const auto track=[&](int first,int last,int length) {
        std::fill(voice.begin(),voice.end(),Stereo{});
        std::fill(voice.begin()+first*rate/100,voice.begin()+last*rate/100,Stereo{.06f,.06f});
        return Track(dry,voice,length);
    };
    const auto rest=track(150,250,300), held=track(150,300,300);
    const auto next=track(425,540,550), crossing=track(180,540,550);
    Overlap o;
    o.leadSwap=3.08; o.vocalIn=5.15;
    loop::recoverGates(held,next,.5,5.5,3.,o);
    if (o.leadSwap!=3.08 || o.vocalIn!=5.15 || o.phraseFlags) return false;
    loop::recoverGates(rest,crossing,.5,5.5,3.,o);
    if (o.leadSwap!=3.08 || o.vocalIn!=5.15 || o.phraseFlags) return false;
    loop::recoverGates(rest,next,.5,5.5,3.,o);
    if (o.leadSwap<2.75 || o.leadSwap>2.94 || o.vocalIn<4.1 || o.vocalIn>=4.25 ||
        o.phraseFlags!=3) return false;
    o.leadSwap=2.85; o.vocalIn=3.25; o.phraseFlags=1;
    loop::recoverGates(rest,next,.5,5.5,3.,o);
    return o.leadSwap==2.85 && o.vocalIn==3.25 && o.phraseFlags==1;
}
