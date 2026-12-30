// SPDX-License-Identifier: AGPL-3.0-or-later
#include "engine.h"
#include "dj_outro.h"
#include "dj_drive.h"
#include "dj_house.h"
#include "dj_drums.h"
#include "dj_layers.h"
#include "dj_loop.h"
#include "dj_fit.h"
#include "dj_drop.h"
#include "dj_sections.h"
#include "dj_refine.h"
#include "dj_vocal_bridge.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace limusic {
namespace {
int samples(double seconds) { return int(std::lround(rate * seconds)); }

double ramp(double x) {
    x = std::clamp(x, 0., 1.);
    return x*x*(3. - 2.*x);
}

// Compare simultaneous pitch classes rather than assuming a fixed key for the song.
double friction(const Slice &x, const Slice &y) {
    if (std::min(x.tonal, y.tonal) < 0.22) return 0;
    double clashes = 0, shared = 0;
    for (int k = 0; k < 12; ++k) {
        double weight = x.chroma[k];
        clashes += weight * (y.chroma[(k+1)%12] + y.chroma[(k+11)%12] + 0.76 * y.chroma[(k+6)%12]);
        shared += weight * (y.chroma[k] + 0.4 * (y.chroma[(k+5)%12] + y.chroma[(k+7)%12]));
    }
    return std::clamp(clashes - shared, 0., 1.) * std::sqrt(x.tonal * y.tonal);
}

struct Conflict {
    double voice = 0, pitch = 0, energy = 0;
};

Conflict shape(Blend &plan, const Edge &a, const Edge &b, double cue, double fixedCenter = 0) {
    Conflict selected;
    double best = 1e10;
    for (double center : {0.5, 0.375, 0.625, 0.25, 0.75}) {
        if (fixedCenter > 0) center = fixedCenter;
        Conflict risk;
        double weights = 0, wound = 0;
        for (double t = 0.05; t < plan.duration; t += 0.1) {
            double progress = t / plan.duration;
            double weight = ramp(1. - std::abs(progress - center) * 2.6);
            const auto &x = a.at(plan.start + progress * plan.leftSpan);
            const auto &y = b.at(cue + progress * plan.rightSpan);
            double mismatch = std::abs(x.energy - y.energy) / (0.4 + x.energy + y.energy);
            risk.voice += weight * std::min(x.voice, y.voice);
            risk.pitch += weight * friction(x,y);
            risk.energy += weight * mismatch;
            // A buried lead at either side of the handoff costs more than a later instrumental.
            wound += weight * (x.voice * (progress > center) + y.voice * (progress < center));
            weights += weight;
        }
        double score = (4 * risk.voice + 2 * risk.pitch + 0.35 * risk.energy + wound)
            / weights + 0.9 * std::abs(center - 0.5);
        if (score < best) {
            best = score;
            selected = {risk.voice / weights, risk.pitch / weights, risk.energy / weights};
            plan.center = center;
        }
        if (fixedCenter > 0) break;
    }
    plan.width = std::clamp(0.8 - 0.57 * selected.voice - 0.36 * selected.pitch, 0.26, 0.8);
    return selected;
}

void bassTiming(Blend &plan, const Edge &a, const Edge &b, double cue, double head,
                double interval, double strength) {
    if (a.bass < 0.26 || b.bass < 0.26) return;
    double best = -1e5;
    for (int i = 1; i < plan.beats; ++i) {
        double t = head + i * interval;
        double fraction = t / plan.duration;
        if (fraction < 0.3 || fraction > 0.7) continue;
        double x = plan.start + fraction * plan.leftSpan;
        double y = cue + fraction * plan.rightSpan;
        double mass = std::min(a.at(x - interval).bass, b.at(y + 0.05).bass);
        double score = 0.2 * std::min(1., mass) - std::abs(fraction - plan.center)
                       - 0.06 * (a.at(x).voice + b.at(y).voice);
        if (b.barConfidence >= 0.25) {
            double phase = (y - b.strongBeat) / (4 * b.period);
            if (std::abs(phase - std::round(phase)) < 0.07) score += 0.25;
        }
        if (score > best) {
            best = score;
            plan.bassSwap = t;
        }
    }
    plan.swap = plan.bassSwap > 0;
    plan.bassDepth = strength;
}

int phaseShift(const Edge &a, const Edge &b, double final, double first, int count) {
    if (std::min(a.barConfidence,b.barConfidence) < 0.25) return 0;
    int x = int(std::round((final - a.strongBeat) / a.period));
    int y = int(std::round((first - b.strongBeat) / b.period));
    int mismatch = ((x - y - count + 1) % 4 + 4) % 4;
    return mismatch > 1 ? mismatch - 4 : mismatch;
}

struct Lead {
    const Slice *tone = nullptr;
    bool present(const Slice &s) {
        if (s.voice > 0.06) return true;
        if (s.tonal < 0.22) return false;
        if (!tone) tone = &s;
        double match = 0;
        for (int k = 0; k < 12; ++k) match += s.chroma[k] * tone->chroma[k];
        return match < 0.90;
    }
};

// Only a low, stationary bed may be shortened. Keep note changes and isolated hits.
int quietBars(const Edge &edge, double boundary, double bar, double budget, bool ending) {
    if (edge.attacks.size() < 16 || edge.slices.empty()) return 0;
    double power = 0;
    for (const auto &s : edge.slices) power += s.energy * s.energy;
    double ceiling = 0.40 * std::sqrt(power / edge.slices.size());
    Lead lead;
    const double direction = ending ? -1 : 1;
    int bars = 0;
    while (bars < 4 && (bars + 1) * bar <= budget + 0.001) {
        for (const auto &h : edge.attacks) {
            double dt = direction * (h.time - boundary);
            if (dt >= 0 && dt < (bars + 1) * bar) return bars;
        }
        for (double dt = bars * bar; dt < (bars + 1) * bar; dt += 0.0625) {
            const auto &s = edge.at(boundary + direction * dt);
            if (s.energy > ceiling || lead.present(s)) return bars;
        }
        ++bars;
    }
    return bars;
}

// Follow the deck carrying the low end through the swap and two bars beyond the mix.
double clubCost(const Blend &plan, const Edge &a, const Edge &b, double cue, double head,
                double totalB, double skipped, Conflict risk) {
    double exchange = plan.swap ? plan.bassSwap : plan.center * plan.duration;
    double interval = 60. / plan.bpm;
    Lead intro, outro;
    for (double t = 0.05; t < plan.duration; t += 0.1) {
        double p = t / plan.duration;
        if (p < plan.center - 0.23 * plan.width && intro.present(b.at(cue + p * plan.rightSpan))) return 1e9;
        if (p > plan.center + 0.23 * plan.width && outro.present(a.at(plan.start + p * plan.leftSpan))) return 1e9;
    }
    double loss = 0, before = 0, after = 0;
    int run = 0, longest = 0, measured = 0;
    for (int i = 0; i < plan.beats + 8; ++i) {
        double x = plan.start + head + i * a.period, y = cue + head + i * b.period;
        if (y >= totalB) break;
        double relative = (head + i * interval - exchange) / interval;
        bool outgoing = relative < -0.01;
        double drive = outgoing ? pickup::pulse(a, x) : pickup::pulse(b, y);
        if (relative >= -4.01 && outgoing) before += drive;
        if (!outgoing && relative < 7.99) after += drive;
        run = drive < 0.35 ? run + 1 : 0;
        longest = std::max(run, longest);
        loss += 1 - drive;
        ++measured;
    }
    if (before < 1.5 || after < 3.5) return 1e9;
    if (skipped > 0 && (!plan.swap || before < 2.5 || after < 5 || longest > 2 ||
                    measured < plan.beats + 4)) return 1e9;
    return 2. * loss / std::max(1, measured) + 0.45 * longest +
           2 * risk.voice + risk.pitch + 0.15 * risk.energy +
           0.055 * skipped + 0.01 * (32 - plan.beats);
}
}

static Blend preferred(const Edge &a, const Edge &b, double totalA, double totalB, double seconds,
                       const std::string &style, int intensity) {
    const bool blendOnly = style == "energy";
    const bool gentle = style == "natural", club = style == "dj" || blendOnly;
    double push = std::clamp(intensity, 0, 100) * 0.01;
    seconds = std::clamp(seconds, 1., 12.);
    double end = std::min(totalA, a.last + 0.16);
    double cue = std::max(0., b.first - 0.09);
    if (totalA - end > 10 || cue > 10) throw std::runtime_error("Uncertain boundary");
    double leadEnd = 0;
    const double drop = club ? outro::drop(a, end, push, &leadEnd) : 0.;
    const double runway = std::min(seconds, 5. + 3 * push);
    const double pickup = club ? outro::pickup(b, cue, 16., a.rms) : -1.;
    // Let a gentle intro build under the outgoing song instead of waiting out a fading outro.
    const double approach = std::max(.5 * runway, pickup + .65);
    const bool aligned = !blendOnly && a.period > 0 && b.period > 0 && std::min(a.certainty, b.certainty) >= .78 &&
                         std::abs(std::log(a.period / b.period)) < .053 + .03 * push;
    const auto closing = club ? outro::level(a, end - 5, 5) : outro::Level{};
    const bool strongFinish = closing.rms > .55 && (closing.hits > .35 || closing.bass > .34);
    const double exchange = drop > 0 ? drop : end - .5 * runway;
    const bool layer = (drop > 0 || strongFinish) && !aligned && pickup > .5 * runway &&
                       approach < exchange - a.first - .25 && cue + approach + .5 * runway < totalB - .25;
    const bool early = drop > 0 && (layer || (pickup >= 0 && pickup <= .5 * runway));
    const bool driven = pickup >= 0 && pickup <= .5 * runway && strongFinish;
    const bool extend = early || driven;
    double room = std::min({end - a.first - 0.25, totalB - cue - 0.25, 24.});
    if (room < 1.) throw std::runtime_error("Too little overlap");

    Blend fallback;
    if (layer) {
        const auto lock = limusic::pickup::align(a, b, end, cue, exchange, approach, leadEnd, push);
        const auto plan = limusic::pickup::crossover(a, b, lock, cue, early, push, shape);
        if (!blendOnly && plan.beats) return plan;
        fallback.layerIntro = true;
        fallback.start = double(samples(exchange - approach)) / rate;
        fallback.duration = double(samples(std::min(end, exchange + .5 * runway)) - samples(fallback.start)) / rate;
        fallback.leftSpan = fallback.rightSpan = fallback.duration;
        fallback.cue = cue;
        fallback.style = "energy blend";
        fallback.reason = early ? "outro" : "energy";
        const double center = approach / fallback.duration;
        auto conflict = shape(fallback, a, b, cue, center);
        fallback.width = std::min(fallback.width, (conflict.voice > .3 || conflict.pitch > .37 ? 1.8 : 5.) / fallback.duration);
        return fallback;
    }
    auto fade = [&](double seconds, const char *reason) {
        const double span = early ? std::min(room, 2 * (drop - a.first - .25)) : room;
        fallback.duration = std::clamp(seconds, 1., span);
        const double stop = early ? std::min(end, drop + .5 * fallback.duration) : end;
        fallback.start = double(samples(stop) - samples(fallback.duration)) / rate;
        fallback.cue = cue;
        fallback.leftSpan = fallback.rightSpan = fallback.duration;
        fallback.reason = reason;
        const double center = early ? std::clamp((drop - fallback.start) / fallback.duration, .5, .8) : 0.;
        return shape(fallback, a, b, cue, center);
    };
    bool calm = a.hits < 4 && b.hits < 4;
    double budget = (calm ? 4. : 1.65) + push * (calm ? 3. : 1.1);
    if (extend) budget = runway;
    auto risk = fade(std::min(seconds, budget * (gentle ? 0.7 : 1.)), early ? "outro" : calm ? "quiet" : "lowConfidence");
    if (early) fallback.style = "energy blend";
    if (risk.voice > .33 || (!extend && std::min(a.mids, b.mids) > .34)) {
        fade(std::min(seconds, 1.25), early ? "outro" : "vocal");
        fallback.width = 0.26;
        return fallback;
    }
    if (risk.pitch > 0.37) {
        fade(std::min(seconds, 1.5), early ? "outro" : "key");
        fallback.width = 0.32;
        return fallback;
    }
    if (extend) {
        fallback.style = "energy blend";
        fallback.width = std::min(.72, fallback.width);
    } else if (calm) fallback.style = "equal-power crossfade";
    if (blendOnly) return fallback;
    double quality = std::min(a.certainty, b.certainty);
    if (!a.period || !b.period || quality < (gentle ? 0.76 : 0.61)) return fallback;
    double leftStep = a.period, rightStep = b.period;
    if (leftStep < rightStep * 0.56) leftStep *= 2;
    if (rightStep < leftStep * 0.56) rightStep *= 2;
    double gap = std::abs(std::log(leftStep / rightStep));
    if (gap > (gentle ? 0.018 : 0.053 + 0.03 * push)) {
        if (!early) fallback.reason = "tempo";
        return fallback;
    }
    const double audibleEnd = end;
    if (early) end = drop + 4 * leftStep;
    const double last = early ? end - .001 : a.last;
    double final = a.anchor + std::floor((last - a.anchor) / leftStep) * leftStep;
    double first = b.anchor + std::ceil((cue - b.anchor - 0.002) / rightStep) * rightStep;
    double head = std::max(0., first - cue);
    double tail = end - final;
    double limit = seconds * (gentle ? 0.56 + 0.62 * push : club ? 1.55 + 2.7 * push : 1. + 1.6 * push);
    double strength = (gentle ? 0.32 : club ? 0.78 : 0.56) + push * (club ? 0.22 : 0.4);
    if (!early) fallback.reason = "gentle";
    bool search = club && quality >= 0.78 && leftStep == a.period && rightStep == b.period &&
                  a.attacks.size() >= 16 && b.attacks.size() >= 16;
    double budgetDJ = 4 + 8 * push;
    int exits = search && !early ? quietBars(a, end, 4 * leftStep, std::min(budgetDJ, 10 - totalA + end), true) : 0;
    int entries = search ? quietBars(b, cue, 4 * rightStep, std::min(budgetDJ, 10 - cue), false) : 0;
    double best = 1e9;
    Blend selected;
    for (int beats : {32,16,8}) {
        if (beats == 32 && (!club && push < 0.65 && seconds < 8)) continue;
        if (beats == 32 && (quality < 0.86 || gap > (club ? 0.038 : 0.02))) continue;
        if (beats >= 16 && (gentle || gap > 0.046 || quality < 0.73)) continue;
        bool bars = leftStep == a.period && rightStep == b.period &&
                    std::min(a.barConfidence, b.barConfidence) >= 0.25;
        int count = beats + (bars ? phaseShift(a, b, final, first, beats) : 0);
        double left = head + (count - 1) * leftStep + tail;
        double right = head + (count - 1) * rightStep + tail;
        if (std::max(left, right) > std::min(room,limit) || std::min(left, right) < 1.) continue;
        // Keep the crossover close to the last strong bar for every candidate length.
        const double stop = early ? drop + .5 * beats * leftStep : end;
        if (stop > audibleEnd) continue;
        for (int i = 0; i <= exits; ++i) for (int j = 0; j <= entries; ++j) {
            double release = stop - i * 4 * leftStep, entry = cue + j * 4 * rightStep;
            if (release - left < a.first + 0.25 || entry + right > totalB - 0.25) continue;
            Blend plan;
            plan.beats = count;
            plan.leftSpan = left;
            plan.rightSpan = right;
            plan.start = double(samples(release) - samples(left)) / rate;
            // Keep the incoming player's resume sample exact, including zero-length lead-ins.
            int resume = samples(entry) + samples(right);
            int frames = std::min(samples((left + right) * 0.5), resume);
            plan.duration = double(frames) / rate;
            plan.cue = double(resume - frames) / rate;
            auto overlap = shape(plan, a, b, entry);
            if (overlap.voice > 0.22) { if (!early) fallback.reason = "vocal"; continue; }
            if (overlap.pitch > 0.31) { if (!early) fallback.reason = "key"; continue; }
            if (overlap.energy > 0.8) { if (!early) fallback.reason = "energy"; continue; }
            plan.width *= gentle ? 0.79 : club ? 1.07 : 1.;
            double interval = (plan.duration - head - tail) / (count - 1);
            plan.bpm = 60. / interval;
            bassTiming(plan, a, b, entry, head, interval, strength);
            if (club && !plan.swap && count >= 8) {
                const auto beat = std::round((plan.center * plan.duration - head) / interval);
                plan.center = (head + std::clamp(beat, 1., count - 1.) * interval) / plan.duration;
            }
            if (early) {
                const double transfer = plan.swap ? plan.bassSwap / plan.duration : plan.center;
                const double handoff = plan.start + transfer * plan.leftSpan;
                if (handoff < leadEnd || std::abs(handoff - drop) > leftStep * 1.5) continue;
            }
            plan.reason = early ? "outro" : bars ? "phrase" : "beat";
            plan.style = plan.swap ? "bass swap" : "beatmatched crossfade";
            if (!search) return plan;
            double skipped = (stop - release) + (entry - cue);
            double cost = clubCost(plan, a, b, entry, head, totalB, skipped, overlap);
            if (cost < best) {
                best = cost;
                selected = plan;
            }
        }
    }
    return best < 1e9 ? selected : fallback;
}

static Blend basicChoice(const Edge &a, const Edge &b, double totalA, double totalB, double seconds,
             const std::string &style, int intensity, double extraTail) {
    if (style != "dj") return preferred(a, b, totalA, totalB, seconds, style, intensity);
    const auto refine = [&](const Blend &plan) {
        const double strength = .01 * std::clamp(intensity, 0, 100);
        const auto entry = pickup::strongerEntry(a, b, pickup::drive(a, b, plan, strength, shape), strength, shape);
        return house::refine(a,b,entry,totalA+extraTail,strength,shape);
    };
    // A clock recovered farther back can only drive a transition within that groove.
    Blend original;
    if (a.grooveEnd > 0) {
        Edge untimed = a;
        untimed.period = untimed.certainty = 0;
        original = preferred(untimed, b, totalA, totalB, seconds, style, intensity);
    } else {
        original = preferred(a, b, totalA, totalB, seconds, style, intensity);
        if (pickup::earlyEnough(original, totalA + extraTail)) return refine(original);
    }
    const auto alternative = pickup::earlier<Lead>(a, b, totalA, std::clamp(seconds, 1., 12.),
                                                   .01 * std::clamp(intensity, 0, 100), shape, extraTail);
    if (alternative.beats) return refine(alternative);
    if (!extraTail && seconds >= 6.) {
        const auto isolated = drums::bridge<Lead>(a,b,totalA,.01*std::clamp(intensity,0,100),shape);
        if (isolated.beats) {
            const auto candidate = refine(isolated);
            return drums::similarity(a,b,candidate) >= .50 ? candidate : isolated;
        }
    }
    return original;
}

Blend choose(const Edge &a, const Edge &b, double totalA, double totalB, double seconds,
             const std::string &style, int intensity, double extraTail) {
    auto plan = basicChoice(a,b,totalA,totalB,seconds,style,intensity,extraTail);
    if (style != "dj" || seconds < 6.) return plan;
    plan = drop::refine(a,b,plan,totalA+extraTail,.01*std::clamp(intensity,0,100),shape);
    return sections::match(a,b,plan,totalA+extraTail,shape);
}

Blend alternateCue(const Edge &a, const Edge &b, const Blend &base, double length, double intensity, int pass) {
    return refine::search(a,b,base,length,intensity,pass,shape);
}

namespace {

struct Crossover {
    double bass = 0;
    double apply(double input, double highGain, double lowGain) {
        bass += 0.015 * (input - bass);
        return input * highGain + bass * (lowGain - highGain);
    }
};

double correlation(const Audio &x, const Audio &y) {
    double xx = 1e-10, yy = 1e-10, xy = 0;
    for (size_t i = 0; i < x.size(); i += 13) {
        xx += x[i].left*x[i].left + x[i].right*x[i].right;
        yy += y[i].left*y[i].left + y[i].right*y[i].right;
        xy += x[i].left*y[i].left + x[i].right*y[i].right;
    }
    return std::clamp(xy / std::sqrt(xx * yy), 0., 1.);
}
}

Audio render(const Audio &a, const Audio &b, const Edge &x, const Edge &y, const Blend &p,
             Overlap *overlap) {
    int n = samples(p.duration);
    int cue = samples(p.cue + p.duration) - samples(p.rightSpan);
    const int prefix = p.layerIntro && p.beats ? n - samples(p.beats * 60. / p.bpm) : 0;
    const auto *clock = p.tempoRamp ? &p : nullptr;
    auto left = fit(a, samples(p.start), samples(p.leftSpan), n, prefix, clock);
    auto right = fit(b, cue, samples(p.rightSpan), n, 0, clock);
    double balance = std::clamp(std::sqrt(y.rms / x.rms), 0.8, 1.25);
    if (overlap && p.beats >= 8 && p.bpm > 0) {
        layers::Parts first, second;
        const double center = p.swap ? p.bassSwap : p.duration*p.center;
        if (overlap->loopBars)
            return layers::loop::render(left,right,a,b,x,y,p,cue,center,*overlap,friction,fit);
        const bool ai = layers::prepareStems(left,right,a,b,p,cue,center,60./p.bpm,first,second,*overlap,fit);
        if (ai && overlap->deepMix) {
            // A silent stem has a gate time too. Only protect a measured phrase.
            const int frames=int(overlap->leadSwap*rate)/layers::reply::tick;
            if (frames>=18) {
                const layers::reply::Track singer(left,first.voice,frames);
                overlap->outgoingVoiceMeasured=std::any_of(singer.lines.begin(),singer.lines.end(),
                    [](const layers::reply::Line &line) { return line.clear(); });
            }
        }
        layers::mix(left,right,first,second,ai,x,y,p,prefix,cue,correlation(left,right),friction,*overlap,fit);
        return left;
    }
    if (overlap && layers::vocalBridge(left,right,x,y,p,*overlap,friction)) {
        return left;
    }
    const double common = correlation(left, right);
    double guard = std::max(0.025, 0.096 / p.duration);
    double start = std::max(guard, p.center - 0.5 * p.width);
    double finish = std::min(1. - guard, p.center + 0.5 * p.width);
    double cutLength = p.swap ? std::clamp(26. / p.bpm, 0.13, 0.38) : 1.;
    Crossover f[4];
    layers::Meter meter;
    const double columns = double(DeckDiagram::count)/n;
    int point = 0;
    const double quarter = std::acos(0.);
    for (int i = 0; i < n; ++i) {
        double t = double(i) / (n - 1);
        double u = ramp((t - start) / (finish - start));
        double blend = 4 * u * (1 - u);
        double g1 = std::cos(u * quarter) * (1 + blend * (balance - 1));
        double g2 = std::sin(u * quarter) * (1 + blend * (1 / balance - 1));
        // Let the soft opening be audible under the outgoing record during a long pickup.
        if (p.layerIntro && t < p.center) {
            double underneath = .32 * ramp((t - guard) / std::max(.05, p.center - guard));
            g2 = std::max(g2, underneath);
        }
        double compensation = 1 / std::sqrt(1 + 2 * common * g1 * g2);
        g1 *= compensation;
        g2 *= compensation;
        // Complete the bass handoff just ahead of the chosen kick.
        double cut = ramp(1. + (t * p.duration - p.bassSwap + 0.012) / cutLength);
        double depth = p.bassDepth * ramp(2. * blend);
        double low1 = g1 + depth * (std::min(1., g1 * 1.65) * (1 - cut) - g1);
        double low2 = g2 + depth * (std::min(1., g2 * 1.65) * cut - g2);
        const double l1 = f[0].apply(left[i].left, g1, low1), l2 = f[2].apply(right[i].left, g2, low2);
        const double r1 = f[1].apply(left[i].right, g1, low1), r2 = f[3].apply(right[i].right, g2, low2);
        double l = l1 + l2, r = r1 + r2;
        // Lossy decoders can overshoot full scale even on the dry edges.
        if (u <= 0 && g2 == 0) { l = left[i].left; r = left[i].right; }
        if (u >= 1) { l = right[i].left; r = right[i].right; }
        double peak = std::max(std::abs(l), std::abs(r));
        double knee = 1. - 0.16 * blend;
        double gain = 1.;
        if (peak > knee) {
            double range = std::max(1e-10, 1. - knee);
            gain = (knee + range * std::tanh((peak - knee) / range)) / peak;
            l *= gain;
            r *= gain;
        }
        if (overlap) {
            meter.record(overlap->diagram, columns, i, (l1*l1 + r1*r1)*gain*gain, (l2*l2 + r2*r2)*gain*gain);
            // The faders follow the gain curve even through quiet passages.
            if (point<DeckDiagram::count && i*columns>=point+.5) {
                overlap->outGain[point] = g1;
                overlap->inGain[point++] = g2;
            }
        }
        left[i] = {float(l), float(r)};
    }
    if (overlap) {
        overlap->exchange = p.swap ? p.bassSwap : p.center*p.duration;
        overlap->total = meter.total * .1;
        overlap->longest = meter.longest * .1;
    }
    return left;
}
}
