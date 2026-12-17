#include "PluginProcessor.h"
#include "PluginEditor.h"

PitcherCloneAudioProcessor::PitcherCloneAudioProcessor()
    : AudioProcessor(BusesProperties().withInput("Input", juce::AudioChannelSet::stereo(), true).withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "Parameters", createParameters())
{
}

juce::AudioProcessorValueTreeState::ParameterLayout PitcherCloneAudioProcessor::createParameters()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;

    // Similar to FL Pitcher: Correction Speed, Pitch Ref, Fine Tune, Formant, Gender, Pan, etc
    params.push_back(std::make_unique<juce::AudioParameterFloat>("tune", "Tune", juce::NormalisableRange<float>(-100.0f, 100.0f, 0.1f), 0.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>("correctionSpeed", "Correction Speed", juce::NormalisableRange<float>(0.0f, 1.0f, 0.01f), 0.5f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>("pitchRef", "Pitch Ref A4", juce::NormalisableRange<float>(430.0f, 450.0f, 0.1f), 440.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>("fineTune", "Fine Tune", juce::NormalisableRange<float>(-50.0f, 50.0f, 0.1f), 0.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>("formant", "Formant", juce::NormalisableRange<float>(-1.0f, 1.0f, 0.01f), 0.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>("gender", "Gender", juce::NormalisableRange<float>(-1.0f, 1.0f, 0.01f), 0.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>("bypass", "Bypass All", juce::NormalisableRange<float>(0.0f, 1.0f, 1.0f), 0.0f));
    params.push_back(std::make_unique<juce::AudioParameterBool>("midiEnable", "MIDI Enable", false));

    // 12 keys bypass (C..B)
    const char* keyNames[12] = {"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"};
    for (int i=0;i<12;++i)
    {
        juce::String pid = "bypass" + juce::String(keyNames[i]);
        params.push_back(std::make_unique<juce::AudioParameterBool>(pid, juce::String("Bypass ") + keyNames[i], false));
    }

    return { params.begin(), params.end() };
}

void PitcherCloneAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    pitchDetector.prepare(sampleRate, samplesPerBlock);
    for (int ch=0; ch<2; ++ch) pitchShifter[ch].prepare(sampleRate, samplesPerBlock * 2);

    juce::dsp::ProcessSpec spec{sampleRate, (juce::uint32)samplesPerBlock, 2};
    inputGain.prepare(spec);
    outputGain.prepare(spec);
}

void PitcherCloneAudioProcessor::releaseResources() {}

void PitcherCloneAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    auto totalNumInputChannels = getTotalNumInputChannels();
    auto totalNumOutputChannels = getTotalNumOutputChannels();
    for (auto i = totalNumInputChannels; i < totalNumOutputChannels; ++i) buffer.clear(i, 0, buffer.getNumSamples());

    float tune = *apvts.getRawParameterValue("tune");
    float correctionSpeed = *apvts.getRawParameterValue("correctionSpeed");
    float pitchRef = *apvts.getRawParameterValue("pitchRef");
    float fineTune = *apvts.getRawParameterValue("fineTune");
    float formant = *apvts.getRawParameterValue("formant");
    float gender = *apvts.getRawParameterValue("gender");
    float bypassAll = *apvts.getRawParameterValue("bypass");

    if (bypassAll >= 0.5f) return; // bypass

    quantizer.setReferenceAFreq(pitchRef + fineTune * 0.01f); // crude

    const char* keyNames[12] = {"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"};
    for (int i=0;i<12;++i)
    {
        juce::String pid = "bypass" + juce::String(keyNames[i]);
        if (auto* p = apvts.getRawParameterValue(pid))
            quantizer.setKeyBypass(i, *p >= 0.5f);
    }

    // Detect pitch from first channel, mono sum for simplicity
    int numSamples = buffer.getNumSamples();
    juce::AudioBuffer<float> mono(1, numSamples);
    mono.clear();
    for (int ch=0; ch<totalNumInputChannels; ++ch)
        mono.addFrom(0,0, buffer, ch, 0, numSamples, 1.0f/totalNumInputChannels);

    float detected = pitchDetector.detect(mono.getReadPointer(0), numSamples);
    // Apply tune offset
    if (detected > 0) detected *= std::pow(2.0f, tune / 1200.0f);

    float target = detected > 0 ? quantizer.quantize(detected) : 0.0f;

    lastDetected = detected;
    lastTarget = target;

    // Pitch shift each channel
    for (int ch=0; ch<totalNumInputChannels; ++ch)
    {
        pitchShifter[ch].process(buffer.getReadPointer(ch), buffer.getWritePointer(ch), numSamples, detected, target, correctionSpeed, formant, gender);
    }
}

void PitcherCloneAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    std::unique_ptr<juce::XmlElement> xml(state.createXml());
    copyXmlToBinary(*xml, destData);
}

void PitcherCloneAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xmlState(getXmlFromBinary(data, sizeInBytes));
    if (xmlState != nullptr && xmlState->hasTagName(apvts.state.getType()))
        apvts.replaceState(juce::ValueTree::fromXml(*xmlState));
}

juce::AudioProcessorEditor* PitcherCloneAudioProcessor::createEditor()
{
    return new juce::GenericAudioProcessorEditor(*this);
    // For custom UI, replace with PitcherCloneEditor
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new PitcherCloneAudioProcessor();
}
