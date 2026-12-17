#pragma once
#include <cmath>
#include <array>

/*
  Scale quantizer similar to FL Pitcher key bypass logic
  Keys: C, C#, D, D#, E, F, F#, G, G#, A, A#, B
  If bypass = true, that pitch class is skipped (not used as target)
  Reference: A4 freq adjustable (Note *A* Freq)
*/
class ScaleQuantizer
{
public:
    ScaleQuantizer()
    {
        keyBypass.fill(false);
        // By default all keys enabled (no bypass)
    }

    void setKeyBypass(int pitchClass, bool bypass)
    {
        if (pitchClass >=0 && pitchClass <12) keyBypass[pitchClass] = bypass;
    }

    bool getKeyBypass(int pc) const { return keyBypass[pc]; }

    void setReferenceAFreq(float freq) { refAFreq = freq; }
    float getReferenceAFreq() const { return refAFreq; }

    // freq -> nearest allowed midi note considering bypass
    float quantize(float freqHz) const
    {
        if (freqHz <= 0.0f) return freqHz;
        float midi = 69.0f + 12.0f * std::log2(freqHz / refAFreq);
        int midiRound = (int)std::round(midi);

        // Find nearest allowed
        for (int offset = 0; offset <= 6; ++offset)
        {
            for (int sign = -1; sign <= 1; sign += 2)
            {
                if (offset == 0 && sign == -1) continue;
                int candidate = midiRound + sign * offset;
                if (offset == 0) candidate = midiRound;
                int pc = ((candidate % 12) + 12) % 12;
                if (!keyBypass[pc])
                {
                    // Return freq of candidate
                    return refAFreq * std::pow(2.0f, (candidate - 69) / 12.0f);
                }
                if (offset == 0) break;
            }
        }
        // If all bypassed, return original
        return freqHz;
    }

    // Convert freq to note name for UI
    static const char* pitchClassName(int pc)
    {
        static const char* names[12] = {"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"};
        return names[pc % 12];
    }

private:
    std::array<bool,12> keyBypass;
    float refAFreq = 440.0f;
};
