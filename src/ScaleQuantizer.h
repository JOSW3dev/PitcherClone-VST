#pragma once
#include <juce_core/juce_core.h>
#include <array>
#include <cmath>
#include <algorithm>

// Clean-room scale logic matching the observable Pitcher behaviour:
// - a piano of 12 pitch classes; disabled classes are never chosen as targets
// - correction snaps to the nearest enabled note (in cents), across octaves
// - Reference A (pitchRef) sets the tuning system
class ScaleQuantizer
{
public:
    void setNoteEnabled(int pitchClass, bool enabled)
    {
        if (pitchClass >= 0 && pitchClass < 12)
            noteEnabled[(size_t)pitchClass] = enabled;
    }

    bool isNoteEnabled(int pitchClass) const
    {
        return pitchClass >= 0 && pitchClass < 12 && noteEnabled[(size_t)pitchClass];
    }

    bool anyEnabled() const
    {
        for (bool b : noteEnabled)
            if (b) return true;
        return false;
    }

    static float freqToMidi(float freqHz, float refA)
    {
        if (freqHz <= 0.0f || refA <= 0.0f) return 0.0f;
        return 69.0f + 12.0f * std::log2(freqHz / refA);
    }

    static float midiToFreq(float midiNote, float refA)
    {
        return refA * std::pow(2.0f, (midiNote - 69.0f) / 12.0f);
    }

    static int pitchClassOfMidi(float midiNote)
    {
        const int m = (int)std::floor(midiNote + 0.5f);
        int pc = m % 12;
        return pc < 0 ? pc + 12 : pc;
    }

    // Nearest enabled midi note (integer). Falls back to nearest midi if all disabled.
    int snapMidi(float midiNote) const
    {
        const int centre = (int)std::floor(midiNote + 0.5f);
        int best = centre;
        float bestDist = 1e9f;
        for (int cand = centre - 24; cand <= centre + 24; ++cand)
        {
            int pc = ((cand % 12) + 12) % 12;
            if (!noteEnabled[(size_t)pc])
                continue;
            const float d = std::abs((float)cand - midiNote);
            if (d < bestDist)
            {
                bestDist = d;
                best = cand;
            }
        }
        return best;
    }

    float quantizeToFreq(float freqHz, float refA) const
    {
        if (freqHz <= 0.0f) return freqHz;
        const float midi = freqToMidi(freqHz, refA);
        return midiToFreq((float)snapMidi(midi), refA);
    }

    // Harmony target: transpose the (already corrected) note by intervalSt, then
    // re-snap to the enabled scale so harmonies stay in key, like a scale-aware harmonizer.
    float harmonizeMidi(float correctedMidi, int intervalSt) const
    {
        return (float)snapMidi(correctedMidi + (float)intervalSt);
    }

    static const char* pitchClassName(int pc)
    {
        static const char* names[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        return names[((pc % 12) + 12) % 12];
    }

    static juce::String midiNoteName(float midiNote)
    {
        const int m = (int)std::floor(midiNote + 0.5f);
        const int pc = ((m % 12) + 12) % 12;
        const int octave = (m / 12) - 1;
        return juce::String(pitchClassName(pc)) + juce::String(octave);
    }

private:
    std::array<bool, 12> noteEnabled { true, true, true, true, true, true, true, true, true, true, true, true };
};
