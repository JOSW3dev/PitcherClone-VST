#include "PluginProcessor.h"
#include "PluginEditor.h"

PitcherCloneAudioProcessor::PitcherCloneAudioProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "Parameters", createParameters())
{
}

juce::AudioProcessorValueTreeState::ParameterLayout PitcherCloneAudioProcessor::createParameters()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;
    using Range = juce::NormalisableRange<float>;

    // Same observable controls as Pitcher, clean-room implementation.
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        "correctionSpeed", "Correction Speed", Range(0.0f, 100.0f, 0.1f), 70.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        "fineTune", "Fine Tune", Range(-100.0f, 100.0f, 0.1f), 0.0f));
    // Legacy id kept at same value so older states load sensibly (adds to fine tune).
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        "tune", "Tune Offset", Range(-100.0f, 100.0f, 0.1f), 0.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        "pitchRef", "Pitch Ref A", Range(415.0f, 466.0f, 0.1f), 440.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        "formant", "Formant", Range(-12.0f, 12.0f, 0.1f), 0.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        "gender", "Gender", Range(-100.0f, 100.0f, 0.1f), 0.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        "pan", "Harmony Pan", Range(-100.0f, 100.0f, 0.1f), 0.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        "octaveShift", "Octave Shift", Range(-2.0f, 2.0f, 1.0f), 0.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        "mix", "Mix", Range(0.0f, 100.0f, 0.1f), 100.0f));
    params.push_back(std::make_unique<juce::AudioParameterBool>("bypass", "Bypass All", false));
    params.push_back(std::make_unique<juce::AudioParameterBool>("midiEnable", "MIDI Mode", false));
    params.push_back(std::make_unique<juce::AudioParameterBool>("harmonize", "Harmonize", false));
    params.push_back(std::make_unique<juce::AudioParameterChoice>(
        "harmonyInterval", "Harmony Interval",
        juce::StringArray { "Unison", "Minor 3rd", "Major 3rd", "Perfect 4th", "Perfect 5th", "Octave" },
        4));

    const char* names[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    for (int i = 0; i < 12; ++i)
    {
        params.push_back(std::make_unique<juce::AudioParameterBool>(
            juce::String("bypass") + names[i], juce::String("Disable ") + names[i], false));
    }

    return { params.begin(), params.end() };
}

void PitcherCloneAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    corrector.prepare(sampleRate, samplesPerBlock);
    setLatencySamples((int)PitchCorrector::latencySamples);
    currentMidiNote = -1;
}

void PitcherCloneAudioProcessor::releaseResources()
{
}

void PitcherCloneAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;

    const bool midiMode = *apvts.getRawParameterValue("midiEnable") > 0.5f;
    for (const auto meta : midi)
    {
        const auto msg = meta.getMessage();
        if (msg.isNoteOn())
            currentMidiNote = msg.getNoteNumber();
        else if (msg.isNoteOff() && msg.getNoteNumber() == currentMidiNote)
            currentMidiNote = -1;
    }

    PitchCorrector::Params p;
    p.correctionSpeed = *apvts.getRawParameterValue("correctionSpeed");
    p.fineTuneCents = *apvts.getRawParameterValue("tune") + *apvts.getRawParameterValue("fineTune");
    p.pitchRefA = *apvts.getRawParameterValue("pitchRef");
    p.formantSemitones = *apvts.getRawParameterValue("formant");
    p.gender = *apvts.getRawParameterValue("gender");
    p.harmonyPan = *apvts.getRawParameterValue("pan");
    p.octaveShift = (int)std::lround(*apvts.getRawParameterValue("octaveShift"));
    p.wetMix = *apvts.getRawParameterValue("mix") / 100.0f;
    p.bypass = *apvts.getRawParameterValue("bypass") > 0.5f;
    p.midiMode = midiMode;
    p.harmonize = *apvts.getRawParameterValue("harmonize") > 0.5f;

    if (auto* intervalParam = dynamic_cast<juce::AudioParameterChoice*>(apvts.getParameter("harmonyInterval")))
    {
        static const int intervals[6] = { 0, 3, 4, 5, 7, 12 };
        const int idx = juce::jlimit(0, 5, intervalParam->getIndex());
        p.harmonyIntervalSt = intervals[idx];
    }
    p.midiFreq = (midiMode && currentMidiNote >= 0)
        ? ScaleQuantizer::midiToFreq((float)currentMidiNote, p.pitchRefA)
        : 0.0f;

    const char* names[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    for (int pc = 0; pc < 12; ++pc)
        p.noteEnabled[(size_t)pc] = !(*apvts.getRawParameterValue(juce::String("bypass") + names[pc]) > 0.5f);

    corrector.process(buffer, p);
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
    return new PitcherCloneEditor(*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new PitcherCloneAudioProcessor();
}
