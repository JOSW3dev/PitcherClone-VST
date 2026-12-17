#pragma once
#include <juce_core/juce_core.h>
#include <vector>
#include <complex>
#include <cmath>
#include <algorithm>

// Clean-room pitch detector: FFT-based autocorrelation (no code copied from FL Studio).
// Window is 2048 samples; lag range corresponds to ~40 Hz .. 1200 Hz.
class PitchDetector
{
public:
    struct Result
    {
        float frequency = 0.0f; // Hz, 0 if unvoiced
        float clarity = 0.0f;   // normalized autocorrelation peak, 0..1
        bool voiced = false;
        float rms = 0.0f;
    };

    void prepare(double sampleRateIn)
    {
        sampleRate = sampleRateIn;
        fftBuffer.assign(fftsize, {});
        powerBuffer.assign(fftsize, 0.0f);
    }

    Result detectWindow(const float* samples, int windowSize)
    {
        Result result;
        if (samples == nullptr || windowSize < 256 || sampleRate <= 0)
            return result;

        double sumSq = 0.0;
        for (int i = 0; i < windowSize; ++i)
            sumSq += (double)samples[i] * (double)samples[i];
        result.rms = (float)std::sqrt(sumSq / (double)windowSize);

        // Gate absolutely silent / near-silent input.
        if (result.rms < 0.0015f)
            return result;

        const int N = windowSize;
        std::fill(fftBuffer.begin(), fftBuffer.end(), std::complex<float>(0.0f, 0.0f));
        const double twoPi = 6.2831853071795864769;
        for (int i = 0; i < N; ++i)
        {
            const double w = 0.5 - 0.5 * std::cos(twoPi * (double)i / (double)(N - 1));
            fftBuffer[(size_t)i] = std::complex<float>((float)((double)samples[i] * w), 0.0f);
        }

        fft(fftBuffer, false);

        for (int i = 0; i < fftsize; ++i)
        {
            const float re = fftBuffer[(size_t)i].real();
            const float im = fftBuffer[(size_t)i].imag();
            powerBuffer[(size_t)i] = re * re + im * im;
            fftBuffer[(size_t)i] = std::complex<float>(powerBuffer[(size_t)i], 0.0f);
        }

        fft(fftBuffer, true); // inverse: real part is circular autocorrelation

        const float acf0 = fftBuffer[0].real() / (float)fftsize;
        if (!(acf0 > 0.0f) || !std::isfinite(acf0))
            return result;

        auto normAcf = [&](int tau) -> float
        {
            const float v = fftBuffer[(size_t)tau].real() / (float)fftsize;
            const float denom = acf0 * (float)(N - tau) / (float)N;
            return denom > 0.0f ? v / denom : 0.0f;
        };

        const int minTau = juce::jmax(2, (int)std::floor(sampleRate / 1200.0));
        const int maxTau = juce::jmin(N - 2, (int)std::ceil(sampleRate / 40.0));

        float globalMax = -1.0f;
        int globalTau = -1;
        for (int tau = minTau; tau <= maxTau; ++tau)
        {
            const float v = normAcf(tau);
            if (v > globalMax)
            {
                globalMax = v;
                globalTau = tau;
            }
        }

        if (globalTau < 0 || globalMax < 0.55f)
            return result;

        // Octave-error guard: pick the earliest strong local peak (>=92% of global max).
        int chosenTau = globalTau;
        const float threshold = juce::jmax(0.55f, 0.92f * globalMax);
        for (int tau = minTau + 1; tau < maxTau; ++tau)
        {
            const float v = normAcf(tau);
            if (v >= threshold && v >= normAcf(tau - 1) && v >= normAcf(tau + 1))
            {
                chosenTau = tau;
                break;
            }
        }

        // Parabolic interpolation around the chosen lag.
        float betterTau = (float)chosenTau;
        if (chosenTau > minTau && chosenTau < maxTau)
        {
            const float s0 = normAcf(chosenTau - 1);
            const float s1 = normAcf(chosenTau);
            const float s2 = normAcf(chosenTau + 1);
            const float denom = s0 + s2 - 2.0f * s1;
            if (std::abs(denom) > 1e-9f)
                betterTau = (float)chosenTau + 0.5f * (s0 - s2) / denom;
        }

        if (!(betterTau > 1.0f))
            return result;

        const float freq = (float)(sampleRate / (double)betterTau);
        if (freq < 40.0f || freq > 1200.0f || !std::isfinite(freq))
            return result;

        result.frequency = freq;
        result.clarity = juce::jlimit(0.0f, 1.0f, normAcf(chosenTau));
        result.voiced = result.clarity >= 0.55f;
        if (!result.voiced)
            result.frequency = 0.0f;
        return result;
    }

private:
    static constexpr int fftOrder = 12;          // 4096
    static constexpr int fftsize = 1 << fftOrder;

    static void fft(std::vector<std::complex<float>>& a, bool inverse)
    {
        const int n = (int)a.size();
        for (int i = 1, j = 0; i < n; ++i)
        {
            int bit = n >> 1;
            for (; (j & bit) != 0; bit >>= 1)
                j ^= bit;
            j ^= bit;
            if (i < j)
                std::swap(a[(size_t)i], a[(size_t)j]);
        }

        const double twoPi = 6.2831853071795864769;
        for (int len = 2; len <= n; len <<= 1)
        {
            const double angle = twoPi / (double)len * (inverse ? 1.0 : -1.0);
            const std::complex<float> wlen((float)std::cos(angle), (float)std::sin(angle));
            for (int i = 0; i < n; i += len)
            {
                std::complex<float> w(1.0f, 0.0f);
                for (int j = 0; j < len / 2; ++j)
                {
                    const std::complex<float> u = a[(size_t)(i + j)];
                    const std::complex<float> v = a[(size_t)(i + j + len / 2)] * w;
                    a[(size_t)(i + j)] = u + v;
                    a[(size_t)(i + j + len / 2)] = u - v;
                    w *= wlen;
                }
            }
        }

        if (inverse)
        {
            for (auto& x : a)
                x /= (float)n;
        }
    }

    double sampleRate = 44100.0;
    std::vector<std::complex<float>> fftBuffer;
    std::vector<float> powerBuffer;
};
