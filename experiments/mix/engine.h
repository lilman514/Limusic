// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <array>
#include <cmath>
#include <string>
#include <vector>

namespace limusic {
constexpr int rate = 48000;
struct Stereo {
    float left, right;
};
using Audio = std::vector<Stereo>;

struct Slice {
    double voice = 0, energy = 0, bass = 0, tonal = 0;
    std::array<double, 12> chroma{};
};

struct Hit {
    double time, weight;
};

struct Drum {
    double time;
    std::array<double, 3> energy;
    double strength;
};

struct Phrase {
    double time = 0, step = 0, fit = 0;
};

struct Edge {
    double first = 0, last = 0;
    double period = 0, anchor = 0, certainty = 0;
    double rms = 0, mids = 0, bass = 0;
    int hits = 0;
    double strongBeat = 0, barConfidence = 0;
    double grooveEnd = 0, dropLimit = 0;
    bool melodic = false;
    std::vector<Slice> slices;
    std::vector<Hit> attacks;
    std::vector<Drum> drums;
    std::vector<Phrase> phrases;
    const Slice &at(double seconds) const;
};

struct Blend {
    const char *style = "short fade";
    const char *reason = "gentle";
    double start = 0, cue = 0;
    double leftSpan = 0, rightSpan = 0, duration = 0;
    double bpm = 0, bassSwap = 0, bassDepth = 0;
    double center = 0.5, width = 0.8;
    int beats = 0;
    bool swap = false;
    bool layerIntro = false;
    bool houseGroove = false;
    int houseShiftBars = 0;
    double dropAt = 0, dropFloor = 0;
    bool tempoRamp = false;
    bool shiftedBars = false;
    int prependedBeats = 0;
};

Slice pitchAt(const Audio &deck, int frame);
Edge inspect(const Audio &audio, bool ending);
Edge clubClock(const Edge &edge, bool ending = false);
Edge danceClock(const Audio &sound, const Edge &edge, bool ending);
Blend choose(const Edge &a, const Edge &b, double totalA, double totalB, double seconds,
             const std::string &style = "balanced", int intensity = 50, double extraTail = 0.);
struct StemTiming {
    double drums = -1., music = -1.;
    bool matches(double kit,double bed) const {
        return drums>=0 && music>=0 && std::abs(kit-drums)<.001 && std::abs(bed-music)<.001;
    }
};
struct MixTrial {
    const char *method;
    double beats, score, level, bass, stress;
    double total = 0, longest = 0, shared = 0, locked = 0, lockedRun = 0;
    const char *veto = nullptr;
    bool melodyOutgoing = false;
    bool hybrid = false;
    int vocalShift = 0;
    const char *tradePart = nullptr;
    double tradeFrom = -1, tradeTo = -1;
    double interludeFrom = -1, interludeTo = -1;
    int interludeBeats = 0, loopBeats = 0, cycleBeats = 0;
    int kitCycleBeats = 0, kitOffsetBeats = 0, musicOffsetBeats = 0, donorOptions = 0;
    double donorGain = 0.;
    double drumsAt = -1., musicAt = -1.;
    double timingGain = 0., musicFadeStart = -1.;
};

struct DeckDiagram {
    static constexpr int count = 72;
    std::array<double,count> outgoing{}, incoming{}, shared{};
};

struct StemLane {
    using Bins=std::array<unsigned char,DeckDiagram::count>;
    Bins outLevel{},inLevel{},outGain{},inGain{};
    bool available=true;
};

struct ReplyEvidence {
    const char *status = "not evaluated";
    double afterGate = 0;
    int gaps = 0;
};

struct Overlap {
    ReplyEvidence replyEvidence;
    StemTiming retime;
    int timingChecks = 0;
    bool measureTiming = false;
    double leadRise = 0, leadLevel = 0, cueChange = 0;
    double leadFall = 0, exitLevel = 0, exitFade = 0;
    DeckDiagram diagram;
    std::vector<StemLane> stemRoll;
    std::array<double,DeckDiagram::count> outGain{}, inGain{};
    std::vector<std::array<double,3>> wordplay;
    std::vector<std::array<double,4>> outgoingPhrases, incomingPhrases;
    std::string entrySection="Unknown", exitSection="Unknown";
    double phraseFit=.5, phraseHarmony=.5;
    bool lyricSupport=false;
    double outgoingOrigin = 0, replyFrom = -1, replyTo = -1, replySource = -1;
    const char *baseMethod = nullptr;
    int lyricLink = 0;
    std::vector<MixTrial> trials;
    int winner = -1;
    bool stemMix = false;
    double total = 0, longest = 0, leadSwap = -1, vocalIn = -1;
    int budgetMs = 0, stemMs = 0, phraseFlags = 0;
    const char *fallback = nullptr;
    std::string lineTimings;
    std::vector<int> entryOffsets;
    int selected = 0;
    double drumsAt = -1, musicAt = -1, stemAffinity = 0;
    bool deepMix = false, avoidStemExchange = false;
    int refinementRound = 0, loopBars = 0;
    bool reusedStems = false, fineTune = false;
    const char *separator = "dsp";
    bool outgoingVoiceMeasured = false;
    bool remixOutgoing = false;
    double vocalSource = -1;
    double remixFrom = -1, remixTo = -1, previewFrom = -1, previewTo = -1;
    double latestExchange = 0, exchange = 0, audibleAt = 0;
};
Audio render(const Audio &a, const Audio &b, const Edge &x, const Edge &y, const Blend &plan,
             Overlap *layers = nullptr);
}
