#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_core/juce_core.h>
#include <vector>
#include <deque>
#include <array>
#include <cmath>
#include <algorithm>
#include <cstring>
#include "PitchDetector.h"
#include "ScaleQuantizer.h"

// Clean-room TD-PSOLA pitch corrector with formant-preserving grains.
// Observable behaviour modelled on FL Pitcher: monophonic analysis, scale
// quantisation on a piano of enabled notes, correction-speed smoothing in
// the cents domain, fine tune / reference-A tuning, formant + gender
// (grain resample factor), octave shift, MIDI-target mode and a second
// scale-aware harmony voice panned by the Pan knob.
// No code or artwork is copied from Image-Line.
class PitchCorrector
{
public:
    struct Params
    {
        float correctionSpeed = 50.0f;   // 0..100, 100 = hard/instant
        float fineTuneCents = 0.0f;      // -100..+100
        float pitchRefA = 440.0f;        // reference A frequency
        float formantSemitones = 0.0f;   // -12..+12, grain envelope shift
        float gender = 0.0f;             // -100..+100 -> extra formant shift
        int octaveShift = 0;             // -2..+2
        bool midiMode = false;
        float midiFreq = 0.0f;           // >0 when a MIDI note is held
        bool harmonize = false;
        int harmonyIntervalSt = 7;       // semitones above corrected note, re-snapped to scale
        float harmonyPan = 0.0f;         // -100..+100
        float harmonyMix = 0.45f;        // 0..1
        float wetMix = 1.0f;             // 0..1
        bool bypass = false;
        std::array<bool, 12> noteEnabled {};
    };

    struct HistoryPoint
    {
        float detectedMidi = 0.0f;
        float correctedMidi = 0.0f;
        bool voiced = false;
    };

    // Configurable latency (processor Latency mode): 1024 / 2048 / 4096 samples.
    // Default 1024 = ~21 ms @ 48 kHz, ~11 ms @ 96 kHz - realtime-suitable for
    // recording. Larger modes only improve very low-pitch detection. All
    // analysis/synthesis horizons below are derived from the active latency.
    static constexpr int64_t defaultLatencySamples = 1024;
    static constexpr int64_t hopSamples = 256;
    static constexpr int windowSamples = 2048;

    void prepare(double sampleRateIn, int /*maxBlockSize*/, int64_t latencyIn = defaultLatencySamples)
    {
        latencyCur = juce::jlimit<int64_t>(256, 16384, (latencyIn / hopSamples) * hopSamples);
        if (latencyCur < hopSamples)
            latencyCur = defaultLatencySamples;
        sampleRate = sampleRateIn;
        detector.prepare(sampleRate);
        for (int ch = 0; ch < 2; ++ch)
        {
            std::fill(inRing[ch].begin(), inRing[ch].end(), 0.0f);
            std::fill(outRing[ch].begin(), outRing[ch].end(), 0.0f);
            std::fill(winRing[ch].begin(), winRing[ch].end(), 0.0f);
            std::fill(harmRing[ch].begin(), harmRing[ch].end(), 0.0f);
            std::fill(harmWinRing[ch].begin(), harmWinRing[ch].end(), 0.0f);
        }
        totalWritten = 0;
        outReadAbs = -latencyCur;
        synthAbs = outReadAbs;
        harmSynthAbs = outReadAbs;
        framePosAbs = alignDown(outReadAbs, hopSamples);
        pulses.clear();
        lastPulseAbs = (double)outReadAbs;
        pulses.push_back(lastPulseAbs);
        correctedMidiState = 0.0f;
        correctedInit = false;
        medianBuffer.clear();
        history.clear();
        latestDetectedFreq = 0.0f;
        latestCorrectedFreq = 0.0f;
        latestDetectedMidi = 0.0f;
        latestCorrectedMidi = 0.0f;
        latestVoiced = false;
    }

    void process(juce::AudioBuffer<float>& buffer, const Params& p)
    {
        currentParams = p;
        const int numCh = juce::jmin(2, buffer.getNumChannels());
        const int numSamples = buffer.getNumSamples();
        if (numSamples <= 0 || numCh <= 0)
            return;

        // 1) ingest into delay rings
        for (int i = 0; i < numSamples; ++i)
        {
            const int64_t absPos = totalWritten + i;
            for (int ch = 0; ch < numCh; ++ch)
                inRing[ch][ringIndex(absPos)] = buffer.getReadPointer(ch)[i];
        }
        totalWritten += numSamples;

        const int64_t outStart = outReadAbs;
        const int64_t outEnd = outStart + numSamples;

        // 2) analysis frames up to a latency-derived horizon. Analysis windows
        // that extend past the newest written sample are zero-padded in
        // computeFramesUpTo (see there), so low-latency modes stay safe.
        const int64_t horizon = latencyCur / 2;
        computeFramesUpTo(outEnd + horizon);
        ensurePulsesUpTo((double)outEnd + (double)latencyCur);

        // 3) PSOLA grains (main voice)
        const double formantRatio = formantFactor(p);
        while (synthAbs < (double)outEnd + (double)horizon)
        {
            const Frame f = frameFor(synthAbs);
            const double sourcePulse = nearestPulse(synthAbs);
            const Frame pf = frameFor(sourcePulse);
            const double periodIn = periodForFrame(pf);
            const double periodOut = (f.voiced && f.correctedFreq > 0.0f)
                                         ? juce::jlimit(16.0, 4096.0, sampleRate / (double)f.correctedFreq)
                                         : 256.0;
            addGrain(buffer.getNumChannels(), synthAbs, sourcePulse, periodIn, formantRatio, false);
            synthAbs += periodOut;
            if (synthAbs > (double)totalWritten) break; // safety
        }

        // 3b) harmony voice
        if (p.harmonize)
        {
            if (harmSynthAbs < synthAbs - 8192.0 || harmSynthAbs > synthAbs + 8192.0)
                harmSynthAbs = synthAbs;
            while (harmSynthAbs < (double)outEnd + (double)horizon)
            {
                const Frame f = frameFor(harmSynthAbs);
                const double sourcePulse = nearestPulse(harmSynthAbs);
                const Frame pf = frameFor(sourcePulse);
                const double periodIn = periodForFrame(pf);
                float harmFreq = 0.0f;
                if (f.voiced && f.correctedFreq > 0.0f)
                {
                    const float hm = quantizerFor(p).harmonizeMidi(f.correctedMidi, p.harmonyIntervalSt);
                    harmFreq = ScaleQuantizer::midiToFreq(hm, p.pitchRefA);
                }
                const double periodOut = harmFreq > 0.0f
                                             ? juce::jlimit(16.0, 4096.0, sampleRate / (double)harmFreq)
                                             : 256.0;
                addGrain(buffer.getNumChannels(), harmSynthAbs, sourcePulse, periodIn, formantRatio, true);
                harmSynthAbs += periodOut;
                if (harmSynthAbs > (double)totalWritten) break;
            }
        }
        else
        {
            harmSynthAbs = synthAbs;
        }

        // 4) release exactly numSamples with fixed latency
        const float wet = p.bypass ? 0.0f : juce::jlimit(0.0f, 1.0f, p.wetMix);
        const float harmPanVal = juce::jlimit(-1.0f, 1.0f, p.harmonyPan / 100.0f);
        const float harmGainL = std::cos((harmPanVal + 1.0f) * 0.25f * 3.141592653589793f) * p.harmonyMix;
        const float harmGainR = std::sin((harmPanVal + 1.0f) * 0.25f * 3.141592653589793f) * p.harmonyMix;

        for (int i = 0; i < numSamples; ++i)
        {
            const int64_t absPos = outStart + i;
            const size_t idx = ringIndex(absPos);
            for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
            {
                const int c = juce::jmin(ch, 1);
                const float dry = inRing[c][idx];
                float wetSample = dry;
                const float w = (c < 2) ? winRing[c][idx] : 0.0f;
                if (w > 1e-4f)
                    wetSample = outRing[c][idx] / w;

                float harmSample = 0.0f;
                if (p.harmonize)
                {
                    const float hw = harmWinRing[c][idx];
                    if (hw > 1e-4f)
                        harmSample = harmRing[c][idx] / hw;
                }
                const float harmGain = (ch == 0) ? harmGainL : harmGainR;
                float* outPtr = buffer.getWritePointer(ch);
                outPtr[i] = dry * (1.0f - wet) + wet * wetSample + harmSample * harmGain * wet;
            }
            // clear accumulators for reuse
            for (int c = 0; c < 2; ++c)
            {
                outRing[c][idx] = 0.0f;
                winRing[c][idx] = 0.0f;
                harmRing[c][idx] = 0.0f;
                harmWinRing[c][idx] = 0.0f;
            }
        }
        outReadAbs = outEnd;
    }

    float getLatestDetectedFreq() const { return latestDetectedFreq; }
    float getLatestCorrectedFreq() const { return latestCorrectedFreq; }
    float getLatestDetectedMidi() const { return latestDetectedMidi; }
    float getLatestCorrectedMidi() const { return latestCorrectedMidi; }
    bool isVoiced() const { return latestVoiced; }

    std::vector<HistoryPoint> getHistory()
    {
        const juce::SpinLock::ScopedLockType lock(historyLock);
        return history;
    }

private:
    struct Frame
    {
        int64_t frameIndex = -9223372036854775807LL;
        float detectedFreq = 0.0f;
        float correctedFreq = 0.0f;
        float detectedMidi = 0.0f;
        float correctedMidi = 0.0f;
        bool voiced = false;
    };

    static constexpr int ringSize = 65536;
    static constexpr int frameRingSize = 8192;

    static size_t ringIndex(int64_t absPos)
    {
        return (size_t)(absPos & (int64_t)(ringSize - 1));
    }

    static int64_t alignDown(int64_t v, int64_t a)
    {
        int64_t q = v / a;
        if (v < 0 && v % a != 0) --q;
        return q * a;
    }

    ScaleQuantizer quantizerFor(const Params& p) const
    {
        ScaleQuantizer q;
        for (int pc = 0; pc < 12; ++pc)
            q.setNoteEnabled(pc, p.noteEnabled[(size_t)pc]);
        return q;
    }

    double formantFactor(const Params& p) const
    {
        const float semis = juce::jlimit(-12.0f, 12.0f, p.formantSemitones + p.gender * 0.06f);
        return std::pow(2.0, (double)semis / 12.0);
    }

    float sampleAt(int64_t absPos, int ch) const
    {
        return inRing[ch][ringIndex(absPos)];
    }

    float cubicSampleAt(double absPos, int ch) const
    {
        // Never read unwritten samples (matters at extreme formant ratios with low latency).
        absPos = juce::jlimit((double)totalWritten - 32768.0, (double)totalWritten - 1.0, absPos);
        auto i0 = (int64_t)std::floor(absPos);
        const double frac = absPos - (double)i0;
        const float y0 = sampleAt(i0 - 1, ch);
        const float y1 = sampleAt(i0, ch);
        const float y2 = sampleAt(i0 + 1, ch);
        const float y3 = sampleAt(i0 + 2, ch);
        // Catmull-Rom
        const float f2 = (float)(frac * frac);
        const float f3 = f2 * (float)frac;
        return 0.5f * ((2.0f * y1) + (-y0 + y2) * (float)frac + (2.0f * y0 - 5.0f * y1 + 4.0f * y2 - y3) * f2 + (-y0 + 3.0f * y1 - 3.0f * y2 + y3) * f3);
    }

    double periodForFrame(const Frame& f) const
    {
        double period = (f.voiced && f.detectedFreq > 0.0f) ? sampleRate / (double)f.detectedFreq : 256.0;
        return juce::jlimit(32.0, 2048.0, period);
    }

    void computeFramesUpTo(int64_t targetAbs)
    {
        // Allow centres whose window right tail extends past the newest sample:
        // those taps are zero-padded below (Hann weights there are small), which
        // is what makes the 1024-sample latency mode usable at all.
        const int64_t safeTarget = juce::jmin(targetAbs, totalWritten - hopSamples);
        std::vector<float> window((size_t)windowSamples);

        while (framePosAbs < safeTarget)
        {
            const int64_t centre = framePosAbs;
            for (int i = 0; i < windowSamples; ++i)
            {
                const int64_t absPos = centre - windowSamples / 2 + i;
                float v = 0.0f;
                if (absPos < totalWritten)
                {
                    for (int ch = 0; ch < 2; ++ch)
                        v += inRing[ch][ringIndex(absPos)];
                }
                window[(size_t)i] = v * 0.5f;
            }

            const auto det = detector.detectWindow(window.data(), windowSamples);

            Frame frame;
            frame.frameIndex = centre / hopSamples;
            frame.detectedFreq = det.frequency;
            frame.voiced = det.voiced;

            float detectedMidi = 0.0f;
            if (det.voiced && det.frequency > 0.0f)
            {
                detectedMidi = ScaleQuantizer::freqToMidi(det.frequency, 440.0f);
                medianBuffer.push_back(detectedMidi);
                if (medianBuffer.size() > 3)
                    medianBuffer.pop_front();
                std::array<float, 3> sorted { medianBuffer[0],
                                              medianBuffer.size() > 1 ? medianBuffer[1] : medianBuffer[0],
                                              medianBuffer.size() > 2 ? medianBuffer[2] : medianBuffer[0] };
                std::sort(sorted.begin(), sorted.end());
                detectedMidi = sorted[medianBuffer.size() >= 3 ? 1 : medianBuffer.size() - 1];
                frame.detectedMidi = detectedMidi;
                frame.detectedFreq = ScaleQuantizer::midiToFreq(detectedMidi, 440.0f);
            }
            else
            {
                medianBuffer.clear();
                frame.detectedMidi = latestDetectedMidi;
            }

            // --- Observable Pitcher-style target logic ---
            const Params& p = currentParams;
            const auto quantizer = quantizerFor(p);
            float targetMidi = correctedMidiState;
            bool haveTarget = correctedInit;

            if (p.midiMode && p.midiFreq > 0.0f)
            {
                targetMidi = ScaleQuantizer::freqToMidi(p.midiFreq, p.pitchRefA);
                haveTarget = true;
            }
            else if (frame.voiced)
            {
                const float inMidiRef = ScaleQuantizer::freqToMidi(frame.detectedFreq, p.pitchRefA);
                targetMidi = (float)quantizer.snapMidi(inMidiRef);
                haveTarget = true;
            }

            if (haveTarget)
            {
                targetMidi += p.fineTuneCents / 100.0f + (float)p.octaveShift * 12.0f;

                if (!correctedInit)
                {
                    correctedMidiState = targetMidi;
                    correctedInit = true;
                }
                else
                {
                    const float speed01 = juce::jlimit(0.0f, 1.0f, p.correctionSpeed / 100.0f);
                    const double tauMs = speed01 >= 0.999f ? 0.0 : 400.0 * std::pow(0.001, (double)speed01);
                    double alpha = 1.0;
                    if (tauMs > 0.01)
                    {
                        const double hopMs = (double)hopSamples * 1000.0 / sampleRate;
                        alpha = 1.0 - std::exp(-hopMs / tauMs);
                    }
                    correctedMidiState += (float)((double)targetMidi - (double)correctedMidiState) * (float)alpha;
                }
            }

            frame.correctedMidi = correctedMidiState;
            frame.correctedFreq = correctedInit ? ScaleQuantizer::midiToFreq(correctedMidiState, p.pitchRefA) : frame.detectedFreq;

            const size_t slot = (size_t)(((frame.frameIndex % frameRingSize) + frameRingSize) % frameRingSize);
            frames[slot] = frame;

            if (frame.voiced)
            {
                latestDetectedFreq = frame.detectedFreq;
                latestDetectedMidi = frame.detectedMidi;
                latestVoiced = true;
            }
            else
            {
                latestVoiced = false;
            }
            latestCorrectedFreq = frame.correctedFreq;
            latestCorrectedMidi = frame.correctedMidi;

            {
                const juce::SpinLock::ScopedLockType lock(historyLock);
                history.push_back({ frame.detectedMidi, frame.correctedMidi, frame.voiced });
                if (history.size() > 240)
                    history.erase(history.begin(), history.begin() + (int)history.size() - 240);
            }

            framePosAbs += hopSamples;
        }
    }

    Frame frameFor(double absPos) const
    {
        const int64_t idx = (int64_t)std::floor(absPos / (double)hopSamples);
        const size_t slot = (size_t)(((idx % frameRingSize) + frameRingSize) % frameRingSize);
        const Frame& f = frames[slot];
        if (f.frameIndex == idx)
            return f;
        // Fallback: nearest previous valid frame (early priming / unvoiced start)
        for (int64_t k = idx; k > idx - 64; --k)
        {
            const size_t s = (size_t)(((k % frameRingSize) + frameRingSize) % frameRingSize);
            if (frames[s].frameIndex == k)
                return frames[s];
        }
        Frame fallback;
        fallback.correctedMidi = correctedMidiState;
        fallback.correctedFreq = correctedInit ? ScaleQuantizer::midiToFreq(correctedMidiState, currentParams.pitchRefA) : 0.0f;
        fallback.detectedMidi = latestDetectedMidi;
        fallback.detectedFreq = latestDetectedFreq;
        fallback.voiced = latestVoiced;
        return fallback;
    }

    void ensurePulsesUpTo(double upTo)
    {
        if (pulses.empty())
        {
            lastPulseAbs = (double)outReadAbs;
            pulses.push_back(lastPulseAbs);
        }
        while (lastPulseAbs < upTo)
        {
            const Frame f = frameFor(lastPulseAbs);
            const double period = periodForFrame(f);
            lastPulseAbs += period;
            pulses.push_back(lastPulseAbs);
            if (pulses.size() > 4096)
                pulses.pop_front();
        }
        while (pulses.size() > 2 && pulses[1] < (double)outReadAbs - 8192.0)
            pulses.pop_front();
    }

    double nearestPulse(double s)
    {
        ensurePulsesUpTo(s + 2048.0);
        double best = pulses.empty() ? s : pulses.front();
        double bestDist = 1e18;
        for (double pulse : pulses)
        {
            const double d = std::abs(pulse - s);
            if (d < bestDist)
            {
                bestDist = d;
                best = pulse;
            }
            if (pulse > s + 2048.0)
                break;
        }
        return best;
    }

    void addGrain(int numChannels, double placeAbs, double sourcePulse, double periodIn, double formantRatio, bool harmony)
    {
        const int grainLen = juce::jlimit(64, 4096, (int)std::lround(2.0 * periodIn));
        const int half = grainLen / 2;
        const int chCount = juce::jmin(2, numChannels);

        for (int i = 0; i < grainLen; ++i)
        {
            const double w = 0.5 - 0.5 * std::cos(6.283185307179586 * (double)i / (double)(grainLen - 1));
            const double srcPos = sourcePulse - (double)half + (double)i * formantRatio;
            const int64_t outAbs = (int64_t)std::llround(placeAbs) - half + i;
            if (outAbs < outReadAbs - 4096)
                continue;
            const size_t idx = ringIndex(outAbs);
            for (int ch = 0; ch < chCount; ++ch)
            {
                const float s = cubicSampleAt(srcPos, ch) * (float)w;
                if (harmony)
                {
                    harmRing[ch][idx] += s;
                    harmWinRing[ch][idx] += (float)w;
                }
                else
                {
                    outRing[ch][idx] += s;
                    winRing[ch][idx] += (float)w;
                }
            }
            if (numChannels == 1 && chCount == 1)
            {
                // mono already handled via ch=0
            }
        }
    }

    double sampleRate = 44100.0;
    PitchDetector detector;

    std::array<std::vector<float>, 2> inRing { std::vector<float>((size_t)ringSize, 0.0f), std::vector<float>((size_t)ringSize, 0.0f) };
    std::array<std::vector<float>, 2> outRing { std::vector<float>((size_t)ringSize, 0.0f), std::vector<float>((size_t)ringSize, 0.0f) };
    std::array<std::vector<float>, 2> winRing { std::vector<float>((size_t)ringSize, 0.0f), std::vector<float>((size_t)ringSize, 0.0f) };
    std::array<std::vector<float>, 2> harmRing { std::vector<float>((size_t)ringSize, 0.0f), std::vector<float>((size_t)ringSize, 0.0f) };
    std::array<std::vector<float>, 2> harmWinRing { std::vector<float>((size_t)ringSize, 0.0f), std::vector<float>((size_t)ringSize, 0.0f) };

    std::array<Frame, (size_t)frameRingSize> frames {};

    int64_t latencyCur = defaultLatencySamples;
    int64_t totalWritten = 0;
    int64_t outReadAbs = -defaultLatencySamples;
    double synthAbs = (double)-defaultLatencySamples;
    double harmSynthAbs = (double)-defaultLatencySamples;
    int64_t framePosAbs = -defaultLatencySamples;

    std::deque<double> pulses;
    double lastPulseAbs = (double)-defaultLatencySamples;

    std::deque<float> medianBuffer;
    float correctedMidiState = 0.0f;
    bool correctedInit = false;

    float latestDetectedFreq = 0.0f;
    float latestCorrectedFreq = 0.0f;
    float latestDetectedMidi = 0.0f;
    float latestCorrectedMidi = 0.0f;
    bool latestVoiced = false;

    Params currentParams;

    juce::SpinLock historyLock;
    std::vector<HistoryPoint> history;
};
