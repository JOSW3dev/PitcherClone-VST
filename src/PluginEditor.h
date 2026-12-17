#pragma once
#include "PluginProcessor.h"

// Functional editor modelled on the observable Pitcher layout:
// scrolling input/output pitch graph, rotary controls (Speed / Fine Tune /
// Pitch Ref / Formant / Gender), scale-preset buttons and a clickable
// 2-octave piano that enables/disables pitch classes. All graphics are
// drawn with JUCE primitives - no Image-Line artwork is used or copied.
class PitcherCloneEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit PitcherCloneEditor(PitcherCloneAudioProcessor& p);
    ~PitcherCloneEditor() override;

    void paint(juce::Graphics& g) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent& e) override;

private:
    void timerCallback() override;
    juce::Rectangle<int> graphBounds() const;
    juce::Rectangle<int> pianoBounds() const;
    int pitchClassAt(const juce::Point<int>& pos) const; // -1 if outside
    float keyProgress(int midiNote) const;

    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;
    using ComboAttachment = juce::AudioProcessorValueTreeState::ComboBoxAttachment;

    PitcherCloneAudioProcessor& processor;

    juce::Slider speedSlider, fineTuneSlider, pitchRefSlider, formantSlider, genderSlider, panSlider, mixSlider;
    juce::ToggleButton bypassButton { "Bypass" };
    juce::ToggleButton midiButton { "MIDI" };
    juce::ToggleButton harmonizeButton { "Harmonize" };
    juce::ComboBox harmonyIntervalBox;

    std::unique_ptr<SliderAttachment> speedAtt, fineTuneAtt, pitchRefAtt, formantAtt, genderAtt, panAtt, mixAtt;
    std::unique_ptr<ButtonAttachment> bypassAtt, midiAtt, harmonizeAtt;
    std::unique_ptr<ComboAttachment> harmonyAtt;

    juce::TextButton presetChromatic { "All notes" };
    juce::TextButton presetMajor { "Major" };
    juce::TextButton presetMinor { "Minor" };
    juce::TextButton presetPenta { "Pentatonic" };

    // Two displayed octaves: C3 (48) .. B4 (71)
    static constexpr int pianoBaseMidi = 48;
    static constexpr int pianoOctaves = 2;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PitcherCloneEditor)
};
