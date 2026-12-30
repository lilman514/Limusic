// SPDX-License-Identifier: AGPL-3.0-or-later
#include "engine.h"
#include "dj_outro.h"
#include "dj_drums.h"
#include "dj_prepare.h"
#include "dj_audition.h"
#include "dj_approach.h"
#include "dj_report.h"
#include "dj_sections.h"
#include <QCache>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QUrl>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <optional>
#include <stdexcept>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#include <qt_windows.h>
#endif

namespace {
using namespace limusic;
constexpr int window = 42;
static_assert(sizeof(Stereo) == 8);

Audio decode(const QString &path, double skip, int seconds = window) {
    QUrl url(path);
    bool local = url.isLocalFile() && url.host().isEmpty() && QFileInfo(url.toLocalFile()).isFile();
    bool proxy = url.scheme() == "http" && url.host() == "127.0.0.1" && url.port() > 0
              && url.userInfo().isEmpty();
    if (!local && !proxy) throw std::runtime_error("Expected local audio or a loopback stream");
    QProcess ff;
    ff.setStandardErrorFile(QProcess::nullDevice());
    QString binary = QCoreApplication::applicationDirPath() + "/ffmpeg";
#ifdef _WIN32
    binary += ".exe";
#endif
    ff.start(binary, {"-nostdin", "-v", "error", "-protocol_whitelist", local ? "file" : "http,tcp",
                      "-i", local ? url.toLocalFile() : url.toString(QUrl::FullyEncoded),
                      "-ss", QString::number(skip, 'f', 6), "-t", QString::number(seconds),
                      "-map", "0:a:0", "-ac", "2", "-ar", "48000", "-f", "f32le", "pipe:1"});
    if (!ff.waitForStarted(2500) || !ff.waitForFinished(32000) || ff.exitCode() ||
        ff.exitStatus() != QProcess::NormalExit)
        throw std::runtime_error("Audio decode failed");
    auto bytes = ff.readAllStandardOutput();
    if (bytes.size() % sizeof(Stereo) || bytes.size() < rate * 8)
        throw std::runtime_error("Short or malformed audio");
    Audio audio(bytes.size() / sizeof(Stereo));
    std::memcpy(audio.data(), bytes.constData(), bytes.size());
    return audio;
}

// Keep only the current decoded windows in memory when the user adjusts a mix.
struct Window {
    QString key;
    bool tail = false;
    double headLength = 0.;
    double start = -1;
    Audio sound;
    Edge edge;
    std::optional<Edge> club;

    const Edge &analysis(bool dj) {
        if (!dj) return edge;
        if (!club) {
            club = danceClock(sound, edge, tail);
            if (tail) sections::detect(*club, true);
        }
        return *club;
    }

    void load(const QString &path, double offset, bool ending, double intro = 0.) {
        const auto url = QUrl(path);
        QString id = path;
        if (url.isLocalFile()) {
            const QFileInfo info(url.toLocalFile());
            id += QString::number(info.size()) + "/" + QString::number(info.lastModified().toMSecsSinceEpoch());
        }
        if (id == key && start == offset && intro == headLength && !sound.empty()) return;
        sound = {};
        const int seconds = intro > 82. ? int(std::min(84., std::ceil(intro-36.))) : window;
        Audio data = decode(path, offset, seconds);
        tail = ending;
        club.reset();
        if (data.size() > window*rate) {
            Audio opening(data.begin(),data.begin()+window*rate);
            edge = inspect(opening,false);
            club = danceClock(opening,edge,false);
            drop::extend(*club,data,window);
        } else edge = inspect(data,ending);
        sound = std::move(data);
        if (intro > 0.) {
            analysis(true);
            club->dropLimit = std::min({intro*.55,intro-40.,double(sound.size())/rate-8.});
            sections::detect(*club, false);
        }
        headLength = intro;
        start = offset;
        key = id;
    }
};

QJsonArray overview(const Audio &sound) {
    QJsonArray bars;
    for (size_t i = 0; i < 72; ++i) {
        double power = 0;
        size_t begin = i * sound.size() / 72, end = (i + 1) * sound.size() / 72;
        for (size_t j = begin; j < end; ++j) {
            auto [l, r] = sound[j];
            power += l * l + r * r;
        }
        bars.append(int(100 * std::pow(power / (2 * (end - begin)), 0.25)));
    }
    return bars;
}

// Measure the dry audio on each side. Render gain and tempo changes belong to this pair only.
QJsonObject djProfile(const Audio &sound, const Edge &edge, double boundary, bool outgoing) {
    if (edge.attacks.size() < 4) return {};
    const bool timed = edge.period > 0 && edge.certainty >= .72 && edge.attacks.size() >= 12;
    const double step = timed ? edge.period : .5;
    const int seam = int(std::lround(boundary * rate));
    if (seam < 0 || seam > int(sound.size())) return {};
    const int room = outgoing ? seam : int(sound.size()) - seam;
    int beats = 8;
    while (beats >= 4 && std::lround(beats * step * rate) > room) --beats;
    if (beats < 4) return {};
    const int count = int(std::lround(beats * step * rate));
    const int start = outgoing ? seam - count : seam;
    double power = 0;
    for (int i = start; i < start + count; ++i) {
        auto [l, r] = sound[i];
        power += l*l + r*r;
    }
    double energy = std::sqrt(power / (2 * count));
    if (!std::isfinite(energy) || energy < 1e-6) return {};
    int hits = 0;
    for (auto [time, weight] : edge.attacks) {
        const int sample = int(std::lround(time * rate));
        if (sample < start || sample >= start + count || weight < 0.25) continue;
        double beat = std::round((time - edge.anchor) / step);
        if (!timed || std::abs(time - edge.anchor - beat * step) <= 0.05) ++hits;
    }
    if (timed && !outgoing && boundary+beats*step>window && edge.dropLimit>0.) {
        hits = 0;
        for (const auto &hit : edge.drums) {
            if (hit.time<boundary || hit.time>=boundary+beats*step || hit.energy[0]<.085) continue;
            if (std::abs(std::remainder(hit.time-boundary,step))<.055) ++hits;
        }
    }
    double voice = 0., bass = 0., weight = 0.;
    std::array<double, 12> pitches{};
    int n = 0;
    for (int i = start; i < start + count; i += rate / 8) {
        const auto &slice = edge.at(double(i) / rate);
        voice += slice.voice;
        bass += slice.bass * slice.bass;
        weight += slice.tonal;
        for (int k = 0; k < 12; ++k) pitches[k] += slice.tonal * slice.chroma[k];
        ++n;
    }
    QJsonArray spectrum;
    if (weight > .2 * n) for (double v : pitches) spectrum.append(v / weight);
    return {{"energy", energy}, {"pulse", std::min(1., double(hits) / beats)},
            {"bpm", timed ? 60 / step : 0.}, {"voice", voice / n},
            {"bass", std::min(1., std::sqrt(bass / n) * edge.rms / energy)}, {"pitch", spectrum}};
}

struct Recording {
    Edge head, tail;
    double headSeconds = 0, tailSeconds = 0, earlier = 0;
    QJsonObject entry, exit;
};

// Look farther back only for a sustained quiet ending. A returning lead keeps the original window.
bool longOutro(const Edge &tail, double duration) {
    if (duration < 120. || (tail.period && tail.certainty >= .61)) return false;
    const auto base = outro::level(tail, 0, 10);
    if (base.rms < .9 || outro::lastLead(tail, 15, window, base.rms) > 0.) return false;
    for (double at = 15; at <= 39; at += 1.5)
        if (outro::level(tail, at, 3).rms > .7 * base.rms) return false;
    return true;
}

constexpr double extra = 24.;

using Measurement = std::shared_ptr<const Recording>;

// Catalog durations can round away most of a beat. Use the local recording's time base.
double measuredDuration(const QString &file, double listed) {
    QString binary = QCoreApplication::applicationDirPath() + "/ffprobe";
#ifdef _WIN32
    binary += ".exe";
#endif
    if (!QFileInfo::exists(binary)) return listed;
    QProcess probe;
    probe.setStandardErrorFile(QProcess::nullDevice());
    probe.start(binary, {"-v", "error", "-protocol_whitelist", "file", "-show_entries",
                        "format=duration", "-of", "default=nw=1:nk=1", file});
    if (!probe.waitForFinished(4000)) {
        probe.kill();
        probe.waitForFinished(500);
        return listed;
    }
    const auto seconds = probe.readAllStandardOutput().trimmed().toDouble();
    if (!std::isfinite(seconds) || seconds <= 0) return listed;
    if ((listed > 0 && std::abs(seconds - listed) > 2.) || seconds < 45 || seconds > 900)
        throw std::runtime_error("Recording duration mismatch");
    // The player reports a millisecond duration when it seeks to this same tail.
    return std::round(seconds * 1000.) / 1000.;
}

Measurement measure(const QJsonObject &req, bool opener = false) {
    const auto path = req["djScanUrl"].toString();
    const QUrl url(path);
    const auto local = QDir::fromNativeSeparators(url.toLocalFile());
    const double duration = req["duration"].toDouble(-1);
    const bool unknownAnchor = opener && duration == 0;
    if (!url.isLocalFile() || !url.host().isEmpty() || local.startsWith("//") ||
        !QDir::isAbsolutePath(local) || (!unknownAnchor && duration < 45) || duration > 900)
        throw std::runtime_error("Expected a local song");
    const QFileInfo file(local);
    if (file.isSymLink() || !file.isFile()) throw std::runtime_error("Expected a local song");

    // Keep measured edges across queue revisions, never decoded audio.
    static QCache<QString, Measurement> cache(128);
    const auto key = local + '\n' + QString::number(file.size()) + '/' +
                     QString::number(file.lastModified().toMSecsSinceEpoch()) + '/' +
                     QString::number(duration, 'f', 6);
    if (const auto hit = cache.object(key)) return *hit;
    const auto total = measuredDuration(local, duration);
    if (total < 45 || total > 900) throw std::runtime_error("Unknown recording duration");
    auto song = std::make_shared<Recording>();
    {
        Window opening;
        opening.load(path,0,false,total);
        if (opening.sound.size() < 15 * rate) throw std::runtime_error("Incomplete intro");
        song->headSeconds = std::min(double(window),double(opening.sound.size()) / rate);
        song->head = opening.analysis(true);
        song->entry = djProfile(opening.sound, song->head, song->head.first, false);
    }
    Window finish;
    finish.load(path, total - window, true);
    if (finish.sound.size() < (window - 2) * rate) throw std::runtime_error("Incomplete outro");
    if (longOutro(finish.analysis(true), total)) {
        finish.load(path, total - window - extra, true);
        song->earlier = extra;
    }
    song->tailSeconds = double(finish.sound.size()) / rate;
    song->tail = finish.analysis(true);
    const double drop = outro::drop(song->tail, song->tail.last, .5);
    song->exit = djProfile(finish.sound, song->tail, drop > 0 ? drop : song->tail.last, true);
    cache.insert(key, new Measurement(song));
    return song;
}

QJsonObject scanFile(const QJsonObject &req) {
    const auto song = measure(req);
    return {{"bytes", 0}, {"djEntry", song->entry}, {"djExit", song->exit}};
}

double handoffLeft(const Blend &p, double length) {
    const double center = p.swap ? p.bassSwap : p.center * p.duration;
    return length - p.start - center;
}

bool earlyMatch(const Blend &p, double length) {
    return p.beats >= 8 && p.bpm > 0 && length - p.start >= 6. && handoffLeft(p, length) >= 3.;
}

QJsonObject scanBatch(const QJsonObject &req) {
    const auto rows = req["djBatch"].toArray();
    if (!req["djBatch"].isArray() || rows.size() > 100)
        throw std::runtime_error("Expected up to 100 songs");
    const auto seconds = std::clamp(req["fadeSeconds"].toDouble(6), 1., 12.);
    const auto intensity = std::clamp(req["intensity"].toInt(50), 0, 100);
    const int count = int(rows.size());
    std::vector<Measurement> songs(count);
    QJsonArray measured, clocks, pairs, timing;
    auto bpm = [](const Edge &e) { return e.period > 0 ? 60. / e.period : 0.; };
    for (int i = 0; i < count; ++i) {
        const auto row = rows.at(i).toObject();
        if (!row.isEmpty()) {
            try {
                songs[i] = measure(row, i == 0);
            } catch (const std::runtime_error &) {
                // An unavailable or undecodable row keeps its original index.
            }
        }
        if (!songs[i]) {
            timing.append(QJsonArray{});
            clocks.append(QJsonArray{0, 0, 0, 0});
            continue;
        }
        measured.append(i);
        const auto &song = *songs[i];
        timing.append(QJsonArray{song.head.melodic, song.tail.melodic, song.tail.grooveEnd});
        clocks.append(QJsonArray{bpm(song.head), bpm(song.tail), song.head.certainty, song.tail.certainty});
    }
    for (int i = 0; i < count; ++i) {
        if (!songs[i] || (!songs[i]->tail.period && songs[i]->tail.phrases.empty())) continue;
        const auto &a = *songs[i];
        for (int j = 1; j < count; ++j) {
            if (i == j || !songs[j] || (!songs[j]->head.period && songs[j]->head.phrases.empty())) continue;
            const auto &b = *songs[j];
            try {
                const auto plan = choose(a.tail, b.head, a.tailSeconds, b.headSeconds, seconds, "dj", intensity, a.earlier);
                if (earlyMatch(plan, a.tailSeconds + a.earlier)) {
                    QJsonArray link{i, j, plan.bpm, plan.beats, plan.swap,
                                    handoffLeft(plan, a.tailSeconds) + a.earlier,
                                    a.tailSeconds - plan.start + a.earlier};
                    const double score = drums::similarity(a.tail, b.head, plan);
                    const bool energy = req.value("energyFit").toBool();
                    if (score >= 0 || energy) {
                        link.append(score >= 0 ? score : .5);
                        const bool groove = plan.houseGroove || plan.dropAt>0.;
                        if (energy) {
                            link.append(groove);
                            link.append(drop::continuity(a.tail,b.head,plan));
                        } else if (groove && req.value("houseGrooves").toBool()) link.append(true);
                    }
                    pairs.append(link);
                }
            } catch (const std::runtime_error &) {
                // An uncertain boundary disqualifies only this direction.
            }
        }
    }
    return {{"bytes", 0}, {"measured", measured}, {"pairs", pairs}, {"clocks", clocks}, {"timing", timing}};
}

QJsonObject prepare(const QJsonObject &req, Audio &result) {
    QElapsedTimer elapsed;
    elapsed.start();
    double total = req["outgoingDuration"].toDouble();
    if (total < 45 || total > 3600 || (req["incomingDuration"].toDouble() > 0 && req["incomingDuration"].toDouble() < 15) ||
        req["albumSequential"].toBool() || req["references"].toBool())
        throw std::runtime_error("Outside preview scope");
    double offset = std::max(0., total - window);
    static Window left, right;
    left.load(req["outgoingUrl"].toString(), offset, true);
    const auto style = req["style"].toString("balanced").toStdString();
    const int pass = style == "dj" ? req["refinePass"].toInt(-1) : -1;
    if (style == "dj" && longOutro(left.analysis(true), total)) {
        offset -= extra;
        left.load(req["outgoingUrl"].toString(), offset, true);
    }
    right.load(req["incomingUrl"].toString(), 0, false, style == "dj" ? req["incomingDuration"].toDouble() : 0.);
    const auto &a = left.sound, &b = right.sound;
    const auto &x = left.analysis(style == "dj"), &y = right.analysis(style == "dj");
    if (a.size() < (window - 2) * rate || b.size() < 15 * rate)
        throw std::runtime_error("Incomplete audio window");
    const bool benchmark = style=="dj" && pass==0 && req["measureTiming"].toBool() && req["compareEarlyBlend"].toBool();
    auto p = choose(x, y, double(a.size()) / rate, std::min(double(window), double(b.size()) / rate),
                    std::clamp(req["fadeSeconds"].toDouble(6), 1., 12.),
                    benchmark ? "energy" : style,
                    std::clamp(req["intensity"].toInt(50), 0, 100), std::max(0., total - window - offset));
    const int round = pass>0 ? std::clamp(req["auditionRound"].toInt(pass),1,pass) : pass;
    const auto search = audition::select(p,req,x,y,total-offset,offset,round);
    if (p.prependedBeats)
        p = drop::inTime(p, drop::pulsePeriod(x), drop::pulsePeriod(y),
                         req["position"].toDouble() - offset + 7.5 + elapsed.elapsed()/1000.);
    if (pass > 0 && p.start+offset <= req["position"].toDouble()+7.5+elapsed.elapsed()/1000.)
        return {{"ok", false}, {"error", "Too late to refine"}, {"refinePass", pass}, {"bytes", 0}};
    if (p.start + offset <= req["position"].toDouble() + 0.3)
        throw std::runtime_error("Too late to prepare");
    auto overlap = prepareOverlap(req, round, style=="dj", p, x, y, b, total, offset, elapsed);
    if (search.local) overlap.fineTune = true;
    result = style == "dj" ? drop::renderApproach(a,b,x,y,p,overlap) : render(a,b,x,y,p);
    if (p.shiftedBars && (overlap.vocalIn < 0 || !overlap.stemMix))
        return {{"error", "Alternate phrase needs isolated stems"}, {"refinePass", pass}, {"bytes", 0}};
    if (pass == 0 && overlap.fallback) overlap.fallback = "quick";
    if (p.swap && overlap.exchange > 0.) p.bassSwap = overlap.exchange;
    if (overlap.selected > 0)
        p.cue += double(overlap.entryOffsets.at(overlap.selected-1)) / rate;
    const double resume = drop::resumeFrame(p,int(result.size()));
    QJsonObject reply{{"bytes", int(result.size() * sizeof(Stereo))},
                      {"rate", rate}, {"incomingRate", rate},
                      {"duration", double(result.size()) / rate}, {"outgoingStart", p.start + offset},
                      {"incomingCue", (resume - double(result.size())) / rate},
                      {"targetBpm", p.bpm}, {"strategy", p.style},
                      {"reason", p.reason}, {"bassSwap", p.bassSwap}, {"beats", p.beats},
                      {"overview", overview(result)}, {"confidence", std::min(x.certainty, y.certainty)},
                      {"inputBpm", x.period ? 60 / x.period : 0}, {"nextBpm", y.period ? 60 / y.period : 0}};
    if (style == "dj" && req["measureTiming"].toBool()) {
        const double end = std::min(double(a.size()) / rate, x.last + .16);
        const double strength = std::clamp(req["intensity"].toInt(50), 0, 100) * .01;
        double release = 0;
        const double drop = outro::drop(x, end, strength, &release);
        if (drop > 0) reply["dropLead"] = total - offset - drop;
        if (release > 0) reply["leadEnd"] = total - offset - release;
        reply["pickup"] = outro::pickup(y, std::max(0., y.first - .09), 16., x.rms);
        const auto after = outro::level(y, resume / rate, 3.);
        const auto before = outro::level(x, p.start - 3., 3.);
        reply["postDb"] = 20 * std::log10(std::max(.00001, after.rms * y.rms) /
                                          std::max(.00001, before.rms * x.rms));
    }
    if (style == "dj") {
        if (pass >= 0) {
            reply["refinePass"] = pass;
            audition::describe(reply,search,overlap);
            if (p.shiftedBars) reply["shiftedBars"] = true;
            if (p.bpm > 0. && p.beats >= 8) {
                const auto check=drop::landing(x,y,p,resume/rate);
                reply["energyFit"]=check.fit;
                reply["landingBars"]=check.bars;
                if (check.sustain>=0.) reply["landingHold"]=check.sustain;
            }
        }
        reply["overlapSeconds"] = overlap.total;
        reply["longestOverlap"] = overlap.longest;
        reportMethod(reply,req,overlap,p,offset);
        if ((p.beats >= 8 && p.bpm > 0) || overlap.winner >= 0) {
            const double score = drums::similarity(x, y, p);
            if (score >= 0) reply["drumSimilarity"] = score;
            if (overlap.leadSwap >= 0) reply["leadSwap"] = overlap.leadSwap;
            if (overlap.vocalIn >= 0.) {
                if (overlap.stemMix) reply["technique"] = "ai_stems";
                reply["separator"] = QString::fromLatin1(overlap.separator);
                reply["stemMs"] = overlap.stemMs;
                reply["entryOptions"] = int(overlap.entryOffsets.size());
                reply["entrySelected"] = overlap.selected;
                reply["incomingLineCount"] = req["incomingLines"].toArray().size();
                if (pass>0 && overlap.stemMix)
                    reply["outgoingVoiceMeasured"] = overlap.outgoingVoiceMeasured;
                reply["vocalIn"] = overlap.vocalIn;
                reply["backingIn"] = overlap.audibleAt;
                reply[overlap.loopBars ? "loopExtension" : "vocalExtension"] = std::max(0.,double(result.size())/rate-p.duration);
                reply["outgoingGap"] = bool(overlap.phraseFlags & 1);
                reply["incomingGap"] = bool(overlap.phraseFlags & 2);
            } else {
                reply["separator"] = "dsp";
                reply["stemFallback"] = QString::fromLatin1(overlap.fallback ? overlap.fallback : "unavailable");
                if (overlap.stemMix && overlap.longest >= 60. / p.bpm) reply["technique"] = "layered_mix";
            }
        }
        reply["melodicExit"] = x.melodic;
        reply["melodicEntry"] = y.melodic;
        reply["earlyBeatmatch"] = earlyMatch(p, total - offset);
        reply["exchange"] = overlap.exchange>0 ? overlap.exchange : (p.swap ? p.bassSwap : p.center * p.duration);
        reply["djExit"] = djProfile(a, x, p.start, true);
        reply["djEntry"] = djProfile(b, y, resume / rate, false);
    }
    return reply;
}
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
#ifdef _WIN32
    // Closing the worker on a skip must stop its decoder, even on a slow stream.
    HANDLE job = CreateJobObjectW(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (!job || !SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof(limits))
        || !AssignProcessToJobObject(job, GetCurrentProcess())) return 5;
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
#endif
    QFile input, output;
    if (!input.open(stdin, QIODevice::ReadOnly) || !output.open(stdout, QIODevice::WriteOnly)) return 2;
    for (;;) {
        auto line = input.readLine(1048576);
        if (line.isEmpty()) return 0;
        if (!line.endsWith('\n')) return 3;
        limusic::Audio buffer;
        QJsonObject header;
        try {
            const auto req = QJsonDocument::fromJson(line).object();
            if (req.contains("djBatch")) header = scanBatch(req);
            else if (req.contains("djScanUrl")) header = scanFile(req);
            else header = prepare(req, buffer);
        } catch (const std::exception &error) {
            header = {{"error", QString::fromUtf8(error.what())}};
            buffer.clear();
        }
        auto status = QJsonDocument(header).toJson(QJsonDocument::Compact) + '\n';
        qint64 size = qint64(buffer.size() * sizeof(limusic::Stereo));
        if (output.write(status) != status.size() ||
            (size && output.write(reinterpret_cast<const char *>(buffer.data()), size) != size)
            || !output.flush()) return 4;
    }
}
