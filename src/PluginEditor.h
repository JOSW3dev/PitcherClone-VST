#pragma once
#include "PluginProcessor.h"

// Editor layout modelled on the observable FL Pitcher panel:
//  header (title + REF A), scale section (SCALE dropdown + KEY selector +
//  12 note boxes between INPUT/OUTPUT pitch strips), lower section
//  (SPEED fader, GENDER meter + knob, FORMANT knob, FINE TUNE fader,
//  MIDI / OCTAVES / HARMONIZE controls, harmonize panel).
// All graphics are drawn with JUCE primitives - no Image-Line artwork.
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
    juce::Rectangle<int> noteBoxesBounds() const;
    juce::Rectangle<int> inputStripBounds() const;
    juce::Rectangle<int> outputStripBounds() const;
    juce::Rectangle<int> genderMeterBounds() const;
    int pitchClassAt(const juce::Point<int>& pos) const;
    bool effectiveNoteEnabled(int pc) const;
    int scalePresetIndex() const;
    int scaleRootIndex() const;
    void setScalePreset(int idx);
    void setScaleRoot(int root);
    float stripXForMidi(float midi, juce::Rectangle<int> strip) const;

    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;
    using ComboAttachment = juce::AudioProcessorValueTreeState::ComboBoxAttachment;

    PitcherCloneAudioProcessor& processor;

    juce::ComboBox scaleBox;
    juce::TextButton keyMinus { "-" };
    juce::TextButton keyPlus { "+" };
    juce::Slider pitchRefSlider;

    juce::Slider speedSlider, fineTuneSlider, formantSlider, genderSlider, panSlider, mixSlider;
    juce::ComboBox latencyBox;
    juce::ToggleButton bypassButton { "BYPASS" };
    juce::ToggleButton midiButton { "MIDI" };
    juce::ToggleButton harmonizeButton { "HARMONIZE" };
    juce::TextButton octaveMinus { "-" };
    juce::TextButton octavePlus { "+" };

    std::unique_ptr<SliderAttachment> speedAtt, fineTuneAtt, formantAtt, genderAtt, panAtt, mixAtt, pitchRefAtt;
    std::unique_ptr<ButtonAttachment> bypassAtt, midiAtt, harmonizeAtt;
    std::unique_ptr<ComboAttachment> latencyAtt;
    std::unique_ptr<ComboAttachment> scaleAtt;

    juce::AudioParameterChoice* scalePresetParam = nullptr;

    static constexpr int customPresetIndex = 9;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PitcherCloneEditor)
};
