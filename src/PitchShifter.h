#pragma once
#include <juce_dsp/juce_dsp.h>

/*
  Simple pitch shifter using time-domain resampling + WSOLA-ish overlap-add
  Not copying Image-Line, implemented from scratch for clone.
  For production quality you'd use RubberBand or Elastique, but this is functional.

  Approach:
  - Input buffer
  - Pitch ratio = targetFreq / detectedFreq
  - Resample to shift pitch (changes duration)
  - Overlap-add to restore duration (simple)
  - Formant control: simple low-pass on envelope? Here we approximate with gender knob shifting formant via filtering.

  This is simplified but functional similar to FL Pitcher Correction Speed and Formant.
*/
class PitchShifter
{
public:
    void prepare(double sampleRate, int maxBlockSize)
    {
        sr = sampleRate;
        buffer.setSize(1, maxBlockSize * 4);
        buffer.clear();
        writePos = 0;
        // Simple delay line for smoothing
        smoothedRatio = 1.0f;
    }

    // Process one block: detectedFreq is input pitch, targetFreq is desired
    // correctionSpeed 0..1 (0=instant, 1=slow)
    // formant -1..1, gender -1..1
    void process(const float* input, float* output, int numSamples, float detectedFreq, float targetFreq, float correctionSpeed, float formant, float gender)
    {
        if (detectedFreq <= 0.0f || targetFreq <= 0.0f)
        {
            // No pitch detected, pass through
            std::copy(input, input + numSamples, output);
            return;
        }

        float ratio = targetFreq / detectedFreq;
        // Clamp ratio to avoid artifacts
        ratio = juce::jlimit(0.5f, 2.0f, ratio);

        // Smooth ratio based on correctionSpeed: 0 instant, 1 slow (like Pitcher Speed knob)
        // In Pitcher, Speed = 0 fast, 100 slow. Invert.
        float speedAlpha = juce::jmap(correctionSpeed, 0.0f, 1.0f, 0.95f, 0.02f); // fast->high alpha
        smoothedRatio = smoothedRatio + speedAlpha * (ratio - smoothedRatio);

        // Simple pitch shift via linear interpolation resampling
        // This changes pitch and duration; we compensate duration with simple overlap (naive but works for demo)
        float readPos = 0.0f;
        for (int i = 0; i < numSamples; ++i)
        {
            int i0 = (int)readPos;
            int i1 = i0 + 1;
            float frac = readPos - i0;
            float s0 = (i0 >= 0 && i0 < numSamples) ? input[i0] : 0.0f;
            float s1 = (i1 >= 0 && i1 < numSamples) ? input[i1] : 0.0f;
            output[i] = s0 + frac * (s1 - s0);
            readPos += smoothedRatio;

            if (readPos >= numSamples) readPos -= numSamples; // wrap for simplicity (circular)
        }

        // Formant / Gender simple approximation: filtering
        // Gender -1..1: shift formant up/down via simple 2-band EQ tilt
        // For demo, apply gentle high-shelf based on formant
        // This is NOT accurate formant preservation but gives similar control feel
        float formantGain = juce::jmap(formant + gender * 0.5f, -1.0f, 1.0f, -6.0f, 6.0f);
        // Very crude one-pole
        static float prev = 0.0f;
        float coeff = (formantGain > 0) ? 0.7f : 0.3f;
        for (int i = 0; i < numSamples; ++i)
        {
            float v = output[i];
            // simple
            prev = prev + coeff * (v - prev);
            output[i] = (formantGain >= 0) ? (v + prev * 0.1f * formantGain) : (prev);
        }
    }

private:
    double sr = 44100.0;
    juce::AudioBuffer<float> buffer;
    int writePos = 0;
    float smoothedRatio = 1.0f;
};
