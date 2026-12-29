// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "engine.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <numbers>

namespace limusic::layers {
// Soft harmonic/percussive separation on the transition only. Pack L+iR in
// one transform and use a shared real mask to preserve the stereo image.
constexpr int size = 2048, hop = size / 4;
using Complex = std::complex<float>;
using Block = std::array<Complex, size>;
using Power = std::array<float, size / 2 + 1>;

template<int size>
struct FFT {
    std::array<int, size> order{};
    std::array<float, size> window{};
    std::array<Complex, size / 2> roots{};
    FFT() {
        for (int i = 0; i < size; ++i) {
            const double angle = i * 2. * std::numbers::pi / size;
            order[i] = order[i / 2] / 2 + (i & 1) * (size / 2);
            window[i] = float(.5 - .5 * std::cos(angle));
            if (i < size / 2) roots[i] = std::polar(1.f, float(-angle));
        }
    }
    void run(std::array<Complex,size> &b, bool inverse = false) const {
        if (inverse) for (auto &v : b) v = std::conj(v);
        for (int i = 0; i < size; ++i)
            if (order[i] > i) std::swap(b[i], b[order[i]]);
        for (int n = 2; n <= size; n *= 2) {
            for (int i = 0; i < size; i += n) {
                for (int j = 0; j < n / 2; ++j) {
                    auto &lo = b[i + j], &hi = b[i + j + n / 2];
                    const auto term = hi * roots[j * (size / n)];
                    hi = lo - term;
                    lo += term;
                }
            }
        }
    }
};

template<int N, class Value>
float median(Value value) {
    std::array<float, N> values;
    for (int i = 0; i < N; ++i) values[i] = value(i - N / 2);
    std::nth_element(values.begin(), values.begin() + N / 2, values.end());
    return values[N / 2];
}

// Estimate the shared lead in the harmonic residual. A centered, moving line is
// favored over a wide backing track or a repeating riff. This is not a pure vocal.
inline Audio separate(const Audio &source, double beat, std::vector<float> &lead) {
    static const FFT<size> fft;
    const int count = int(source.size());
    const int frames = (count + hop - 1) / hop + 3;
    Audio out(count);
    lead.assign(count, 0.f);
    Block block, centerBand{};
    // Keep one compact reference spectrum per beat for the repeating backing.
    const int period = std::max(1,int(std::round(beat*rate/hop)));
    std::vector<std::array<float,256>> reference(frames);
    const auto read = [&](int frame) {
        const int start = (frame - 3) * hop;
        for (int i = 0; i < size; ++i) {
            const int k = start + i;
            const auto s = k >= 0 && k < count ? source[k] : Stereo{};
            block[i] = Complex(s.left, s.right) * fft.window[i];
        }
        fft.run(block);
    };
    for (int frame=0; frame<frames; ++frame) {
        read(frame);
        for (int k=1; k<256; ++k)
            reference[frame][k] = std::norm(block[k])+std::norm(block[size-k]);
    }
    std::array<Power, 13> band{};
    for (int t = 0; t < frames + 6; ++t) {
        if (t < frames) {
            read(t);
            for (int k = 0; k <= size / 2; ++k)
                band[t % 13][k] = std::norm(block[k]) + std::norm(block[(size - k) % size]);
        }
        if (t < 6) continue;
        const int center = t - 6;
        const auto &power = band[center % 13];
        read(center);
        centerBand.fill({});
        for (int k = 0; k <= size / 2; ++k) {
            const float sustained = median<13>([&](int d) {
                return band[std::clamp(center + d, 0, frames - 1) % 13][k];
            });
            const float transient = median<9>([&](int d) {
                return power[std::clamp(k + d, 0, size / 2)];
            });
            const float mask = transient / (transient + 1.35f * sustained + 1.e-15f);
            if (k >= 5 && k < 256) {
                const auto left = .5f*(block[k]+std::conj(block[size-k]));
                const auto right = Complex(0.f,-.5f)*(block[k]-std::conj(block[size-k]));
                const auto mid = .5f*(left+right);
                const float share = 4.f*std::norm(mid)/(power[k]+1.e-12f);
                const float spatial = std::clamp((share-.58f)/.36f,0.f,1.f);
                const float backing = median<5>([&](int i) {
                    return reference[std::clamp(center+i*period,0,frames-1)][k];
                });
                const float movement = power[k]/(power[k]+.95f*backing+1.e-12f);
                const float range = std::min({1.f,(k-4)*.25f,(256-k)*.018f});
                const float focus = range*spatial*(.38f+.62f*movement)*(1.f-mask);
                centerBand[k] = mid*focus;
                centerBand[size-k] = std::conj(centerBand[k]);
            }
            block[k] *= mask;
            if (k && k < size / 2) block[size - k] *= mask;
        }
        fft.run(block, true);
        fft.run(centerBand, true);
        const int start = (center - 3) * hop;
        // The four squared Hann windows sum to 1.5. Complete the inverse conjugate here.
        for (int i = std::max(0, -start); i < std::min(size, count - start); ++i) {
            const auto v = block[i] * (fft.window[i] / (1.5f * size));
            lead[start + i] += centerBand[i].real() * fft.window[i] / (1.5f * size);
            out[start + i].left += v.real();
            out[start + i].right -= v.imag();
        }
    }
    return out;
}
} // namespace limusic::layers
