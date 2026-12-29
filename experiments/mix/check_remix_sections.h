// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "check_trade.h"
#include "check_interlude.h"
#include "check_loop.h"
#include "check_waveform.h"
#include "check_phrase.h"
#include <QJsonObject>
#include <QJsonArray>

inline bool checkStemRoll(const QJsonObject &diagram) {
    const auto roll=diagram["stemRoll"].toObject();
    for (const auto *name:{"drums","bass","music","voice"}) {
        const auto row=roll[QLatin1String(name)].toObject();
        for (const auto *key:{"outLevel","inLevel","outGain","inGain"}) {
            const auto bins=row[QLatin1String(key)].toArray();
            if (bins.size()!=72) return false;
            for (const auto &value:bins) if (value.toInt(-1)<0 || value.toInt()>100) return false;
        }
    }
    // The brief incoming line at 2.35–3.15 s gives way to the current singer.
    const auto voice=roll["voice"].toObject(), bass=roll["bass"].toObject();
    return voice["inGain"].toArray()[19].toInt()>90 && voice["inGain"].toArray()[31].toInt()<5 &&
           voice["inLevel"].toArray()[19].toInt()>85 && voice["inLevel"].toArray()[31].toInt()==0 &&
           voice["outLevel"].toArray()[31].toInt()>85 && voice["outLevel"].toArray()[19].toInt()==0 &&
           bass["inGain"].toArray()[19].toInt()==0 && bass["outGain"].toArray()[19].toInt()==100 &&
           bass["inGain"].toArray()[47].toInt()==100 && bass["outGain"].toArray()[47].toInt()==0;
}

inline bool checkBridgeFallback() {
    using namespace limusic::layers;
    PairFit pair;
    pair.similarity=pair.rhythm=.96;
    pair.canIsolate=true;
    const Treatment bridge{Method::Bridge,"drum_bridge",0.};
    const Treatment relay{Method::Exchange,"percussion_relay",12.,Arrangement::Percussion};
    if (pair.allows(bridge,8.) || !pair.allows(relay,12.)) return false;
    const Treatment longBridge{Method::Bridge,"drum_bridge",12.};
    if (pair.allows(longBridge,12.)) return false;
    pair.clearCut=true;
    if (!pair.allows(longBridge,12.)) return false;
    pair.crossesBeat=true;
    if (pair.allows(longBridge,12.)) return false;
    pair.crossesBeat=false;
    pair.canIsolate=false;
    pair.crossesBeat=true; // No vocal gate times are available without stems.
    if (!pair.allows(longBridge,12.)) return false;
    pair.similarity=.75;
    if (pair.allows(longBridge,12.)) return false;
    pair.pickup=true;
    if (pair.allows(bridge,0.) || !pair.allows({Method::Trade,"bass_trade",2.},0.)) return false;
    using namespace limusic;
    Audio a(5*rate), late=a;
    for (int k=1;k<=9;++k)
        for (int i=k*rate/2;i<k*rate/2+rate/80;++i) a[i]=late[i+rate/25]={.23f,.23f};
    MixTrial t{"drum_bridge",12,0.,.03,.03,.004};
    t.shared=10; t.lockedRun=5.;
    const auto ref=t;
    auto blocked=[&](const Audio &b){return bridgeCheck(t,ref,a,b,2.5,.5,4.,.94)!=nullptr;};
    if (blocked(a) || !blocked(late)) return false;
    t.bass=.11;
    if (!blocked(a)) return false;
    t.bass=.03;
    t.lockedRun=1.;
    return blocked(a);
}
