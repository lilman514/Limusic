// SPDX-License-Identifier: AGPL-3.0-or-later
#include "engine.h"
#include "dj_outro.h"
#include "dj_melody.h"
#include "dj_drums.h"
#include <algorithm>
#include <cmath>
#include <complex>
#include <numbers>
#include <stdexcept>

namespace limusic {
namespace {
constexpr int step = rate / 200;
constexpr double tick = double(step) / rate;
constexpr int slicesPerSecond = 8;
constexpr int sliceFrames = rate / slicesPerSecond / step;

struct Band {
    double energy = 0, low = 0, middle = 0, center = 0;
};

std::vector<Band> bands(const Audio &sound) {
    std::vector<Band> frames(sound.size() / step);
    double bottom = 0, body = 0, top = 0;
    size_t cursor = 0;
    for (auto &frame : frames) {
        for (int j = 0; j < step; ++j) {
            const auto [l, r] = sound[cursor++];
            if (!std::isfinite(l) || !std::isfinite(r) || std::abs(l) > 16 || std::abs(r) > 16)
                throw std::runtime_error("Invalid samples");
            const double mid = (l + r) * 0.5;
            bottom += 0.019 * (mid - bottom);
            body += 0.041 * (mid - body);
            top += 0.33 * (mid - top);
            frame.energy += 0.5 * (l*l + r*r);
            frame.center += mid * mid;
            frame.low += bottom * bottom;
            frame.middle += (top - body) * (top - body);
        }
        frame.energy = std::sqrt(frame.energy / step);
        frame.center = std::sqrt(frame.center / step);
        frame.low = std::sqrt(frame.low / step);
        frame.middle = std::sqrt(frame.middle / step);
    }
    return frames;
}

// Inspect the center channel at 12 kHz. Adjacent observations share the tapered edges.
constexpr int bins = 2048;
constexpr int stride = 4;
constexpr double hz = double(rate) / stride / bins;
using Complex = std::complex<double>;
using Spectrum = std::array<double, bins / 2>;
struct Window {
    std::array<double, bins> weights;
    std::array<Complex, bins / 2> roots;
    std::array<int, bins> order{};
    Window() {
        for (int i = 0; i < bins; ++i) {
            const double angle = 2 * std::numbers::pi * i / bins;
            weights[i] = 0.5 - 0.5 * std::cos(angle);
            if (i < bins / 2) roots[i] = std::polar(1., -angle);
            order[i] = order[i >> 1] / 2 + (i & 1) * (bins / 2);
        }
    }
};

Spectrum spectrum(const Audio &audio, int center) {
    static const Window filter;
    std::array<Complex, bins> block;
    for (int i = 0; i < bins; ++i) {
        const int first = center + (i - bins / 2) * stride;
        double sum = 0;
        if (first >= 0 && first + stride <= int(audio.size())) {
            for (int j = 0; j < stride; ++j)
                sum += audio[first+j].left + audio[first+j].right;
        }
        block[filter.order[i]] = filter.weights[i] * sum;
    }
    for (int width = 2; width <= bins; width *= 2) {
        for (int i = 0; i < bins; i += width) {
            for (int j = 0; j < width / 2; ++j) {
                auto &a = block[i+j], &b = block[i+j+width/2];
                auto term = b * filter.roots[j * (bins / width)];
                b = a - term;
                a += term;
            }
        }
    }
    Spectrum power;
    for (int i = 0; i < bins / 2; ++i) power[i] = std::norm(block[i]);
    return power;
}

double unit(double value) { return std::clamp(value, 0., 1.); }

// Weight distinct harmonic peaks, ignoring sub-bass and most percussion noise.
void readPitch(Slice &slice, const Spectrum &power, double midShare, double centerShare) {
    double peaks = 0, total = 1e-16, upper = 0;
    for (int k = 19; k * hz < 2850; ++k) {
        total += power[k];
        if (power[k] <= power[k-1] || power[k] <= power[k+1]) continue;
        double floor = 0.5 * (power[k-2] + power[k+2]);
        double prominent = power[k] - 5 * floor;
        if (prominent <= 0) continue;
        double offset = 0.5 * (power[k+1] - power[k-1]) / (2*power[k] - power[k-1] - power[k+1]);
        double pitch = 69. + 12 * std::log2((k + offset) * hz / 440.);
        int note = int(std::round(pitch));
        double delta = pitch - note;
        slice.chroma[note % 12] += std::sqrt(prominent) * (1. - delta * delta);
        peaks += prominent;
        if (k * hz > 330) upper += prominent;
    }
    double sum = 0;
    for (double value : slice.chroma) sum += value * value;
    if (sum > 0) for (auto &value : slice.chroma) value /= std::sqrt(sum);
    slice.tonal = unit((peaks / total - 0.055) * 2.6) * unit(5 * slice.energy);
    // A centered, sustained harmonic line warrants space, even when it is an instrument.
    slice.voice = unit((midShare - 0.28) * 2.4) * unit((centerShare - 0.48) * 2.8)
                  * unit((upper / total) * 5.) * unit(slice.energy * 3.);
}

void characterize(Edge &edge, const Audio &audio, const std::vector<Band> &frames) {
    for (int i = 0; i < int(frames.size()); i += sliceFrames) {
        Slice s;
        double mids = 0, center = 0;
        int end = std::min(i + sliceFrames, int(frames.size()));
        for (int j = i; j < end; ++j) {
            const auto &f = frames[j];
            s.energy += f.energy * f.energy;
            s.bass += f.low * f.low;
            mids += f.middle * f.middle;
            center += f.center * f.center;
        }
        if (s.energy > 1e-12) {
            double midShare = std::sqrt(mids / s.energy);
            double centerShare = std::sqrt(center / s.energy);
            s.energy = std::sqrt(s.energy / (end - i)) / edge.rms;
            s.bass = std::sqrt(s.bass / (end - i)) / edge.rms;
            if (s.energy > 0.015)
                readPitch(s, spectrum(audio, (i + end) * step / 2), midShare, centerShare);
        }
        edge.slices.push_back(s);
    }
    double previous = 0;
    for (size_t i = 0; i < edge.slices.size(); ++i) {
        auto &s = edge.slices[i];
        double next = i + 1 < edge.slices.size() ? edge.slices[i+1].voice : 0;
        double raw = s.voice;
        s.voice = raw * (0.4 + 0.6 * std::max(previous, next)) + (1 - raw) * 0.25 * std::min(previous, next);
        previous = raw;
    }
}

void measureAccent(Edge &edge, const std::vector<Hit> &hits) {
    std::array<double, 4> accent{};
    std::array<int, 4> count{};
    for (auto h : hits) {
        int k = int(std::round((h.time - edge.anchor) / edge.period));
        if (std::abs(h.time - edge.anchor - k * edge.period) > 0.05) continue;
        int group = (k % 4 + 4) % 4;
        accent[group] += std::sqrt(h.weight);
        ++count[group];
    }
    if (*std::min_element(count.begin(), count.end()) < 3) return;
    for (int i = 0; i < 4; ++i) accent[i] /= count[i];
    int strongest = int(std::max_element(accent.begin(), accent.end()) - accent.begin());
    double loud = accent[strongest];
    accent[strongest] = 0;
    double second = *std::max_element(accent.begin(), accent.end());
    edge.barConfidence = edge.certainty * unit(2.5 * (1 - second / loud));
    double bar = 4 * edge.period;
    edge.strongBeat = std::fmod(edge.anchor + strongest * edge.period + bar, bar);
}

// Weight kick attacks over off-beat hats, then fit only the time-consistent hits.
void clockFit(Edge &edge, const std::vector<Hit> &hits) {
    edge.hits = int(hits.size());
    if (hits.size() < 12) return;
    double best = 0, period = 0, phase = 0;
    constexpr double turn = 2 * std::numbers::pi;
    double total = 0, sumSquares = 0;
    for (auto h : hits) {
        total += h.weight;
        sumSquares += h.weight * h.weight;
    }
    double effective = total * total / sumSquares;
    if (effective < 8) return;
    for (int i = 0; i <= 480; ++i) {
        double beat = 60. / (70. + i * 0.22);
        double x = 0, y = 0;
        for (auto h : hits) {
            x += h.weight * std::cos(turn * h.time / beat);
            y += h.weight * std::sin(turn * h.time / beat);
        }
        double density = (hits.back().time - hits.front().time) / (beat * (effective - 1));
        double confidence = std::hypot(x, y) / total *
                            std::min({1., 1.35 / density, 1.6 * density});
        if (confidence > best) {
            best = confidence;
            period = beat;
            phase = std::atan2(y, x) * beat / turn;
        }
    }
    edge.certainty = best;
    if (best < 0.54) return;
    double n = 0, sx = 0, sy = 0, sxx = 0, sxy = 0;
    int used = 0;
    for (auto [t, weight] : hits) {
        double k = std::round((t - phase) / period);
        if (std::abs(t - phase - k * period) > 0.05) continue;
        ++used;
        n += weight;
        sx += k * weight;
        sy += t * weight;
        sxx += k * k * weight;
        sxy += k * t * weight;
    }
    if (used < 10 || n * sxx <= sx * sx) return;
    edge.period = (n * sxy - sx * sy) / (n * sxx - sx * sx);
    edge.anchor = (sy - sx * edge.period) / n;
    measureAccent(edge, hits);
}

// Fit the recurring phase without canceling kicks against equally loud offbeats.
void clubFit(Edge &edge, double minimumSpan = 10.) {
    auto hits = edge.attacks;
    if (hits.size() < 16 || hits.back().time - hits.front().time < minimumSpan) return;
    double total = 0;
    for (auto &h : hits) {
        h.weight = std::sqrt(std::min(h.weight, 2.));
        total += h.weight;
    }
    double best = 0;
    for (int bpm = 700; bpm <= 1800; ++bpm) {
        double period = 600. / bpm;
        constexpr int bins = 32;
        std::array<double, bins> phases{};
        for (auto h : hits)
            phases[int(std::round(bins * h.time / period)) % bins] += h.weight;
        double peak = 0, phase = 0;
        for (int i = 0; i < bins; ++i) {
            double mass = phases[i] + .7 * (phases[(i+1)%bins] + phases[(i+bins-1)%bins]);
            if (mass > peak) { peak = mass; phase = i * period / bins; }
        }
        if (peak < .18 * total) continue;
        // Refine tempo and phase together, discarding syncopated attacks.
        for (double tolerance : {.055, .032}) {
            double w = 0, sx = 0, sy = 0, xx = 0, xy = 0;
            for (auto [t, weight] : hits) {
                const double k = std::round((t - phase) / period);
                if (std::abs(t - phase - k * period) > tolerance) continue;
                w += weight;
                sx += k * weight;
                sy += t * weight;
                xx += k * k * weight;
                xy += k * t * weight;
            }
            if (w * xx <= sx * sx) break;
            period = (w * xy - sx * sy) / (w * xx - sx * sx);
            phase = (sy - sx * period) / w;
        }
        if (std::abs(period * bpm - 600.) > 4.) continue;
        int aligned = 0;
        double support = 0, residual = 0;
        std::array<int, 3> sections{};
        std::array<double, 3> drift{};
        int first = 0, last = 0;
        for (size_t i = 0; i < hits.size(); ++i) {
            auto [t, weight] = hits[i];
            const double error = std::remainder(t - phase, period);
            if (std::abs(error) > .032) continue;
            const auto section = 3 * i / hits.size();
            ++sections[section];
            drift[section] += error;
            first += i < 8;
            last += i >= hits.size() - 8;
            support += weight;
            residual += error * error;
            ++aligned;
        }
        if (aligned < 14 || first < 2 || last < 2) continue;
        bool stable = true;
        for (int i = 0; i < 3; ++i)
            if (sections[i] < std::max(3, int(hits.size() / 12)) ||
                std::abs(drift[i]) > .014 * sections[i]) stable = false;
        if (!stable) continue;
        // Require more matches than a random phase at this tempo would provide.
        const double chance = .064 / period;
        const double expected = hits.size() * chance;
        const double excess = (aligned - expected) / std::sqrt(expected * (1 - chance));
        const double precision = std::sqrt(residual / aligned);
        if (excess < 5. || precision > .016) continue;
        const double share = unit((support / total - chance) / (1 - chance));
        const double coverage = unit(aligned / (1 + (hits.back().time - hits.front().time) / period));
        const double score = .50 * share + .35 * coverage + .15 * (1 - precision / .020);
        if (score <= best) continue;
        best = score;
        edge.period = period;
        edge.anchor = phase;
        edge.certainty = unit(.44 + .65 * score) * std::min(1., .65 + excess / 22.);
    }
    if (edge.period) measureAccent(edge, edge.attacks);
}

// Independently refit each half to reject a changing tempo hidden by a single average.
bool stableGroove(const Edge &fit, double seam, bool ending) {
    const double middle = .5 * (fit.attacks.front().time + fit.attacks.back().time);
    struct Half {
        double n = 0, k = 0, t = 0, kk = 0, kt = 0;
    } halves[2];
    int nearby = 0;
    double drive = 0;
    for (auto hit : fit.attacks) {
        const double k = std::round((hit.time - fit.anchor) / fit.period);
        if (std::abs(hit.time - fit.anchor - k * fit.period) > .032) continue;
        auto &part = halves[hit.time >= middle];
        ++part.n;
        part.k += k;
        part.t += hit.time;
        part.kk += k * k;
        part.kt += k * hit.time;
        const double beats = (ending ? seam - hit.time : hit.time - seam) / fit.period;
        if (beats >= -.5 && beats < 8.5) {
            ++nearby;
            drive += std::min(1., hit.weight);
        }
    }
    if (nearby < 4 || drive < 2.) return false;
    for (const auto &p : halves) {
        const double span = p.n * p.kk - p.k * p.k;
        if (p.n < 5 || span <= 0) return false;
        const double period = (p.n * p.kt - p.k * p.t) / span;
        if (std::abs(period / fit.period - 1.) > .008) return false;
    }
    return true;
}

Edge localClock(const Edge &edge, bool ending, double seam, bool earlier) {
    const double direction = ending ? -1. : 1.;
    Edge best;
    double score = 0.;
    for (double length : {20., 16., 12., 9.}) {
        for (double pad : {0., 1.5, -1.}) {
            if (earlier && pad != 0.) continue;
            Edge fit;
            for (auto hit : edge.attacks) {
                const double offset = direction * (hit.time - seam) + pad;
                if (offset >= 0 && offset < length) fit.attacks.push_back(hit);
            }
            clubFit(fit, 7.5);
            if (!fit.period || fit.certainty < .61 || !stableGroove(fit, seam, ending)) continue;
            if (!earlier && edge.period && std::abs(fit.period / edge.period - 1.) > .012) continue;
            const double span = fit.attacks.back().time - fit.attacks.front().time;
            // Do not extrapolate a short observation into a longer stretched overlap.
            if (span < 16 * fit.period) fit.certainty = std::min(fit.certainty, .72);
            else if (span < 32 * fit.period) fit.certainty = std::min(fit.certainty, .85);
            const double value = fit.certainty + .005 * span - .02 * std::abs(pad);
            if (value > score) {
                score = value;
                best = std::move(fit);
            }
        }
    }
    return best;
}

// Examine the groove at the audible boundary, not a quiet intro or a trailing breakdown.
void recoverGroove(Edge &edge, bool ending) {
    if (edge.attacks.size() < 16 || edge.certainty >= .61) return;
    double seam = ending ? outro::drop(edge, edge.last, .5) : 0.;
    if (ending && !seam) seam = edge.last;
    if (!ending) {
        const double entry = outro::pickup(edge, edge.first, 16.);
        if (entry < 0) return;
        seam = edge.first + entry;
    }
    auto best = localClock(edge, ending, seam, false);
    // A late breakdown can be several bars past the last usable kick. Keep a
    // recovered clock tied to its observed location, never extrapolate it to EOF.
    if (!best.period && ending) {
        for (double x = std::min(edge.last - 4., seam - 1.5); x >= edge.first + 8.; x -= 2.) {
            const auto before = outro::level(edge, x - 3., 3.);
            if (before.rms < .55 || before.hits < .5) continue;
            if (outro::lastLead(edge, x, edge.last, before.rms) > x + .5) break;
            best = localClock(edge, true, x, true);
            if (best.period) {
                edge.grooveEnd = x;
                break;
            }
        }
    }
    if (!best.period) return;
    edge.period = best.period;
    edge.anchor = best.anchor;
    edge.certainty = best.certainty;
    edge.barConfidence = best.barConfidence;
    edge.strongBeat = best.strongBeat;
}

std::vector<Hit> attacks(const std::vector<Band> &frames, int first, int last, double peak) {
    std::vector<Hit> hits;
    double baseline = 0, floor = 0;
    for (int i = first; i < last; ++i) {
        auto f = frames[i];
        double intensity = f.low + 0.2 * f.energy;
        double novelty = std::max(0., intensity - baseline);
        if (novelty > 3.5 * floor + 0.038 * peak) {
            double strength = novelty * (0.3 + f.low / (peak + 1e-8));
            if (hits.empty() || i * tick - hits.back().time > 0.17)
                hits.push_back({i * tick, strength});
            else if (i * tick - hits.back().time < 0.025)
                hits.back().weight = std::max(hits.back().weight, strength);
            else if (strength > 2 * hits.back().weight)
                hits.back() = {i * tick, strength};
        }
        floor += 0.034 * (novelty - floor);
        baseline += (intensity > baseline ? 0.55 : 0.08) * (intensity - baseline);
    }
    return hits;
}
}

Slice pitchAt(const Audio &deck, int frame) {
    Slice s;
    s.energy = 1.;
    readPitch(s, spectrum(deck,frame), 0., 0.);
    return s;
}

const Slice &Edge::at(double seconds) const {
    static const Slice quiet;
    double index = seconds * slicesPerSecond;
    return index >= 0 && index < double(slices.size()) ? slices[size_t(index)] : quiet;
}

Edge inspect(const Audio &audio, bool ending) {
    auto frames = bands(audio);
    double peak = 0;
    for (auto frame : frames) peak = std::max(peak, frame.energy);
    if (peak < 0.0005) throw std::runtime_error("No audible material");
    int first = 0, last = int(frames.size());
    while (frames[first].energy < peak * 0.003) ++first;
    while (frames[last - 1].energy < peak * 0.003) --last;
    Edge edge;
    edge.first = first * tick;
    edge.last = last * tick;
    if (edge.last - edge.first < 4) throw std::runtime_error("Too little material");
    edge.attacks = attacks(frames, first, last, peak);
    if (ending) first = std::max(first, last - 3600);
    else last = std::min(last, first + 3600);

    int sustained = 0;
    for (int i = first; i < last; ++i) {
        auto f = frames[i];
        edge.rms += f.energy * f.energy;
        edge.bass += f.low * f.low;
        if (f.middle > 0.12 * peak && f.middle > 0.47 * f.energy) ++sustained;
    }
    edge.mids = double(sustained) / (last - first);
    edge.bass = std::sqrt(edge.bass / edge.rms);
    edge.rms = std::sqrt(edge.rms / (last - first));
    if (edge.rms < 1e-6) throw std::runtime_error("No active signal");
    characterize(edge, audio, frames);
    clockFit(edge, attacks(frames, first, last, peak));
    return edge;
}

Edge clubClock(const Edge &edge, bool ending) {
    if (edge.attacks.empty()) return edge;
    std::vector<double> weights;
    for (auto h : edge.attacks) weights.push_back(h.weight);
    std::sort(weights.begin(), weights.end());
    double typical = weights[weights.size() * 3 / 4];
    Edge result;
    for (auto h : edge.attacks)
        if (h.weight >= 0.12 * typical) result.attacks.push_back({h.time, h.weight / typical});

    clubFit(result);
    Edge selected = edge;
    selected.period = result.period;
    selected.anchor = result.anchor;
    selected.certainty = result.certainty;
    selected.strongBeat = result.strongBeat;
    selected.barConfidence = result.barConfidence;
    selected.attacks = std::move(result.attacks);
    recoverGroove(selected, ending);
    return selected;
}

Edge danceClock(const Audio &sound, const Edge &edge, bool ending) {
    return drums::analyze(sound, melody::detect(sound, clubClock(edge, ending), ending, spectrum, hz), ending);
}
}
