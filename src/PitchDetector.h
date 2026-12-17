#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <vector>
#include <cmath>

/*
  YIN pitch detection - simplified implementation from scratch
  Based on de Cheveigné et al. 2002, not copied from Image-Line.
  Input: mono buffer, sampleRate
  Output: frequency Hz or 0 if unvoiced
*/
class PitchDetector
{
public:
    PitchDetector() {}

    void prepare(double sampleRate_, int maxBlockSize)
    {
        sampleRate = sampleRate_;
        yinBuffer.resize(maxBlockSize / 2);
        threshold = 0.15f;
    }

    float detect(const float* buffer, int numSamples)
    {
        if (numSamples < 2) return 0.0f;
        int tauMax = juce::jmin(numSamples / 2, (int)yinBuffer.size() - 1);
        if (tauMax < 2) return 0.0f;

        // Step 1: difference function
        for (int tau = 0; tau < tauMax; ++tau) yinBuffer[tau] = 0.0f;

        for (int tau = 1; tau < tauMax; ++tau)
        {
            float sum = 0.0f;
            for (int j = 0; j < tauMax - tau; ++j)
            {
                float diff = buffer[j] - buffer[j + tau];
                sum += diff * diff;
            }
            yinBuffer[tau] = sum;
        }

        // Step 2: cumulative mean normalized difference
        float runningSum = 0.0f;
        yinBuffer[0] = 1.0f;
        for (int tau = 1; tau < tauMax; ++tau)
        {
            runningSum += yinBuffer[tau];
            if (runningSum != 0)
                yinBuffer[tau] *= tau / runningSum;
            else
                yinBuffer[tau] = 1.0f;
        }

        // Step 3: absolute threshold
        int tauEstimate = -1;
        for (int tau = 2; tau < tauMax; ++tau)
        {
            if (yinBuffer[tau] < threshold)
            {
                // Find local minimum
                while (tau + 1 < tauMax && yinBuffer[tau + 1] < yinBuffer[tau])
                    ++tau;
                tauEstimate = tau;
                break;
            }
        }

        if (tauEstimate == -1) return 0.0f; // unvoiced

        // Step 4: parabolic interpolation for better precision
        float betterTau = (float)tauEstimate;
        if (tauEstimate > 0 && tauEstimate < tauMax - 1)
        {
            float s0 = yinBuffer[tauEstimate - 1];
            float s1 = yinBuffer[tauEstimate];
            float s2 = yinBuffer[tauEstimate + 1];
            float denom = (s0 + s2 - 2.0f * s1);
            if (std::abs(denom) > 1e-6f)
                betterTau = tauEstimate + (s0 - s2) / (2.0f * denom);
        }

        float freq = (float)sampleRate / betterTau;
        if (freq < 50.0f || freq > 1000.0f) return 0.0f;
        return freq;
    }

    void setThreshold(float t) { threshold = juce::jlimit(0.05f, 0.5f, t); }

private:
    double sampleRate = 44100.0;
    std::vector<float> yinBuffer;
    float threshold = 0.15f;
};
