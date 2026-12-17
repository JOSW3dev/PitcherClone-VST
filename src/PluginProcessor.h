#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "PitchShifter.h"
#include "ScaleQuantizer.h"

class PitcherCloneAudioProcessor : public juce::AudioProcessor
{
public:
    PitcherCloneAudioProcessor();
    ~PitcherCloneAudioProcessor() override = default;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "PitcherClone"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;

    float getDetectedPitch() const { return corrector.getLatestDetectedFreq(); }
    float getTargetPitch() const { return corrector.getLatestCorrectedFreq(); }
    float getDetectedMidi() const { return corrector.getLatestDetectedMidi(); }
    float getCorrectedMidi() const { return corrector.getLatestCorrectedMidi(); }
    bool isVoiced() const { return corrector.isVoiced(); }
    std::vector<PitchCorrector::HistoryPoint> getHistory() { return corrector.getHistory(); }

    // Pitcher-style helpers shared with the editor
    static const char* keyName(int pc)
    {
        static const char* names[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        return names[((pc % 12) + 12) % 12];
    }

private:
    int latencyForMode(int mode) const
    {
        static const int modes[3] = { 1024, 2048, 4096 };
        return modes[juce::jlimit(0, 2, mode)];
    }
    int selectedLatencyMode() const
    {
        if (auto* p = dynamic_cast<juce::AudioParameterChoice*>(apvts.getParameter("latencyMode")))
            return p->getIndex();
        return 0;
    }

    juce::AudioProcessorValueTreeState::ParameterLayout createParameters();
    PitchCorrector corrector;
    int currentMidiNote = -1;
    double lastSampleRate = 44100.0;
    int lastBlockSize = 512;
    int currentLatencySamples = 1024;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PitcherCloneAudioProcessor)
};
