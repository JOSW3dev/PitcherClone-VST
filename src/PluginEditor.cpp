#include "PluginEditor.h"

namespace
{
juce::String centsText(float midi)
{
    if (!(midi > 0.0f))
        return "--";
    const float rounded = std::floor(midi + 0.5f);
    const int cents = (int)std::lround((midi - rounded) * 100.0f);
    return juce::String(cents >= 0 ? "+" : "") + juce::String(cents) + "c";
}
bool isBlackKey(int pc)
{
    return pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10;
}
} // namespace

PitcherCloneEditor::PitcherCloneEditor(PitcherCloneAudioProcessor& p)
    : AudioProcessorEditor(p), processor(p)
{
    setSize(780, 560);

    auto styleKnob = [](juce::Slider& s, const juce::String& name) {
        s.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        s.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 64, 18);
        s.setColour(juce::Slider::textBoxTextColourId, juce::Colours::white);
        s.setColour(juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
        s.setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        s.setName(name);
    };

    styleKnob(speedSlider, "Correction Speed");
    styleKnob(fineTuneSlider, "Fine Tune");
    styleKnob(pitchRefSlider, "Pitch Ref A");
    styleKnob(formantSlider, "Formant");
    styleKnob(genderSlider, "Gender");
    styleKnob(panSlider, "Harmony Pan");
    styleKnob(mixSlider, "Mix");

    speedAtt = std::make_unique<SliderAttachment>(processor.apvts, "correctionSpeed", speedSlider);
    // Fine Tune knob drives the dedicated fineTune param (tune offset also summed in DSP).
    fineTuneAtt = std::make_unique<SliderAttachment>(processor.apvts, "fineTune", fineTuneSlider);
    pitchRefAtt = std::make_unique<SliderAttachment>(processor.apvts, "pitchRef", pitchRefSlider);
    formantAtt = std::make_unique<SliderAttachment>(processor.apvts, "formant", formantSlider);
    genderAtt = std::make_unique<SliderAttachment>(processor.apvts, "gender", genderSlider);
    panAtt = std::make_unique<SliderAttachment>(processor.apvts, "pan", panSlider);
    mixAtt = std::make_unique<SliderAttachment>(processor.apvts, "mix", mixSlider);

    for (auto* b : { &bypassButton, &midiButton, &harmonizeButton })
    {
        b->setColour(juce::ToggleButton::textColourId, juce::Colours::white);
        b->setColour(juce::ToggleButton::tickColourId, juce::Colours::limegreen);
        addAndMakeVisible(b);
    }
    bypassAtt = std::make_unique<ButtonAttachment>(processor.apvts, "bypass", bypassButton);
    midiAtt = std::make_unique<ButtonAttachment>(processor.apvts, "midiEnable", midiButton);
    harmonizeAtt = std::make_unique<ButtonAttachment>(processor.apvts, "harmonize", harmonizeButton);

    harmonyIntervalBox.addItemList({ "Unison", "Minor 3rd", "Major 3rd", "Perfect 4th", "Perfect 5th", "Octave" }, 1);
    harmonyIntervalBox.setColour(juce::ComboBox::textColourId, juce::Colours::white);
    harmonyIntervalBox.setColour(juce::ComboBox::backgroundColourId, juce::Colours::darkgrey);
    addAndMakeVisible(harmonyIntervalBox);
    harmonyAtt = std::make_unique<ComboAttachment>(processor.apvts, "harmonyInterval", harmonyIntervalBox);

    addAndMakeVisible(speedSlider);
    addAndMakeVisible(fineTuneSlider);
    addAndMakeVisible(pitchRefSlider);
    addAndMakeVisible(formantSlider);
    addAndMakeVisible(genderSlider);
    addAndMakeVisible(panSlider);
    addAndMakeVisible(mixSlider);

    auto applyScalePreset = [this](const std::array<bool, 12>& enabled) {
        const char* names[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        for (int pc = 0; pc < 12; ++pc)
        {
            if (auto* param = processor.apvts.getParameter(juce::String("bypass") + names[pc]))
                param->setValueNotifyingHost(enabled[(size_t)pc] ? 0.0f : 1.0f);
        }
    };

    presetChromatic.onClick = [applyScalePreset] { applyScalePreset({ true, true, true, true, true, true, true, true, true, true, true, true }); };
    presetMajor.onClick = [applyScalePreset] { applyScalePreset({ true, false, true, false, true, true, false, true, false, true, false, true }); };
    presetMinor.onClick = [applyScalePreset] { applyScalePreset({ true, false, true, true, false, true, false, true, true, false, true, false }); };
    presetPenta.onClick = [applyScalePreset] { applyScalePreset({ true, false, true, false, true, false, false, true, false, true, false, false }); };

    for (auto* b : { &presetChromatic, &presetMajor, &presetMinor, &presetPenta })
    {
        b->setColour(juce::TextButton::buttonColourId, juce::Colours::darkgrey);
        b->setColour(juce::TextButton::textColourOnId, juce::Colours::white);
        b->setColour(juce::TextButton::textColourOffId, juce::Colours::white);
        addAndMakeVisible(b);
    }

    startTimerHz(30);
}

PitcherCloneEditor::~PitcherCloneEditor()
{
    stopTimer();
}

void PitcherCloneEditor::timerCallback()
{
    repaint();
}

juce::Rectangle<int> PitcherCloneEditor::graphBounds() const
{
    return juce::Rectangle<int>(16, 44, getWidth() - 32, 150);
}

juce::Rectangle<int> PitcherCloneEditor::pianoBounds() const
{
    return juce::Rectangle<int>(16, getHeight() - 118, getWidth() - 32, 92);
}

float PitcherCloneEditor::keyProgress(int) const { return 1.0f; }

int PitcherCloneEditor::pitchClassAt(const juce::Point<int>& pos) const
{
    const auto bounds = pianoBounds();
    if (!bounds.contains(pos))
        return -1;

    const int totalMidi = pianoOctaves * 12;
    const float whiteW = (float)bounds.getWidth() / (float)(pianoOctaves * 7);
    const float relX = (float)(pos.x - bounds.getX());

    // Black keys first (they overlap whites).
    for (int i = 0; i < totalMidi; ++i)
    {
        const int pc = i % 12;
        if (!isBlackKey(pc))
            continue;
        // white-key index of the white key preceding this black key
        int precedingWhites = 0;
        for (int k = 0; k < i; ++k)
            if (!isBlackKey(k % 12))
                ++precedingWhites;
        const float blackCentreX = (float)precedingWhites * whiteW;
        const float blackWidth = whiteW * 0.62f;
        if (relX >= blackCentreX - blackWidth * 0.5f && relX <= blackCentreX + blackWidth * 0.5f
            && pos.y < bounds.getY() + bounds.getHeight() * 0.62f)
            return pc;
    }

    const int whiteIdx = juce::jlimit(0, pianoOctaves * 7 - 1, (int)(relX / whiteW));
    static const int whiteToPc[7] = { 0, 2, 4, 5, 7, 9, 11 };
    return whiteToPc[whiteIdx % 7];
}

void PitcherCloneEditor::mouseDown(const juce::MouseEvent& e)
{
    const int pc = pitchClassAt(e.getPosition());
    if (pc < 0)
        return;

    const juce::String id = juce::String("bypass") + PitcherCloneAudioProcessor::keyName(pc);
    if (auto* param = processor.apvts.getParameter(id))
    {
        const float current = *processor.apvts.getRawParameterValue(id);
        param->setValueNotifyingHost(current > 0.5f ? 0.0f : 1.0f);
    }
    repaint();
}

void PitcherCloneEditor::paint(juce::Graphics& g)
{
    g.fillAll(juce::Colour(0xff232323));

    g.setColour(juce::Colours::white);
    g.setFont(juce::FontOptions(20.0f, juce::Font::bold));
    g.drawText("PITCHER CLONE", 16, 10, 300, 24, juce::Justification::left);

    const bool voiced = processor.isVoiced();
    const float detMidi = processor.getDetectedMidi();
    const float corMidi = processor.getCorrectedMidi();

    g.setFont(juce::FontOptions(15.0f, juce::Font::plain));
    const juce::String inText = voiced && detMidi > 0.0f
        ? "IN  " + ScaleQuantizer::midiNoteName(detMidi) + "  " + centsText(detMidi)
        : "IN  --";
    const juce::String outText = corMidi > 0.0f
        ? "OUT " + ScaleQuantizer::midiNoteName(corMidi) + "  " + centsText(corMidi)
        : "OUT --";
    g.setColour(juce::Colours::yellow);
    g.drawText(inText, getWidth() - 360, 12, 170, 20, juce::Justification::right);
    g.setColour(juce::Colours::limegreen);
    g.drawText(outText, getWidth() - 180, 12, 164, 20, juce::Justification::right);

    // --- Scrolling pitch graph ---
    const auto gb = graphBounds();
    g.setColour(juce::Colour(0xff181818));
    g.fillRoundedRectangle(gb.toFloat(), 6.0f);
    g.setColour(juce::Colours::grey);
    g.drawRoundedRectangle(gb.toFloat(), 6.0f, 1.0f);

    const auto history = processor.getHistory();
    if (history.size() >= 2)
    {
        float lo = 1e9f, hi = -1e9f;
        for (const auto& pt : history)
        {
            if (pt.voiced && pt.detectedMidi > 0.0f)
            {
                lo = juce::jmin(lo, juce::jmin(pt.detectedMidi, pt.correctedMidi));
                hi = juce::jmax(hi, juce::jmax(pt.detectedMidi, pt.correctedMidi));
            }
        }
        if (hi > lo)
        {
            lo -= 2.0f;
            hi += 2.0f;
            auto yFor = [&](float midi) {
                const float t = juce::jlimit(0.0f, 1.0f, (midi - lo) / (hi - lo));
                return (float)gb.getBottom() - t * (float)gb.getHeight();
            };

            // Enabled-note lanes
            g.setFont(juce::FontOptions(10.0f));
            for (int m = (int)std::ceil(lo); m <= (int)std::floor(hi); ++m)
            {
                const int pc = ((m % 12) + 12) % 12;
                const bool enabled = *processor.apvts.getRawParameterValue(
                    juce::String("bypass") + PitcherCloneAudioProcessor::keyName(pc)) <= 0.5f;
                g.setColour(enabled ? juce::Colour(0x22ffffff) : juce::Colour(0x18ff4444));
                const float y = yFor((float)m);
                g.drawHorizontalLine((int)y, (float)gb.getX(), (float)gb.getRight());
                if (pc == 0 && enabled)
                {
                    g.setColour(juce::Colours::grey);
                    g.drawText("C" + juce::String((m / 12) - 1), (float)gb.getX() + 4.0f, y - 12.0f, 40.0f, 12.0f, juce::Justification::left);
                }
            }

            juce::Path inPath, outPath;
            for (size_t i = 0; i < history.size(); ++i)
            {
                const auto& pt = history[i];
                if (!pt.voiced || !(pt.detectedMidi > 0.0f))
                    continue;
                const float x = (float)gb.getX() + (float)i / (float)history.size() * (float)gb.getWidth();
                if (inPath.isEmpty())
                {
                    inPath.startNewSubPath(x, yFor(pt.detectedMidi));
                    outPath.startNewSubPath(x, yFor(pt.correctedMidi));
                }
                else
                {
                    inPath.lineTo(x, yFor(pt.detectedMidi));
                    outPath.lineTo(x, yFor(pt.correctedMidi));
                }
            }
            g.setColour(juce::Colours::yellow);
            g.strokePath(inPath, juce::PathStrokeType(1.5f));
            g.setColour(juce::Colours::limegreen);
            g.strokePath(outPath, juce::PathStrokeType(1.5f));
        }
    }
    else
    {
        g.setColour(juce::Colours::grey);
        g.setFont(juce::FontOptions(14.0f));
        g.drawText("Play a monophonic signal (voice / lead instrument)", gb, juce::Justification::centred);
    }

    // --- Piano (click notes to enable/disable them) ---
    const auto pb = pianoBounds();
    const float whiteW = (float)pb.getWidth() / (float)(pianoOctaves * 7);
    const int whitePitchClasses[7] = { 0, 2, 4, 5, 7, 9, 11 };

    // White keys
    int whiteIndex = 0;
    for (int oct = 0; oct < pianoOctaves; ++oct)
    {
        for (int w = 0; w < 7; ++w, ++whiteIndex)
        {
            const int pc = whitePitchClasses[w];
            const int midiNote = pianoBaseMidi + oct * 12 + pc;
            const bool enabled = *processor.apvts.getRawParameterValue(
                juce::String("bypass") + PitcherCloneAudioProcessor::keyName(pc)) <= 0.5f;
            juce::Rectangle<float> keyRect(
                (float)pb.getX() + (float)whiteIndex * whiteW,
                (float)pb.getY(),
                whiteW - 1.0f,
                (float)pb.getHeight());

            g.setColour(enabled ? juce::Colours::whitesmoke : juce::Colour(0xff8b3a3a));
            g.fillRect(keyRect);
            g.setColour(juce::Colours::black);
            g.drawRect(keyRect, 1.0f);

            g.setFont(juce::FontOptions(11.0f));
            g.setColour(enabled ? juce::Colours::black : juce::Colours::white);
            if (pc == 0)
                g.drawText("C" + juce::String((midiNote / 12) - 1),
                           keyRect.getX(), keyRect.getBottom() - 16.0f, whiteW, 14.0f, juce::Justification::centred);

            if (voiced && detMidi > 0.0f && (int)std::floor(detMidi + 0.5f) == midiNote)
            {
                g.setColour(juce::Colours::yellow);
                g.drawRect(keyRect.reduced(2.0f), 3.0f);
            }
            if (corMidi > 0.0f && (int)std::floor(corMidi + 0.5f) == midiNote)
            {
                g.setColour(juce::Colours::limegreen);
                g.fillRect(keyRect.getX() + 2.0f, keyRect.getBottom() - 22.0f, whiteW - 4.0f, 5.0f);
            }
        }
    }

    // Black keys
    int precedingWhites = 0;
    for (int i = 0; i < pianoOctaves * 12; ++i)
    {
        const int pc = i % 12;
        if (isBlackKey(pc))
        {
            const int midiNote = pianoBaseMidi + i;
            const bool enabled = *processor.apvts.getRawParameterValue(
                juce::String("bypass") + PitcherCloneAudioProcessor::keyName(pc)) <= 0.5f;
            const float bw = whiteW * 0.62f;
            juce::Rectangle<float> keyRect(
                (float)pb.getX() + (float)precedingWhites * whiteW - bw * 0.5f,
                (float)pb.getY(),
                bw,
                (float)pb.getHeight() * 0.62f);
            g.setColour(enabled ? juce::Colours::black : juce::Colour(0xffb03a3a));
            g.fillRect(keyRect);
            g.setColour(juce::Colours::grey);
            g.drawRect(keyRect, 1.0f);

            if (voiced && detMidi > 0.0f && (int)std::floor(detMidi + 0.5f) == midiNote)
            {
                g.setColour(juce::Colours::yellow);
                g.drawRect(keyRect.reduced(2.0f), 3.0f);
            }
            if (corMidi > 0.0f && (int)std::floor(corMidi + 0.5f) == midiNote)
            {
                g.setColour(juce::Colours::limegreen);
                g.fillRect(keyRect.getX() + 2.0f, keyRect.getBottom() - 8.0f, bw - 4.0f, 4.0f);
            }
        }
        else
        {
            ++precedingWhites;
        }
    }

    g.setColour(juce::Colours::grey);
    g.setFont(juce::FontOptions(12.0f));
    g.drawText("Click piano notes to enable / disable them in the scale  -  yellow = detected, green = corrected",
               pb.getX(), pb.getY() - 18, pb.getWidth(), 14, juce::Justification::left);

    // Knob labels are drawn by slider text boxes; add row caption
    g.setColour(juce::Colours::grey);
    g.drawText("Speed          Fine Tune          Pitch Ref A          Formant          Gender          Harmony Pan          Mix",
               16, 206, getWidth() - 32, 16, juce::Justification::centred);
}

void PitcherCloneEditor::resized()
{
    auto area = getLocalBounds();
    // Knob row
    auto knobs = area.removeFromTop(320).reduced(16, 0);
    knobs.removeFromTop(170); // graph + caption space
    const int knobW = knobs.getWidth() / 7;
    speedSlider.setBounds(knobs.removeFromLeft(knobW));
    fineTuneSlider.setBounds(knobs.removeFromLeft(knobW));
    pitchRefSlider.setBounds(knobs.removeFromLeft(knobW));
    formantSlider.setBounds(knobs.removeFromLeft(knobW));
    genderSlider.setBounds(knobs.removeFromLeft(knobW));
    panSlider.setBounds(knobs.removeFromLeft(knobW));
    mixSlider.setBounds(knobs.removeFromLeft(knobW));

    // Buttons / presets row (below knobs, above piano)
    auto row = juce::Rectangle<int>(16, getHeight() - 190, getWidth() - 32, 28);
    bypassButton.setBounds(row.removeFromLeft(110));
    midiButton.setBounds(row.removeFromLeft(90));
    harmonizeButton.setBounds(row.removeFromLeft(120));
    harmonyIntervalBox.setBounds(row.removeFromLeft(150));
    row.removeFromLeft(12);
    presetChromatic.setBounds(row.removeFromLeft(105));
    presetMajor.setBounds(row.removeFromLeft(95));
    presetMinor.setBounds(row.removeFromLeft(95));
    presetPenta.setBounds(row.removeFromLeft(120));
}
