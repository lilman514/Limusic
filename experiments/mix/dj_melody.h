// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "engine.h"
#include <algorithm>
#include <cmath>
#include <numeric>

namespace limusic::melody {
constexpr int fps = 50;
using Notes = std::array<double, 56>;

// Detect a new pitch even when the volume is constant and the bass is silent.
template<class Spectrum>
std::vector<double> changes(const Audio &audio, Spectrum spectrum, double hz) {
    std::vector<double> flux;
    Notes last{}, prior{};
    static const auto groups = [hz] {
        std::vector<int> index;
        for (int k = 0; k * hz < 3200; ++k)
            index.push_back(k * hz < 140 ? -1 : int(std::round(12 * std::log2(k * hz / 140.))));
        return index;
    }();
    for (int at = 0; at < int(audio.size()); at += rate / fps) {
        const auto frame = spectrum(audio, at);
        Notes notes{};
        for (size_t k = 0; k < groups.size(); ++k)
            if (groups[k] >= 0) notes[groups[k]] += frame[k];
        double level = std::accumulate(notes.begin(), notes.end(), 0.);
        double delta = 0;
        for (int i = 0; i < int(notes.size()); ++i) {
            notes[i] = std::sqrt(notes[i]);
            const double old = std::max({prior[i], i ? .65 * prior[i-1] : 0.,
                                          i+1 < int(notes.size()) ? .65 * prior[i+1] : 0.});
            const double up = std::max(0., notes[i] - old);
            delta += up * up;
        }
        flux.push_back(std::sqrt(delta) / (1. + std::pow(level, .25)));
        prior = last;
        last = notes;
    }
    return flux;
}

inline std::vector<Hit> onsets(const std::vector<double> &flux, const Edge &edge) {
    std::vector<Hit> hits;
    auto values = flux;
    auto typical = values.begin() + values.size() * 3 / 4;
    std::nth_element(values.begin(), typical, values.end());
    for (int i = 10; i + 10 < int(flux.size()); ++i) {
        const double v = flux[i];
        if (v < .5 * *typical || v <= 1e-6 || v < flux[i-1] || v <= flux[i+1]) continue;
        const double base = std::accumulate(flux.begin() + i - 10, flux.begin() + i + 11, 0.) / 21.;
        if (v < base * 1.38) continue;
        const double shift = .5 * (flux[i+1] - flux[i-1]) / (2*v - flux[i+1] - flux[i-1]);
        const double t = (i + shift - 1.) / fps;
        if (edge.at(t).energy < .08) continue;
        Hit h{t, v - base};
        if (hits.empty() || t - hits.back().time > .145) hits.push_back(h);
        else if (h.weight > hits.back().weight) hits.back() = h;
    }
    return hits;
}

// A recurring phrase should also line up one, two or four bars away.
inline bool repeats(const std::vector<double> &flux, const Edge &grid) {
    for (int beats : {4, 8, 16}) {
        const int lag = int(std::round(beats * grid.period * fps));
        if (lag <= 0 || 3 * lag > int(flux.size())) continue;
        int good = 0;
        for (int part = 0; part < 3; ++part) {
            const int span = (int(flux.size()) - lag) / 3;
            double a = 0, b = 0, aa = 0, bb = 0, ab = 0;
            for (int i = part * span; i < (part+1) * span; ++i) {
                double x = flux[i], y = flux[i+lag];
                a += x; b += y; aa += x*x; bb += y*y; ab += x*y;
            }
            const double denom = std::max(0., (span*aa-a*a)*(span*bb-b*b));
            if (denom > 1e-6 && span*ab-a*b > .24 * std::sqrt(denom)) ++good;
        }
        if (good >= 2) return true;
    }
    return false;
}

template<class Spectrum>
Edge detect(const Audio &audio, Edge edge, bool ending, Spectrum spectrum, double hz) {
    if (edge.period > 0 && edge.certainty >= .61) return edge;
    const auto flux = changes(audio, spectrum, hz);
    Edge tonal = edge;
    tonal.attacks = onsets(flux, edge);
    if (tonal.attacks.size() < 16) return edge;
    tonal.period = tonal.certainty = tonal.grooveEnd = 0.;
    tonal.hits = int(tonal.attacks.size());
    auto fit = clubClock(tonal, ending);
    if (!fit.period || fit.certainty < .61 || !repeats(flux, fit)) return edge;
    fit.melodic = true;
    return fit;
}
} // namespace limusic::melody
