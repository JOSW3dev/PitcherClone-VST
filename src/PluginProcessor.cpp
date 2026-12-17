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
    // Realtime latency: Low (1024, default) / Balanced (2048) / Quality (4096).
    // Changing it resets the corrector and reports the new latency to the host.
    params.push_back(std::make_unique<juce::AudioParameterChoice>(
        "latencyMode", "Latency",
        juce::StringArray { "Low 1024", "Balanced 2048", "Quality 4096" },
        0));
    params.push_back(std::make_unique<juce::AudioParameterBool>("harmonize", "Harmonize", false));
    params.push_back(std::make_unique<juce::AudioParameterChoice>(
        "harmonyInterval", "Harmony Interval",
        juce::StringArray { "Unison", "Minor 3rd", "Major 3rd", "Perfect 4th", "Perfect 5th", "Octave" },
        4));
    // Pitcher SCALE selector + KEY root. "Custom" (last) = manual piano boxes.
    params.push_back(std::make_unique<juce::AudioParameterChoice>(
        "scalePreset", "Scale",
        juce::StringArray { "Chromatic", "Major", "Natural Minor", "Harmonic Minor", "Major Pentatonic",
                            "Minor Pentatonic", "Blues", "Dorian", "Mixolydian", "Custom" },
        0));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        "scaleRoot", "Key Root", Range(0.0f, 11.0f, 1.0f), 0.0f));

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
    lastSampleRate = sampleRate;
    lastBlockSize = samplesPerBlock;
    currentLatencySamples = latencyForMode(selectedLatencyMode());
    corrector.prepare(sampleRate, samplesPerBlock, currentLatencySamples);
    setLatencySamples(currentLatencySamples);
    currentMidiNote = -1;
}

void PitcherCloneAudioProcessor::releaseResources()
{
}

void PitcherCloneAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;

    // Latency mode change (user turned the Latency selector): reset the
    // corrector with the new delay and report it so the host re-aligns PDC.
    // One short dropout on switch is expected; changing while stopped via
    // prepareToPlay is seamless.
    {
        const int desiredLatency = latencyForMode(selectedLatencyMode());
        if (desiredLatency != currentLatencySamples)
        {
            currentLatencySamples = desiredLatency;
            corrector.prepare(lastSampleRate, lastBlockSize, currentLatencySamples);
            setLatencySamples(currentLatencySamples);
        }
    }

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
    int presetIdx = 9; // Custom
    if (auto* sp = dynamic_cast<juce::AudioParameterChoice*>(apvts.getParameter("scalePreset")))
        presetIdx = sp->getIndex();
    const int root = juce::jlimit(0, 11, (int)std::lround(*apvts.getRawParameterValue("scaleRoot")));

    if (presetIdx >= 9)
    {
        // Custom: manual note boxes (bypassC..B params are authoritative)
        for (int pc = 0; pc < 12; ++pc)
            p.noteEnabled[(size_t)pc] = !(*apvts.getRawParameterValue(juce::String("bypass") + names[pc]) > 0.5f);
    }
    else
    {
        // SCALE + KEY: pattern intervals rotated by root key
        static const int patterns[][7] = {
            { 0, 1, 2, 3, 4, 5, 6 },       // Chromatic (uses 7 slots; handled below)
            { 0, 2, 4, 5, 7, 9, 11 },      // Major
            { 0, 2, 3, 5, 7, 8, 10 },      // Natural Minor
            { 0, 2, 3, 5, 7, 8, 11 },      // Harmonic Minor
            { 0, 2, 4, 7, 9, -1, -1 },     // Major Pentatonic
            { 0, 3, 5, 7, 10, -1, -1 },    // Minor Pentatonic
            { 0, 3, 5, 6, 7, 10, -1 },     // Blues
            { 0, 2, 3, 5, 7, 9, 10 },      // Dorian
            { 0, 2, 4, 5, 7, 9, 10 },      // Mixolydian
        };
        p.noteEnabled.fill(false);
        if (presetIdx == 0)
        {
            p.noteEnabled.fill(true);
        }
        else if (presetIdx >= 1 && presetIdx <= 8)
        {
            for (int k = 0; k < 7; ++k)
            {
                const int interval = patterns[presetIdx][k];
                if (interval < 0)
                    continue;
                p.noteEnabled[(size_t)((root + interval) % 12)] = true;
            }
        }
    }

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
