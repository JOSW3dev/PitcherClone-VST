#include "PluginEditor.h"
#include <cmath>

namespace
{
bool isBlackPc(int pc) { return pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10; }

juce::String centsText(float midi)
{
    if (!(midi > 0.0f))
        return "--";
    const float rounded = std::floor(midi + 0.5f);
    const int cents = (int)std::lround((midi - rounded) * 100.0f);
    return juce::String(cents >= 0 ? "+" : "") + juce::String(cents) + "c";
}
} // namespace

PitcherCloneEditor::PitcherCloneEditor(PitcherCloneAudioProcessor& p)
    : AudioProcessorEditor(p), processor(p)
{
    setSize(800, 540);
    scalePresetParam = dynamic_cast<juce::AudioParameterChoice*>(processor.apvts.getParameter("scalePreset"));

    // --- SCALE / KEY selectors (left of the note boxes, like Pitcher) ---
    scaleBox.addItemList({ "Chromatic", "Major", "Natural Minor", "Harmonic Minor", "Major Pentatonic",
                           "Minor Pentatonic", "Blues", "Dorian", "Mixolydian", "Custom" }, 1);
    scaleBox.setColour(juce::ComboBox::textColourId, juce::Colours::white);
    scaleBox.setColour(juce::ComboBox::backgroundColourId, juce::Colours::darkgrey);
    addAndMakeVisible(scaleBox);
    scaleAtt = std::make_unique<ComboAttachment>(processor.apvts, "scalePreset", scaleBox);

    addAndMakeVisible(keyMinus);
    addAndMakeVisible(keyPlus);
    keyMinus.onClick = [this] { setScaleRoot(scaleRootIndex() - 1); };
    keyPlus.onClick = [this] { setScaleRoot(scaleRootIndex() + 1); };

    // --- REF A (pitch reference, top right) ---
    pitchRefSlider.setSliderStyle(juce::Slider::LinearHorizontal);
    pitchRefSlider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 74, 20);
    pitchRefSlider.setColour(juce::Slider::textBoxTextColourId, juce::Colours::white);
    pitchRefSlider.setColour(juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    pitchRefSlider.setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    pitchRefAtt = std::make_unique<SliderAttachment>(processor.apvts, "pitchRef", pitchRefSlider);
    addAndMakeVisible(pitchRefSlider);

    // --- SPEED (left vertical) and FINE TUNE (right vertical), like Pitcher ---
    auto styleVertical = [](juce::Slider& s) {
        s.setSliderStyle(juce::Slider::LinearVertical);
        s.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
        s.setColour(juce::Slider::thumbColourId, juce::Colours::goldenrod);
        s.setColour(juce::Slider::trackColourId, juce::Colours::darkgrey);
    };
    styleVertical(speedSlider);
    styleVertical(fineTuneSlider);
    speedAtt = std::make_unique<SliderAttachment>(processor.apvts, "correctionSpeed", speedSlider);
    fineTuneAtt = std::make_unique<SliderAttachment>(processor.apvts, "fineTune", fineTuneSlider);
    addAndMakeVisible(speedSlider);
    addAndMakeVisible(fineTuneSlider);

    // --- Rotary knobs: GENDER (centre, under meter), FORMANT, harmonize PAN ---
    auto styleKnob = [](juce::Slider& s) {
        s.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        s.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 58, 16);
        s.setColour(juce::Slider::textBoxTextColourId, juce::Colours::white);
        s.setColour(juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
        s.setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    };
    styleKnob(formantSlider);
    styleKnob(genderSlider);
    styleKnob(panSlider);
    formantAtt = std::make_unique<SliderAttachment>(processor.apvts, "formant", formantSlider);
    genderAtt = std::make_unique<SliderAttachment>(processor.apvts, "gender", genderSlider);
    panAtt = std::make_unique<SliderAttachment>(processor.apvts, "pan", panSlider);
    addAndMakeVisible(formantSlider);
    addAndMakeVisible(genderSlider);
    addAndMakeVisible(panSlider);

    // --- REPLACE MIX (harmonize panel) ---
    mixSlider.setSliderStyle(juce::Slider::LinearHorizontal);
    mixSlider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 44, 18);
    mixSlider.setColour(juce::Slider::textBoxTextColourId, juce::Colours::white);
    mixSlider.setColour(juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    mixSlider.setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    mixAtt = std::make_unique<SliderAttachment>(processor.apvts, "mix", mixSlider);
    addAndMakeVisible(mixSlider);

    // --- Toggles: BYPASS / MIDI / HARMONIZE + OCTAVE -/+ ---
    for (auto* b : { &bypassButton, &midiButton, &harmonizeButton })
    {
        b->setColour(juce::ToggleButton::textColourId, juce::Colours::white);
        b->setColour(juce::ToggleButton::tickColourId, juce::Colours::limegreen);
        addAndMakeVisible(b);
    }
    latencyBox.addItemList({ "Low 1024", "Balanced 2048", "Quality 4096" }, 1);
    latencyBox.setColour(juce::ComboBox::textColourId, juce::Colours::white);
    latencyBox.setColour(juce::ComboBox::backgroundColourId, juce::Colours::darkgrey);
    latencyBox.setTooltip("Latency in samples (default Low 1024 = ~21 ms @ 48 kHz). Higher = better low-note detection.");
    addAndMakeVisible(latencyBox);
    latencyAtt = std::make_unique<ComboAttachment>(processor.apvts, "latencyMode", latencyBox);

    bypassAtt = std::make_unique<ButtonAttachment>(processor.apvts, "bypass", bypassButton);
    midiAtt = std::make_unique<ButtonAttachment>(processor.apvts, "midiEnable", midiButton);
    harmonizeAtt = std::make_unique<ButtonAttachment>(processor.apvts, "harmonize", harmonizeButton);
    harmonizeButton.onClick = [this] { resized(); repaint(); };

    addAndMakeVisible(octaveMinus);
    addAndMakeVisible(octavePlus);
    auto adjustOctave = [this](int delta) {
        if (auto* param = processor.apvts.getParameter("octaveShift"))
        {
            const int cur = (int)std::lround(*processor.apvts.getRawParameterValue("octaveShift"));
            const int next = juce::jlimit(-2, 2, cur + delta);
            param->setValueNotifyingHost(((float)next + 2.0f) / 4.0f);
        }
    };
    octaveMinus.onClick = [adjustOctave] { adjustOctave(-1); };
    octavePlus.onClick = [adjustOctave] { adjustOctave(1); };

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

int PitcherCloneEditor::scalePresetIndex() const
{
    return scalePresetParam != nullptr ? scalePresetParam->getIndex() : customPresetIndex;
}

int PitcherCloneEditor::scaleRootIndex() const
{
    return juce::jlimit(0, 11, (int)std::lround(*processor.apvts.getRawParameterValue("scaleRoot")));
}

void PitcherCloneEditor::setScalePreset(int idx)
{
    if (auto* param = processor.apvts.getParameter("scalePreset"))
        param->setValueNotifyingHost((float)idx / 9.0f);
}

void PitcherCloneEditor::setScaleRoot(int root)
{
    const int wrapped = ((root % 12) + 12) % 12;
    if (auto* param = processor.apvts.getParameter("scaleRoot"))
        param->setValueNotifyingHost((float)wrapped / 11.0f);
    repaint();
}

bool PitcherCloneEditor::effectiveNoteEnabled(int pc) const
{
    const int preset = scalePresetIndex();
    if (preset >= customPresetIndex)
    {
        const juce::String id = juce::String("bypass") + PitcherCloneAudioProcessor::keyName(pc);
        return *processor.apvts.getRawParameterValue(id) <= 0.5f;
    }

    static const int patterns[][7] = {
        { 0, 1, 2, 3, 4, 5, 6 }, { 0, 2, 4, 5, 7, 9, 11 }, { 0, 2, 3, 5, 7, 8, 10 },
        { 0, 2, 3, 5, 7, 8, 11 }, { 0, 2, 4, 7, 9, -1, -1 }, { 0, 3, 5, 7, 10, -1, -1 },
        { 0, 3, 5, 6, 7, 10, -1 }, { 0, 2, 3, 5, 7, 9, 10 }, { 0, 2, 4, 5, 7, 9, 10 },
    };
    if (preset == 0)
        return true;
    const int root = scaleRootIndex();
    const int rel = ((pc - root) % 12 + 12) % 12;
    for (int k = 0; k < 7; ++k)
        if (patterns[preset][k] == rel)
            return true;
    return false;
}

juce::Rectangle<int> PitcherCloneEditor::noteBoxesBounds() const
{
    return juce::Rectangle<int>(224, 118, getWidth() - 240, 44);
}

juce::Rectangle<int> PitcherCloneEditor::inputStripBounds() const
{
    const auto boxes = noteBoxesBounds();
    return juce::Rectangle<int>(boxes.getX(), boxes.getY() - 34, boxes.getWidth(), 18);
}

juce::Rectangle<int> PitcherCloneEditor::outputStripBounds() const
{
    const auto boxes = noteBoxesBounds();
    return juce::Rectangle<int>(boxes.getX(), boxes.getBottom() + 16, boxes.getWidth(), 18);
}

juce::Rectangle<int> PitcherCloneEditor::genderMeterBounds() const
{
    return juce::Rectangle<int>(getWidth() / 2 - 105, 268, 210, 108);
}

float PitcherCloneEditor::stripXForMidi(float midi, juce::Rectangle<int> strip) const
{
    float pcFloat = std::fmod(midi, 12.0f);
    if (pcFloat < 0.0f)
        pcFloat += 12.0f;
    const float t = juce::jlimit(0.0f, 1.0f, pcFloat / 12.0f);
    return (float)strip.getX() + t * (float)strip.getWidth();
}

int PitcherCloneEditor::pitchClassAt(const juce::Point<int>& pos) const
{
    const auto boxes = noteBoxesBounds();
    if (!boxes.contains(pos))
        return -1;
    const int pc = (int)((float)(pos.x - boxes.getX()) / (float)boxes.getWidth() * 12.0f);
    return juce::jlimit(0, 11, pc);
}

void PitcherCloneEditor::mouseDown(const juce::MouseEvent& e)
{
    const int pc = pitchClassAt(e.getPosition());
    if (pc < 0)
        return;

    const bool currentlyEnabled = effectiveNoteEnabled(pc);
    // Manual edits switch SCALE to Custom, like clicking notes on Pitcher.
    if (scalePresetIndex() < customPresetIndex)
        setScalePreset(customPresetIndex);

    const juce::String id = juce::String("bypass") + PitcherCloneAudioProcessor::keyName(pc);
    if (auto* param = processor.apvts.getParameter(id))
        param->setValueNotifyingHost(currentlyEnabled ? 1.0f : 0.0f);
    repaint();
}

void PitcherCloneEditor::paint(juce::Graphics& g)
{
    // Outer vintage frame (own drawing, no copied artwork)
    g.fillAll(juce::Colour(0xff6b4a2f));
    g.setColour(juce::Colour(0xff3a2a1c));
    g.fillRoundedRectangle(6.0f, 6.0f, (float)getWidth() - 12.0f, (float)getHeight() - 12.0f, 10.0f);
    g.setColour(juce::Colour(0xffc9a86a));
    g.drawRoundedRectangle(6.0f, 6.0f, (float)getWidth() - 12.0f, (float)getHeight() - 12.0f, 10.0f, 1.5f);

    const int innerX = 16;
    const int innerW = getWidth() - 32;

    // Header
    g.setColour(juce::Colour(0xffd8cfc0));
    g.setFont(juce::Font(22.0f, juce::Font::bold));
    g.drawText("P I T C H E R  C L O N E", innerX, 12, 340, 26, juce::Justification::left);
    g.setFont(juce::Font(11.0f));
    g.setColour(juce::Colours::grey);
    g.drawText("REF A (Hz)", getWidth() - 310, 12, 90, 14, juce::Justification::right);
    g.drawText("pitch correction  -  clean-room clone", innerX, 40, 400, 14, juce::Justification::left);

    // --- Scale section panel ---
    const juce::Rectangle<int> scalePanel(innerX, 62, innerW, 158);
    g.setColour(juce::Colour(0xff2b2b26));
    g.fillRoundedRectangle(scalePanel.toFloat(), 6.0f);
    g.setColour(juce::Colour(0xff8a7a52));
    g.drawRoundedRectangle(scalePanel.toFloat(), 6.0f, 1.0f);

    const bool voiced = processor.isVoiced();
    const float detMidi = processor.getDetectedMidi();
    const float corMidi = processor.getCorrectedMidi();

    g.setColour(juce::Colours::goldenrod);
    g.setFont(juce::Font(12.0f, juce::Font::bold));
    g.drawText("SCALE", innerX + 10, scalePanel.getY() + 8, 170, 16, juce::Justification::left);
    g.drawText("KEY", innerX + 10, scalePanel.getY() + 52, 50, 16, juce::Justification::left);
    g.drawText("A3 (Hz)", innerX + 10, scalePanel.getY() + 104, 90, 16, juce::Justification::left);

    // Reference-A readout (same value as the REF slider)
    const float refA = *processor.apvts.getRawParameterValue("pitchRef");
    g.setColour(juce::Colours::white);
    g.setFont(juce::Font(14.0f, juce::Font::bold));
    g.drawText(juce::String(refA, 1) + " Hz", innerX + 10, scalePanel.getY() + 122, 170, 18, juce::Justification::left);

    // Root key readout
    g.setFont(juce::Font(16.0f, juce::Font::bold));
    g.drawText(PitcherCloneAudioProcessor::keyName(scaleRootIndex()), innerX + 66, scalePanel.getY() + 50, 60, 20, juce::Justification::centred);

    // INPUT / OUTPUT strip labels
    const auto inStrip = inputStripBounds();
    const auto boxes = noteBoxesBounds();
    const auto outStrip = outputStripBounds();
    g.setFont(juce::Font(13.0f, juce::Font::bold));
    g.setColour(juce::Colours::goldenrod);
    g.drawText("INPUT PITCH", boxes.getX(), inStrip.getY() - 18, boxes.getWidth(), 16, juce::Justification::centred);
    g.drawText("OUTPUT PITCH", boxes.getX(), boxes.getBottom() + 2, boxes.getWidth(), 14, juce::Justification::centred);

    // Note names now (for the header readouts)
    g.setFont(juce::Font(13.0f, juce::Font::bold));
    g.setColour(juce::Colours::yellow);
    g.drawText(voiced && detMidi > 0.0f ? "IN  " + ScaleQuantizer::midiNoteName(detMidi) + " " + centsText(detMidi) : "IN  --",
               boxes.getX(), inStrip.getY() - 18, 150, 16, juce::Justification::left);
    g.setColour(juce::Colours::limegreen);
    g.drawText(corMidi > 0.0f ? "OUT " + ScaleQuantizer::midiNoteName(corMidi) + " " + centsText(corMidi) : "OUT --",
               boxes.getRight() - 190, inStrip.getY() - 18, 190, 16, juce::Justification::right);

    auto drawStrip = [&](juce::Rectangle<int> strip, float midi, bool isInput, bool active) {
        g.setColour(juce::Colour(0xff191919));
        g.fillRoundedRectangle(strip.toFloat(), 4.0f);
        g.setColour(juce::Colour(0xff6b5d3a));
        g.drawRoundedRectangle(strip.toFloat(), 4.0f, 1.0f);
        // Semitone ticks aligned with the note boxes below/above
        for (int i = 0; i <= 12; ++i)
        {
            const float x = (float)strip.getX() + (float)i / 12.0f * (float)strip.getWidth();
            g.drawVerticalLine((int)x, (float)strip.getY() + 3.0f, (float)strip.getBottom() - 3.0f);
        }
        if (active && midi > 0.0f)
        {
            const float x = stripXForMidi(midi, strip);
            g.setColour(isInput ? juce::Colours::yellow : juce::Colours::limegreen);
            g.drawVerticalLine((int)x, (float)strip.getY(), (float)strip.getBottom());
            juce::Path tri;
            if (isInput)
            {
                tri.startNewSubPath(x - 6.0f, (float)strip.getY() - 8.0f);
                tri.lineTo(x + 6.0f, (float)strip.getY() - 8.0f);
                tri.lineTo(x, (float)strip.getY() - 1.0f);
            }
            else
            {
                tri.startNewSubPath(x - 6.0f, (float)strip.getBottom() + 8.0f);
                tri.lineTo(x + 6.0f, (float)strip.getBottom() + 8.0f);
                tri.lineTo(x, (float)strip.getBottom() + 1.0f);
            }
            tri.closeSubPath();
            g.fillPath(tri);
        }
    };
    drawStrip(inStrip, detMidi, true, voiced);
    drawStrip(outStrip, corMidi, false, corMidi > 0.0f);

    // --- The 12 note boxes C C# D D# E F F# G G# A A# B (the Pitcher scale) ---
    const float boxW = (float)boxes.getWidth() / 12.0f;
    const int detPc = (voiced && detMidi > 0.0f) ? ScaleQuantizer::pitchClassOfMidi(detMidi) : -1;
    const int corPc = (corMidi > 0.0f) ? ScaleQuantizer::pitchClassOfMidi(corMidi) : -1;

    for (int pc = 0; pc < 12; ++pc)
    {
        juce::Rectangle<float> box((float)boxes.getX() + (float)pc * boxW + 2.0f,
                                   (float)boxes.getY() + 2.0f,
                                   boxW - 4.0f,
                                   (float)boxes.getHeight() - 4.0f);
        const bool enabled = effectiveNoteEnabled(pc);
        const bool black = isBlackPc(pc);

        if (enabled)
            g.setColour(black ? juce::Colour(0xffb98a3e) : juce::Colour(0xffe8d9b0));
        else
            g.setColour(juce::Colour(0xff3d3a33));
        g.fillRoundedRectangle(box, 4.0f);

        g.setColour(enabled ? juce::Colour(0xffc9a86a) : juce::Colour(0xff777777));
        g.drawRoundedRectangle(box, 4.0f, 1.5f);

        if (pc == detPc)
        {
            g.setColour(juce::Colours::yellow);
            g.drawRoundedRectangle(box.reduced(2.0f), 4.0f, 2.5f);
        }
        if (pc == corPc)
        {
            g.setColour(juce::Colours::limegreen);
            g.drawRoundedRectangle(box.reduced(5.0f), 3.0f, 2.0f);
        }

        g.setColour(enabled ? juce::Colours::black : juce::Colours::grey);
        g.setFont(juce::Font(boxW * 0.42f, juce::Font::bold));
        g.drawText(PitcherCloneAudioProcessor::keyName(pc), box, juce::Justification::centred);
    }

    g.setColour(juce::Colours::grey);
    g.setFont(juce::Font(11.0f));
    g.drawText("Click a note to enable / disable it in the scale", boxes.getX(), outputStripBounds().getBottom() + 4,
               boxes.getWidth(), 14, juce::Justification::centred);

    // --- Lower section ---
    const bool harmonizeOn = harmonizeButton.getToggleState();

    if (!harmonizeOn)
    {
        g.setColour(juce::Colours::goldenrod);
        g.setFont(juce::Font(13.0f, juce::Font::bold));
        g.drawText("SPEED", 16, 432, 70, 16, juce::Justification::centred);
        g.drawText("FINE TUNE", getWidth() - 86, 432, 70, 16, juce::Justification::centred);
        g.setFont(juce::Font(10.0f));
        g.setColour(juce::Colours::grey);
        g.drawText("correction speed", 16, 448, 70, 12, juce::Justification::centred);
        g.drawText("cents", getWidth() - 86, 448, 70, 12, juce::Justification::centred);
    }
    else
    {
        g.setColour(juce::Colours::goldenrod);
        g.setFont(juce::Font(13.0f, juce::Font::bold));
        g.drawText("STEREO SPREAD", 16, 232, 170, 16, juce::Justification::centred);
        g.drawText("REPLACE MIX", 16, 382, 170, 16, juce::Justification::left);
        g.setFont(juce::Font(10.0f));
        g.setColour(juce::Colours::grey);
        g.drawText("voice panning", 16, 248, 170, 12, juce::Justification::centred);
    }

    // GENDER analog meter with needle (own drawing)
    const auto meter = genderMeterBounds();
    g.setColour(juce::Colour(0xffd8cfc0));
    g.fillRoundedRectangle(meter.toFloat(), 10.0f);
    g.setColour(juce::Colours::black);
    g.setFont(juce::Font(13.0f, juce::Font::bold));
    g.drawText("GENDER", meter.getX(), meter.getY() + 34, meter.getWidth(), 18, juce::Justification::centred);
    g.setFont(juce::Font(11.0f));
    g.drawText("MALE", meter.getX() + 8, meter.getBottom() - 26, 60, 16, juce::Justification::left);
    g.drawText("FEMALE", meter.getRight() - 68, meter.getBottom() - 26, 60, 16, juce::Justification::right);

    const float genderVal = *processor.apvts.getRawParameterValue("gender"); // -100..100
    {
        const juce::Point<float> centre((float)meter.getCentreX(), (float)meter.getY() + 78.0f);
        const float radius = 72.0f;
        for (int i = 0; i <= 10; ++i)
        {
            const float t = (float)i / 10.0f;
            const float ang = 3.14159265f * (1.0f - t); // PI .. 0
            const float x1 = centre.x + std::cos(ang) * radius;
            const float y1 = centre.y - std::sin(ang) * radius;
            const float x2 = centre.x + std::cos(ang) * (radius - 10.0f);
            const float y2 = centre.y - std::sin(ang) * (radius - 10.0f);
            g.drawLine(x1, y1, x2, y2, 1.5f);
        }
        const float t = juce::jlimit(0.0f, 1.0f, (genderVal + 100.0f) / 200.0f);
        const float ang = 3.14159265f * (1.0f - t);
        juce::Point<float> tip(centre.x + std::cos(ang) * (radius - 4.0f),
                               centre.y - std::sin(ang) * (radius - 4.0f));
        g.setColour(juce::Colours::darkred);
        g.drawLine(centre.x, centre.y, tip.x, tip.y, 2.5f);
        g.fillEllipse(centre.x - 5.0f, centre.y - 5.0f, 10.0f, 10.0f);
    }

    g.setColour(juce::Colours::goldenrod);
    g.setFont(juce::Font(12.0f, juce::Font::bold));
    g.drawText("GENDER", getWidth() / 2 - 60, 382, 120, 14, juce::Justification::centred);
    g.drawText("FORMANT", getWidth() - 190, 382, 120, 14, juce::Justification::centred);

    // OCTAVES readout
    const int oct = (int)std::lround(*processor.apvts.getRawParameterValue("octaveShift"));
    g.setColour(juce::Colours::white);
    g.setFont(juce::Font(15.0f, juce::Font::bold));
    g.drawText((oct > 0 ? "+" : "") + juce::String(oct), getWidth() / 2 + 62, 492, 40, 18, juce::Justification::centred);
    g.setFont(juce::Font(10.0f));
    g.setColour(juce::Colours::grey);
    g.drawText("OCTAVES", getWidth() / 2 + 2, 478, 120, 12, juce::Justification::centred);
    g.drawText("LATENCY", 136, 474, 176, 12, juce::Justification::centred);
}

void PitcherCloneEditor::resized()
{
    const bool harmonizeOn = harmonizeButton.getToggleState();

    // Header REF slider
    pitchRefSlider.setBounds(getWidth() - 240, 20, 220, 24);

    // Scale section controls (left column)
    scaleBox.setBounds(16, 86, 190, 24);
    keyMinus.setBounds(16, 126, 34, 24);
    keyPlus.setBounds(172, 126, 34, 24);

    // Lower section
    speedSlider.setVisible(!harmonizeOn);
    if (!harmonizeOn)
        speedSlider.setBounds(28, 256, 44, 164);

    fineTuneSlider.setBounds(getWidth() - 72, 256, 44, 164);

    genderSlider.setBounds(getWidth() / 2 - 55, 396, 110, 72);
    formantSlider.setBounds(getWidth() - 185, 396, 110, 72);

    panSlider.setVisible(harmonizeOn);
    mixSlider.setVisible(harmonizeOn);
    if (harmonizeOn)
    {
        panSlider.setBounds(52, 256, 104, 104);   // STEREO SPREAD knob (pan param)
        mixSlider.setBounds(16, 404, 170, 24);    // REPLACE MIX
    }

    bypassButton.setBounds(16, 488, 110, 26);
    latencyBox.setBounds(136, 488, 176, 26);
    midiButton.setBounds(322, 488, 100, 28);
    octaveMinus.setBounds(getWidth() / 2 + 32, 488, 28, 28);
    octavePlus.setBounds(getWidth() / 2 + 104, 488, 28, 28);
    harmonizeButton.setBounds(getWidth() / 2 + 164, 488, 140, 28);
}
