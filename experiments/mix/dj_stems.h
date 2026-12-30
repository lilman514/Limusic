// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "engine.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QProcess>
#include <algorithm>
#include <cmath>
#include <cstring>

namespace limusic::layers {
struct Parts {
    Audio voice, drums, bass;
    Audio dryTail;
};

// A single reply, kept only in the worker. Gate and gain auditions that
// use exactly the same input windows need no new model inference.
struct StemMemo {
    QByteArray key, reply;
    bool shorter=false;
    static StemMemo &current() {
        static thread_local StemMemo memo;
        return memo;
    }
    static QByteArray digest(const Audio &a, const Audio &b, const std::vector<Audio> &options,
                             const QStringList &settings) {
        QCryptographicHash hash(QCryptographicHash::Sha256);
        hash.addData(settings.join(QChar(0)).toUtf8());
        const auto feed = [&](const Audio &audio) {
            hash.addData(QByteArrayView(reinterpret_cast<const char *>(audio.data()),
                                        qsizetype(audio.size()*sizeof(Stereo))));
        };
        feed(a);
        feed(b);
        for (const auto &track : options) feed(track);
        return hash.result();
    }
};

inline bool separatePair(const Audio &a, const Audio &b, double center, double beat,
                         Parts &left, Parts &right, Overlap &report, const std::vector<Audio> &options, int history=0) {
    const auto fail = [&](const char *why) {
        report.fallback = why;
        return false;
    };
    auto &memo=StemMemo::current();
    if (!report.deepMix) memo = {};
    if (report.budgetMs < 4000) return fail("deadline");
    if (a.size() != b.size() || a.size() < rate || a.size() > 30 * rate) return fail("length");
    const QString root = qEnvironmentVariable("LIMUSIC_STEMS_DIR",
        QCoreApplication::applicationDirPath() + "/dj-stems");
    if (!QDir::isAbsolutePath(root)) return fail("disabled");
#ifdef _WIN32
    const QString python = root + "/env/Scripts/python.exe";
#else
    const QString python = root + "/env/bin/python";
#endif
    const QString script = root + "/separate.py";
    if (!QFileInfo(python).isFile() || !QFileInfo(script).isFile() ||
        !QFileInfo(root + "/umxhq").isDir()) return fail("unavailable");

    QElapsedTimer clock;
    clock.start();
    const qint64 bytes = qint64(a.size() * sizeof(Stereo));
    const QStringList args{"-I", "-B", script, QString::number(a.size()), QString::number(center, 'f', 8),
                           QString::number(beat, 'f', 8), QString::fromStdString(report.lineTimings)};
    const auto provider = qEnvironmentVariable("LIMUSIC_STEM_PROVIDER");
    const auto key = report.deepMix ? StemMemo::digest(a,b,options,args + QStringList{provider}) : QByteArray{};
    report.reusedStems = !key.isEmpty() && memo.key == key;
    QByteArray data;
    if (report.retime.drums>=0. && !report.reusedStems) return fail("timing window changed");
    if (report.reusedStems) data = memo.reply;
    else {
        memo = {};
        QProcess helper;
        helper.setWorkingDirectory(root);
        helper.setStandardErrorFile(QProcess::nullDevice());
        helper.start(python, args);
        if (!helper.waitForStarted(1500)) return fail("startup");
        const auto write = [&](const Audio &audio) {
            return helper.write(reinterpret_cast<const char *>(audio.data()), bytes) == bytes;
        };
        if (!write(a) || !write(b) || !std::all_of(options.begin(), options.end(), write)) {
            helper.kill();
            helper.waitForFinished(500);
            return fail("pipe");
        }
        helper.closeWriteChannel();
        const int remaining = report.budgetMs - int(clock.elapsed());
        if (remaining < 1 || !helper.waitForFinished(remaining)) {
            helper.kill();
            helper.waitForFinished(500);
            return fail("timeout");
        }
        if (helper.exitStatus() != QProcess::NormalExit || helper.exitCode() != 0) return fail("inference");
        data = helper.readAllStandardOutput();
    }
    const int header = options.empty() ? 16 : 20;
    const bool fission = data.startsWith("SFN") && provider == "stem-fission-small";
    const auto mode = history ? '3' : options.empty() ? '1' : '2';
    if (data.size() != header + bytes*6 || data.at(3) != mode || (!fission && !data.startsWith("UMX")))
        return fail("format");
    qint32 selected = 0;
    if (!options.empty()) std::memcpy(&selected, data.constData()+16, sizeof(selected));
    if (selected < 0 || selected > int(options.size())) return fail("entry");
    qint32 times[3];
    std::memcpy(times, data.constData()+4, sizeof(times));
    if (times[0] < rate/8 || times[1] < times[0] || times[1] > int(a.size()) - rate/8 ||
        times[2] < 0 || times[2] > 3) return fail("timing");
    const char *p = data.constData()+header;
    for (auto *deck : {&left, &right}) {
        double power = 0.;
        for (auto *part : {&deck->voice, &deck->drums, &deck->bass}) {
            part->resize(a.size());
            std::memcpy(part->data(), p, bytes);
            p += bytes;
            for (const auto sample : *part) {
                if (!(std::abs(sample.left) <= 4 && std::abs(sample.right) <= 4)) return fail("samples");
                power += sample.left*sample.left + sample.right*sample.right;
            }
        }
        if (power < 1.e-8 * a.size()) return fail("empty");
    }
    if (!key.isEmpty() && !report.reusedStems) memo = {key,data};
    report.separator = fission ? "stem-fission-small" : "umxhq";
    report.selected = selected;
    report.stemMs = int(clock.elapsed());
    report.leadSwap = double(times[0])/rate;
    report.vocalIn = double(times[1])/rate;
    report.phraseFlags = times[2];
    return true;
}

// Analyze a little past the locked section. Keep only the time actually
// needed to finish a vocal line, with the dry incoming stream still aligned.
template<class Fit>
bool prepareStems(Audio &a, Audio &b, const Audio &src, const Audio &dst, const Blend &p,
                         int &cue, double center, double beat, Parts &left, Parts &right, Overlap &report, Fit fit) {
    const int count = int(a.size());
    const int x = int(std::round(p.start*rate)) + int(std::round(p.leftSpan*rate));
    const int y = cue + int(std::round(p.rightSpan*rate));
    const int look = std::min({3*rate, 30*rate-count, int(src.size())-x, int(dst.size())-y});
    if (look > 0 && x >= 0 && y >= 0 && report.budgetMs >= 4000) {
        a.insert(a.end(),src.begin()+x,src.begin()+x+look);
        b.insert(b.end(),dst.begin()+y,dst.begin()+y+look);
    }
    std::vector<Audio> options;
    for (const int shift : report.entryOffsets) {
        auto deck = fit(dst, cue+shift, y-cue, count, 0, nullptr);
        if (look > 0) deck.insert(deck.end(), dst.begin()+y+shift, dst.begin()+y+shift+look);
        options.push_back(std::move(deck));
    }
    const bool valid = separatePair(a,b,center,beat,left,right,report,options);
    if (valid && report.selected) {
        cue += report.entryOffsets.at(report.selected-1);
        b = std::move(options.at(report.selected-1));
    }
    const int keep = valid ? std::clamp(int(std::round((report.vocalIn+.18)*rate)),count,int(a.size())) : count;
    // Match the chosen incoming stem to its real continuation. Only the
    // detector reads this tail. Playback resumes at the unchanged dry cue.
    if (valid) right.dryTail.assign(b.begin()+keep,b.end());
    a.resize(keep);
    b.resize(keep);
    if (valid) {
        left.drums.resize(keep);
        right.drums.resize(keep);
    }
    return valid;
}
} // namespace limusic::layers
