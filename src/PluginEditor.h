#pragma once
#include "PluginProcessor.h"

// Simple generic editor placeholder, could be extended with custom UI mimicking Pitcher tga artwork but with own SVG
class PitcherCloneEditor : public juce::AudioProcessorEditor
{
public:
    explicit PitcherCloneEditor(PitcherCloneAudioProcessor& p);
    void paint(juce::Graphics& g) override;
    void resized() override;
private:
    PitcherCloneAudioProcessor& processor;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PitcherCloneEditor)
};
