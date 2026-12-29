// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "dj_trade.h"
#include "check_mashup.h"

inline bool checkTrade() {
    using namespace limusic;
    using namespace limusic::layers;
    PairFit pair;
    pair.similarity=.85;
    pair.harmony=.68;
    pair.rhythm=.75;
    Blend p;
    p.duration=p.leftSpan=p.rightSpan=12.;
    p.beats=24;
    p.bpm=120;
    p.houseGroove=true;
    Edge e;
    if (texture(pair,p,e,e)!=Texture::Melodic) return false;
    pair.harmony=.38;
    if (texture(pair,p,e,e)!=Texture::Groove) return false;
    p.dropAt=6.;
    if (texture(pair,p,e,e)!=Texture::Impact) return false;
    pair.phrase=.65;
    if (texture(pair,p,e,e)!=Texture::Vocal) return false;
    pair.phrase=.1;
    p.dropAt=0.;
    Audio dry(12*rate),kit=dry;
    Parts stems{dry,dry,dry};
    for (int i=0;i<int(dry.size());++i) {
        const float d=float(.09*std::sin(.2*i)), v=float(.13*std::sin(.036*i));
        kit[i]={d,d};
        dry[i]={v+d,v+d};
    }
    for (bool drums:{true,false}) {
        Stagger s{{Method::Exchange,"stem_exchange",20.}};
        s.span.start=.5;
        s.span.finish=10.5;
        s.swap={drums?8.:4.,drums?4.:8.,.9};
        const auto trade=[&](Texture t) {
            Trade m;
            m.plan({s},dry,dry,kit,kit,stems,stems,pair,p,t,6.,.5);
            return m;
        };
        if (drums && trade(Texture::Impact).quality>0) return false;
        if (!drums) {
            stems.voice=dry;
            if (trade(Texture::Vocal).quality>0) return false;
            stems.voice=Audio(dry.size());
        }
        auto m=trade(Texture::Groove);
        if (m.drums!=drums || m.from!=2. || m.back!=4. || m.quality<=0.) return false;
        Stagger longer=s;
        longer.method.beats=24;
        Trade tie;
        tie.plan({s,longer},dry,dry,kit,kit,stems,stems,pair,p,Texture::Groove,6.,.5);
        if (tie.stage.method.beats!=24) return false;
        for (double t:{3.,5.,9.}) {
            auto g=s.swap.curve(s.span,t,6.,.5,.15,.7,.3);
            auto original=g;
            m.apply(g,t,.15);
            if (original.left.lead!=g.left.lead || original.right.bass!=g.right.bass ||
                original.left.bass!=g.left.bass || original.right.lead!=g.right.lead) return false;
            const double red=drums?g.right.rhythm:g.right.tone, blue=drums?g.left.rhythm:g.left.tone;
            if ((red>blue)!=(t!=5.) || (t<6. && std::min(red,blue)<.23)) return false;
        }
        MixTrial rejected{};
        m.compare(rejected);
        if (!rejected.veto) return false;
        for (int i=2*rate;i<6*rate;i+=Trade::stride) {
            m.energy[i/Trade::stride]=i<4*rate ? Trade::Contribution{.01,.3} : Trade::Contribution{.25,.01};
            m.measure(i,1.,1.,1.);
        }
        MixTrial heard{};
        m.compare(heard);
        if (heard.veto || heard.score>=0.) return false;
    }
    return true;
}
