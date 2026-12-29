// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "dj_tune.h"
#include <cstdio>
#include <limits>
#include <numbers>

inline bool checkTune() {
    using namespace limusic;
    namespace tune=limusic::layers::tune;
    constexpr double phase=2.*std::numbers::pi/rate;
    constexpr int start=rate/10, stop=5*rate/6;
    Audio dry(rate);
    for (int i=start;i<stop;++i) {
        dry[i]={.18f*float(std::sin(phase*440*i)),.17f*float(std::sin(phase*660*i))};
    }
    const auto unchanged=tune::shift(dry,0,rate,1000);
    if (unchanged.size()!=dry.size() || std::memcmp(dry.data(),unchanged.data(),rate*sizeof(Stereo))) return false;
    if (!tune::shift(dry,-3,rate,1000).empty() || !tune::shift(dry,3,rate,1000).empty() ||
        !tune::shift(dry,0,94*rate/100-1,1000).empty() || !tune::shift(dry,0,106*rate/100+1,1000).empty() ||
        !tune::shift(dry,1,rate,0).empty() || !tune::shift({},1,rate,1000).empty()) return false;
    dry[0].left=std::numeric_limits<float>::quiet_NaN();
    if (!tune::shift(dry,0,rate,1000).empty()) return false;
    dry[0]={0,std::numeric_limits<float>::infinity()};
    if (!tune::shift(dry,0,rate,1000).empty()) return false;
    dry[0]={};
    if (!QCoreApplication::instance()) return false;
    if (tune::binary().isEmpty()) {
        std::fprintf(stderr,"SKIP wet tuning checks (no adjacent FFmpeg)\n");
        return true;
    }

    auto check=[&](int semitones,int frames) {
        const auto wet=tune::shift(dry,semitones,frames,5000);
        if (int(wet.size())!=frames) return false;
        const auto levels=tune::measure(wet);
        if (levels.peak<=0 || levels.peak>1 || std::abs(levels.onset-start*double(frames)/rate)>.025*rate ||
            std::abs(levels.release-stop*double(frames)/rate)>.035*rate) return false;
        for (bool right:{false,true}) {
            auto amplitude=[&](double hz) {
                double x=0, y=0;
                constexpr int count=rate/2;
                for (int i=0;i<count;++i) {
                    const auto sample=wet[i+rate/5];
                    const double value=right ? sample.right : sample.left;
                    x+=value*std::cos(i*phase*hz);
                    y+=value*std::sin(i*phase*hz);
                }
                return 2.*std::hypot(x,y)/count;
            };
            const double original=right ? 660. : 440.;
            const double tuned=amplitude(original*std::exp2(semitones/12.));
            if (tuned<.045 || (semitones && tuned<4*amplitude(original))) return false;
        }
        return true;
    };
    return check(1,rate) && check(0,94*rate/100) && check(-2,106*rate/100);
}
