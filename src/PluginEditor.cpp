#include "PluginEditor.h"
PitcherCloneEditor::PitcherCloneEditor(PitcherCloneAudioProcessor& p) : AudioProcessorEditor(p), processor(p)
{
    setSize(600, 400);
}
void PitcherCloneEditor::paint(juce::Graphics& g)
{
    g.fillAll(juce::Colours::darkgrey);
    g.setColour(juce::Colours::white);
    g.setFont(20.0f);
    g.drawText("PitcherClone - Pitch Correction (similar to FL Pitcher 1.3.0)", getLocalBounds().removeFromTop(30), juce::Justification::centred);
    g.setFont(14.0f);
    juce::String info = "Detected: " + juce::String(processor.getDetectedPitch(), 1) + " Hz -> Target: " + juce::String(processor.getTargetPitch(), 1) + " Hz";
    g.drawText(info, getLocalBounds(), juce::Justification::centred);
}
void PitcherCloneEditor::resized() {}
