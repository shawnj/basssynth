#include "PatternEditor.h"

namespace
{
const juce::Colour noteColour { 0xffffa64d };
const juce::Colour octaveColour { 0xff5ac8fa };
const juce::Colour accentColour { 0xffff6b81 };
const juce::Colour slideColour { 0xffc58cff };
const juce::Colour tieColour { 0xff7ad67a };
const juce::Colour playheadColour { 0xff4da3ff };

const char* const rowNames[] { "C'", "B", "A#", "A", "G#", "G", "F#", "F", "E", "D#", "D", "C#", "C" };
const char* const controlNames[] { "Up", "Down", "Accent", "Slide", "Tie" };

bool isBlackKey (int note)
{
    const int n = note % 12;
    return n == 1 || n == 3 || n == 6 || n == 8 || n == 10;
}

int noteForRow (int row) { return basssynth::kMaxNote - row; }
int rowForNote (int note) { return basssynth::kMaxNote - note; }
} // namespace

PatternEditor::PatternEditor()
{
    patterns[0] = basssynth::starterPattern();

    titleLabel.setFont (juce::FontOptions (15.0f, juce::Font::bold));
    addAndMakeVisible (titleLabel);

    for (int i = 0; i < basssynth::kNumPatterns; ++i)
    {
        auto& b = slotButtons[(size_t) i];
        b.setButtonText (juce::String (i + 1));
        b.setClickingTogglesState (true);
        b.setRadioGroupId (4001);
        b.setColour (juce::TextButton::buttonOnColourId, playheadColour);
        b.setTooltip ("Pattern " + juce::String (i + 1));
        b.onClick = [this, i] { selectPattern (i); };
        addAndMakeVisible (b);
    }

    lengthSlider.setRange (basssynth::kMinSteps, basssynth::kMaxSteps, 1.0);
    lengthSlider.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 36, 22);
    lengthSlider.setTooltip ("How many steps the pattern plays before it repeats");
    lengthSlider.onValueChange = [this]
    {
        edit().length = basssynth::clampSteps ((int) lengthSlider.getValue());
        patternEdited();
    };

    transposeSlider.setRange (basssynth::kMinTranspose, basssynth::kMaxTranspose, 1.0);
    transposeSlider.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 36, 22);
    transposeSlider.setTooltip ("Moves the whole pattern up or down, in semitones");
    transposeSlider.textFromValueFunction = [] (double v)
    {
        const int st = juce::roundToInt (v);
        return (st > 0 ? "+" : "") + juce::String (st);
    };
    transposeSlider.onValueChange = [this]
    {
        edit().transpose = basssynth::clampTranspose ((int) transposeSlider.getValue());
        patternEdited();
    };

    swingKnob.setRange (basssynth::kStraightSwing, basssynth::kMaxSwing, 0.5);
    swingKnob.setValue (basssynth::kStraightSwing, juce::dontSendNotification);
    swingKnob.textFromValueFunction = [] (double v) { return juce::String (v, 1) + "%"; };
    swingKnob.setDoubleClickReturnValue (true, basssynth::kStraightSwing);
    swingKnob.setTooltip ("Swing: delays every second step. 50% is straight, 66% a triplet feel (double-click for straight)");
    swingKnob.setColour (juce::Slider::rotarySliderFillColourId, playheadColour);
    swingKnob.setLookAndFeel (&knobLook);
    swingKnob.addMouseListener (this, false);
    swingKnob.onDragEnd = [this] { updateSwingCaption(); };
    swingKnob.onValueChange = [this]
    {
        updateSwingCaption();
        if (onSwingChanged)
            onSwingChanged (swingKnob.getValue());
    };

    swingLabel.setFont (juce::FontOptions (11.0f));
    swingLabel.setJustificationType (juce::Justification::centredLeft);
    swingLabel.setColour (juce::Label::textColourId, juce::Colours::white.withAlpha (0.65f));
    swingLabel.setInterceptsMouseClicks (false, false);

    clearButton.setTooltip ("Turn every step of this pattern into a rest");
    clearButton.onClick = [this]
    {
        const auto length = edit().length;
        edit() = {};
        edit().length = length;
        patternEdited();
    };

    randomButton.setTooltip ("Make up a new line for this pattern (keeps its length and transpose)");
    randomButton.onClick = [this]
    {
        edit() = basssynth::randomPattern ((uint32_t) juce::Random::getSystemRandom().nextInt(), edit().length, edit().transpose);
        patternEdited();
    };

    copyButton.setTooltip ("Copy this pattern");
    copyButton.onClick = [this]
    {
        clipboard = getPattern();
        hasClipboard = true;
        pasteButton.setEnabled (true);
    };

    pasteButton.setTooltip ("Replace this pattern with the copied one");
    pasteButton.setEnabled (false);
    pasteButton.onClick = [this]
    {
        if (! hasClipboard)
            return;
        edit() = clipboard;
        patternEdited();
    };

    for (auto* c : std::initializer_list<juce::Component*> { &lengthLabel, &lengthSlider, &transposeLabel, &transposeSlider,
                                                              &swingKnob, &swingLabel, &clearButton, &randomButton,
                                                              &copyButton, &pasteButton, &grid })
        addAndMakeVisible (c);

    for (auto* l : { &lengthLabel, &transposeLabel })
        l->setJustificationType (juce::Justification::centredRight);

    refreshControls();
    updateSwingCaption();
}

void PatternEditor::setPatterns (const Patterns& newPatterns, int index)
{
    for (size_t i = 0; i < patterns.size(); ++i)
        patterns[i] = basssynth::clampPattern (newPatterns[i]);
    current = juce::jlimit (0, basssynth::kNumPatterns - 1, index);
    refreshControls();
}

void PatternEditor::setSwing (double swing)
{
    swingKnob.setValue (basssynth::clampSwing (swing), juce::dontSendNotification);
    updateSwingCaption();
}

void PatternEditor::setPlayheadStep (int step)
{
    if (step != playhead)
    {
        playhead = step;
        grid.repaint();
    }
}

void PatternEditor::selectPattern (int index)
{
    if (index == current)
        return;
    current = index;
    refreshControls();
    if (onPatternChanged)
        onPatternChanged();
}

void PatternEditor::patternEdited()
{
    edit() = basssynth::clampPattern (getPattern());
    refreshControls();
    if (onPatternChanged)
        onPatternChanged();
}

void PatternEditor::refreshControls()
{
    slotButtons[(size_t) current].setToggleState (true, juce::dontSendNotification);
    lengthSlider.setValue (getPattern().length, juce::dontSendNotification);
    transposeSlider.setValue (getPattern().transpose, juce::dontSendNotification);
    updateSlotButtons();
    grid.repaint();
}

void PatternEditor::updateSlotButtons()
{
    // Slots with something in them stand out from empty ones.
    for (int i = 0; i < basssynth::kNumPatterns; ++i)
    {
        auto& b = slotButtons[(size_t) i];
        const bool empty = patterns[(size_t) i].isSilent();
        b.setColour (juce::TextButton::textColourOffId, juce::Colours::white.withAlpha (empty ? 0.4f : 0.95f));
    }
}

void PatternEditor::updateSwingCaption (const juce::Component* leaving)
{
    const bool showValue = swingKnob.isMouseButtonDown() || (&swingKnob != leaving && swingKnob.isMouseOver());
    swingLabel.setText (showValue ? swingKnob.getTextFromValue (swingKnob.getValue()) : juce::String ("Swing"),
                        juce::dontSendNotification);
}

void PatternEditor::mouseEnter (const juce::MouseEvent&) { updateSwingCaption(); }
void PatternEditor::mouseExit (const juce::MouseEvent& e) { updateSwingCaption (e.eventComponent); }
void PatternEditor::mouseUp (const juce::MouseEvent&) { updateSwingCaption(); }

void PatternEditor::paint (juce::Graphics& g)
{
    g.setColour (findColour (juce::ResizableWindow::backgroundColourId).brighter (0.06f));
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 6.0f);
}

void PatternEditor::resized()
{
    auto area = getLocalBounds().reduced (10, 8);

    auto top = area.removeFromTop (28);
    titleLabel.setBounds (top.removeFromLeft (70));
    for (auto& b : slotButtons)
    {
        b.setBounds (top.removeFromLeft (30));
        top.removeFromLeft (3);
    }

    top.removeFromLeft (10);
    lengthLabel.setBounds (top.removeFromLeft (46));
    lengthSlider.setBounds (top.removeFromLeft (96));
    transposeLabel.setBounds (top.removeFromLeft (74));
    transposeSlider.setBounds (top.removeFromLeft (96));
    top.removeFromLeft (10);
    swingKnob.setBounds (top.removeFromLeft (28));
    swingLabel.setBounds (top.removeFromLeft (48));

    pasteButton.setBounds (top.removeFromRight (56));
    top.removeFromRight (4);
    copyButton.setBounds (top.removeFromRight (56));
    top.removeFromRight (4);
    randomButton.setBounds (top.removeFromRight (66));
    top.removeFromRight (4);
    clearButton.setBounds (top.removeFromRight (56));

    area.removeFromTop (8);
    grid.setBounds (area);
}

// ---------------------------------------------------------------------------
// Step grid

int PatternEditor::StepGrid::numColumns() const
{
    // 16 steps fill the width; longer patterns make the columns narrower.
    return juce::jmax (16, editor.getPattern().length);
}

float PatternEditor::StepGrid::rowHeight() const
{
    // Note rows, a gap the height of half a row, then the control rows.
    return (float) getHeight() / ((float) (numNoteRows + numControlRows) + 0.5f);
}

float PatternEditor::StepGrid::controlTop() const
{
    return rowHeight() * ((float) numNoteRows + 0.5f);
}

juce::Rectangle<float> PatternEditor::StepGrid::cellBounds (int step, int row) const
{
    const float colW = ((float) getWidth() - labelWidth()) / (float) numColumns();
    const float y = row < numNoteRows ? rowHeight() * (float) row : controlTop() + rowHeight() * (float) (row - numNoteRows);
    return { labelWidth() + colW * (float) step, y, colW, rowHeight() };
}

PatternEditor::StepGrid::Cell PatternEditor::StepGrid::cellAt (juce::Point<int> p) const
{
    Cell c;
    const float colW = ((float) getWidth() - labelWidth()) / (float) numColumns();
    if ((float) p.x < labelWidth() || colW <= 0.0f)
        return c;

    c.step = juce::jlimit (0, editor.getPattern().length - 1, (int) (((float) p.x - labelWidth()) / colW));

    const auto y = (float) p.y;
    if (y < rowHeight() * (float) numNoteRows)
        c.noteRow = juce::jlimit (0, numNoteRows - 1, (int) (y / rowHeight()));
    else if (y >= controlTop())
        c.controlRow = juce::jlimit (0, numControlRows - 1, (int) ((y - controlTop()) / rowHeight()));
    return c;
}

void PatternEditor::StepGrid::paint (juce::Graphics& g)
{
    const auto& pattern = editor.getPattern();
    const int columns = numColumns();
    const float gridRight = (float) getWidth();

    // Row backgrounds and labels.
    g.setFont (juce::FontOptions (11.0f));
    for (int row = 0; row < numNoteRows + numControlRows; ++row)
    {
        const bool noteRow = row < numNoteRows;
        auto r = cellBounds (0, row).withLeft (0.0f).withRight (gridRight);
        const auto shade = noteRow && isBlackKey (noteForRow (row)) ? 0.20f : 0.32f;
        g.setColour (juce::Colours::black.withAlpha (shade));
        g.fillRect (r.withLeft (labelWidth()).reduced (0.0f, 0.5f));

        g.setColour (juce::Colours::white.withAlpha (noteRow ? 0.55f : 0.7f));
        g.drawText (noteRow ? rowNames[row] : controlNames[row - numNoteRows],
                    r.withWidth (labelWidth() - 6.0f), juce::Justification::centredRight);
    }

    // Beat lines every four steps, and the area past the pattern's length.
    for (int step = 0; step <= columns; ++step)
    {
        const auto x = cellBounds (step, 0).getX();
        g.setColour (juce::Colours::white.withAlpha (step % 4 == 0 ? 0.18f : 0.06f));
        g.drawVerticalLine ((int) x, 0.0f, (float) getHeight());
    }
    if (pattern.length < columns)
    {
        const auto x = cellBounds (pattern.length, 0).getX();
        g.setColour (juce::Colours::black.withAlpha (0.45f));
        g.fillRect (juce::Rectangle<float> (x, 0.0f, gridRight - x, (float) getHeight()));
    }

    // Playhead.
    if (editor.playhead >= 0 && editor.playhead < pattern.length)
    {
        const auto col = cellBounds (editor.playhead, 0);
        g.setColour (playheadColour.withAlpha (0.18f));
        g.fillRect (col.withHeight ((float) getHeight()));
    }

    // The note each step sounds: its own, or for a tied step the note it carries on.
    auto soundingNote = [&pattern] (int step)
    {
        const int source = basssynth::noteSourceStep (pattern, step);
        return source >= 0 ? pattern.steps[(size_t) source].note : -1;
    };

    // Slides: a line from each sliding note to the next step's note.
    for (int step = 0; step + 1 < pattern.length; ++step)
    {
        const auto& s = pattern.steps[(size_t) step];
        const auto& next = pattern.steps[(size_t) step + 1];
        const int fromNote = soundingNote (step), toNote = soundingNote (step + 1);
        if (! s.slide || next.tie || ! next.gate || fromNote < 0 || toNote < 0)
            continue;

        const auto from = cellBounds (step, rowForNote (fromNote)).getCentre();
        const auto to = cellBounds (step + 1, rowForNote (toNote)).getCentre();
        g.setColour (slideColour.withAlpha (0.8f));
        g.drawLine ({ from, to }, 2.5f);
    }

    // Notes and switches.
    for (int step = 0; step < pattern.length; ++step)
    {
        const auto& s = pattern.steps[(size_t) step];
        const bool here = step == editor.playhead;

        if (s.tie)
        {
            // A tied step stretches the note before it across this column.
            if (const int note = soundingNote (step); note >= 0)
            {
                auto cell = cellBounds (step, rowForNote (note)).reduced (0.0f, 1.5f).withTrimmedRight (2.0f);
                g.setColour (here ? noteColour.brighter (0.4f) : noteColour.darker (0.35f));
                g.fillRect (cell.withTrimmedLeft (-2.0f));
            }
        }
        else if (s.gate)
        {
            auto cell = cellBounds (step, rowForNote (s.note)).reduced (2.0f, 1.5f);
            g.setColour (here ? noteColour.brighter (0.4f) : (s.accent ? noteColour.brighter (0.15f) : noteColour.darker (0.1f)));
            g.fillRoundedRectangle (cell, 3.0f);
            if (s.octave != 0)
            {
                g.setColour (juce::Colours::black.withAlpha (0.7f));
                g.drawText (s.octave > 0 ? "+" : "-", cell, juce::Justification::centred);
            }
        }

        auto drawSwitch = [&] (int controlRow, bool on, juce::Colour colour, bool enabled)
        {
            auto cell = cellBounds (step, numNoteRows + controlRow).reduced (3.0f, 2.5f);
            if (on)
            {
                g.setColour (enabled ? colour : colour.withAlpha (0.35f));
                g.fillRoundedRectangle (cell, 3.0f);
            }
            else
            {
                g.setColour (juce::Colours::white.withAlpha (enabled ? 0.12f : 0.05f));
                g.drawRoundedRectangle (cell, 3.0f, 1.0f);
            }
        };

        drawSwitch (upRow, s.octave > 0, octaveColour, true);
        drawSwitch (downRow, s.octave < 0, octaveColour, true);
        drawSwitch (accentRow, s.accent, accentColour, s.gate && ! s.tie);
        drawSwitch (slideRow, s.slide, slideColour, s.isActive());
        drawSwitch (tieRow, s.tie, tieColour, true);
    }
}

void PatternEditor::StepGrid::apply (const Cell& c, bool first)
{
    auto& s = editor.edit().steps[(size_t) c.step];
    bool changed = false;

    if (mode == Mode::draw && c.noteRow >= 0)
    {
        const int note = noteForRow (c.noteRow);
        changed = ! s.gate || s.tie || s.note != note;
        s.gate = true;
        s.tie = false;
        s.note = note;

        if ((changed || first) && editor.onAudition && (c.step != lastStep || note != lastNote))
            editor.onAudition (basssynth::midiNoteFor (s, editor.getPattern().transpose), s.accent);
        lastNote = note;
    }
    else if (mode == Mode::erase && c.noteRow >= 0)
    {
        changed = s.gate || s.tie;
        s.gate = false;
        s.tie = false;
        s.accent = false;
        s.slide = false;
    }
    else if (mode == Mode::toggle && c.controlRow == toggleRow)
    {
        const auto before = s;
        switch (toggleRow)
        {
            case upRow: if (toggleValue) s.octave = 1; else if (s.octave > 0) s.octave = 0; break;
            case downRow: if (toggleValue) s.octave = -1; else if (s.octave < 0) s.octave = 0; break;
            case accentRow: if (s.gate && ! s.tie) s.accent = toggleValue; break;
            case slideRow: if (s.isActive()) s.slide = toggleValue; break;
            case tieRow: s.tie = toggleValue; break;
            default: break;
        }
        changed = ! (before == s);
    }

    lastStep = c.step;
    if (changed)
        editor.patternEdited();
}

void PatternEditor::StepGrid::mouseDown (const juce::MouseEvent& e)
{
    const auto c = cellAt (e.getPosition());
    mode = Mode::none;
    lastStep = lastNote = -1;
    if (c.step < 0)
        return;

    const auto& s = editor.getPattern().steps[(size_t) c.step];

    if (c.noteRow >= 0)
    {
        // Clicking the lit note (or a tie's stretch of it) makes the step a
        // rest; anywhere else sets the note.
        const int source = basssynth::noteSourceStep (editor.getPattern(), c.step);
        const bool lit = source >= 0 && editor.getPattern().steps[(size_t) source].note == noteForRow (c.noteRow);
        mode = lit && s.isActive() ? Mode::erase : Mode::draw;
    }
    else if (c.controlRow >= 0)
    {
        mode = Mode::toggle;
        toggleRow = c.controlRow;
        switch (toggleRow)
        {
            case upRow: toggleValue = s.octave <= 0; break;
            case downRow: toggleValue = s.octave >= 0; break;
            case accentRow: toggleValue = ! s.accent; break;
            case slideRow: toggleValue = ! s.slide; break;
            case tieRow: toggleValue = ! s.tie; break;
            default: break;
        }
    }

    apply (c, true);
}

void PatternEditor::StepGrid::mouseDrag (const juce::MouseEvent& e)
{
    if (mode == Mode::none)
        return;

    const auto c = cellAt (e.getPosition());
    if (c.step < 0)
        return;

    // Drawing follows the pointer to whatever note row it is over.
    if (mode == Mode::draw && c.noteRow >= 0 && (c.step != lastStep || noteForRow (c.noteRow) != lastNote))
        apply (c, false);
    else if (c.step != lastStep)
        apply (c, false);
}

void PatternEditor::StepGrid::mouseUp (const juce::MouseEvent&)
{
    if (mode == Mode::draw && editor.onAuditionEnd)
        editor.onAuditionEnd();
    mode = Mode::none;
}
