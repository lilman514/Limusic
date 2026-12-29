// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "engine.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QProcess>
#include <QProcessEnvironment>
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>

namespace limusic::layers::tune {

inline QString binary() {
    if (!QCoreApplication::instance()) return {};
    QString path=QCoreApplication::applicationDirPath()+"/ffmpeg";
#ifdef _WIN32
    path+=".exe";
#endif
    return QFileInfo(path).isFile() ? path : QString{};
}

struct Levels {
    double left=0, right=0, peak=0;
    int onset=0, release=0;
    double power() const { return left+right; }
};

inline Levels measure(const Audio &audio) {
    Levels s;
    for (auto f:audio) {
        const double peak=std::max(std::abs(f.left),std::abs(f.right));
        if (!std::isfinite(f.left) || !std::isfinite(f.right) || peak>2.) return {0,0,-1};
        s.peak=std::max(s.peak,peak);
        s.left+=double(f.left)*f.left;
        s.right+=double(f.right)*f.right;
    }
    if (s.peak==0) return {};
    const double floor=s.peak*.12;
    const auto active=[floor](Stereo f) {return std::max(std::abs(f.left),std::abs(f.right))>=floor;};
    s.onset=int(std::find_if(audio.begin(),audio.end(),active)-audio.begin());
    s.release=int(audio.size()-(std::find_if(audio.rbegin(),audio.rend(),active)-audio.rbegin()));
    return s;
}

// For a single separated vocal phrase. Only ever run on the preparation worker.
// A failed shift must leave the unmodified transition available to the caller.
inline Audio shift(const Audio &phrase, int semitones, int frames, int deadlineMs) {
    static_assert(sizeof(Stereo)==8);
    if (deadlineMs<=0 || semitones < -2 || semitones>2 || phrase.empty() || phrase.size()>30*rate)
        return {};
    QElapsedTimer elapsed;
    elapsed.start();
    const int n=int(phrase.size());
    if (100LL*frames<94LL*n || 100LL*frames>106LL*n) return {};
    const Levels source=measure(phrase);
    if (source.peak<0 || source.peak>1. || elapsed.elapsed()>=deadlineMs) return {};
    if (!semitones && frames==n) return phrase;
    if (std::endian::native!=std::endian::little || n<rate/10 || source.power()<1e-9*n)
        return {};
    const QString path=binary();
    if (path.isEmpty()) return {};

    // Feed silence on both sides for the filter's analysis windows. Trim it at
    // the *new* tempo so the attack stays on the chosen entrance.
    constexpr int pad=rate/4;
    const double stretch=double(frames)/n;
    const int skip=int(std::lround(pad*stretch));
    QByteArray input((n+2*pad)*sizeof(Stereo),'\0');
    std::memcpy(input.data()+pad*sizeof(Stereo),phrase.data(),n*sizeof(Stereo));
    const auto filter=QString("rubberband=pitch=%1:tempo=%2:formant=preserved:pitchq=quality:"
                              "channels=together:transients=mixed")
        .arg(QString::number(std::exp2(semitones/12.),'f',12),QString::number(1./stretch,'f',12));
    QProcess ff;
    auto env=QProcessEnvironment::systemEnvironment();
    env.remove("FFREPORT");
    ff.setProcessEnvironment(env);
    ff.setStandardErrorFile(QProcess::nullDevice());
    const auto remaining=[&]{return std::max(0,deadlineMs-int(elapsed.elapsed()));};
    if (!remaining()) return {};
    ff.start(path,{"-nostdin","-v","error","-protocol_whitelist","pipe","-f","f32le",
                   "-ar","48000","-ac","2","-i","pipe:0","-af",filter,
                   "-protocol_whitelist","pipe","-f","f32le","-ar","48000","-ac","2","pipe:1"});
    const bool written=ff.waitForStarted(remaining()) && ff.write(input)==input.size();
    ff.closeWriteChannel();
    if (!written || !remaining() || !ff.waitForFinished(remaining())) {
        ff.kill();
        ff.waitForFinished(100);
        return {};
    }
    if (ff.exitStatus()!=QProcess::NormalExit || ff.exitCode() || !remaining()) return {};
    const auto bytes=ff.readAllStandardOutput();
    if (bytes.size()%sizeof(Stereo) || std::abs(double(bytes.size()/sizeof(Stereo))-(n+2*pad)*stretch)>3.)
        return {};
    Audio output(frames);
    std::memcpy(output.data(),bytes.constData()+skip*sizeof(Stereo),frames*sizeof(Stereo));
    const Levels wet=measure(output);
    if (wet.power()==0 || std::abs(wet.onset-source.onset*stretch)>.055*rate ||
        std::abs(wet.release-source.release*stretch)>.070*rate) return {};

    // Use a single gain across both channels. Reject a missing channel or a
    // large energy change instead of normalizing a damaged vocal into the mix.
    const double gain=std::min(.995/wet.peak,std::clamp(std::sqrt(source.power()*stretch/wet.power()),.75,1.33));
    const auto safe=[&](double dry,double shifted) {
        const double energy=shifted*gain*gain/stretch;
        const double tolerance=source.power()*.005;
        return energy+tolerance>=dry*.20 && energy<=dry*3.5+tolerance;
    };
    if (!safe(source.left,wet.left) || !safe(source.right,wet.right)) return {};
    for (Stereo &s:output) {
        s.left*=float(gain);
        s.right*=float(gain);
    }
    if (!remaining()) return {};
    return output;
}

} // namespace limusic::layers::tune
