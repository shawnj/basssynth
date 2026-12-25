#include "PatternEditor.h"

#include "MidiMap.h"

namespace
{
const juce::Colour noteColour { 0xffffa64d };
const juce::Colour octaveColour { 0xff5ac8fa };
const juce::Colour accentColour { 0xffff6b81 };
const juce::Colour slideColour { 0xffc58cff };
const juce::Colour tieColour { 0xff7ad67a };
const juce::Colour playheadColour { 0xff4da3ff };
const juce::Colour laneColour { 0xffe6d45a };

const char* const rowNames[] { "C'", "B", "A#", "A", "G#", "G", "F#", "F", "E", "D#", "D", "C#", "C" };
const char* const controlNames[] { "Up", "Down", "Accent", "Slide", "Tie" };

bool isBlackKey (int note)
{
    const int n = note % 12;
    return n == 1 || n == 3 || n == 6 || n == 8 || n == 10;
}

int noteForRow (int row) { return basssynth::kMaxNote - row; }
int rowForNote (int note) { return basssynth::kMaxNote - note; }

juce::String laneValueText (int value)
{
    if (value == basssynth::kNoLaneValue)
        return "Knob";
    const double hz = basssynth::ccToParamValue (basssynth::cutoff, value);
    return hz >= 1000.0 ? juce::String (hz / 1000.0, 2) + " kHz" : juce::String (juce::roundToInt (hz)) + " Hz";
}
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

    auto& smooth = grid.smoothKnob;
    smooth.setRange (0.0, basssynth::kMaxLaneSmooth, 1.0);
    smooth.setDoubleClickReturnValue (true, 0.0);
    smooth.setTooltip ("Smooth: how gradually the cutoff moves to each step's value in the lane, "
                       "from a quick 10 ms (0%) to a sweep across the whole step (100%). Double-click for 0%");
    smooth.setColour (juce::Slider::rotarySliderFillColourId, laneColour);
    smooth.setLookAndFeel (&knobLook);
    smooth.onValueChange = [this]
    {
        edit().cutoffSmooth = basssynth::clampLaneSmooth ((int) grid.smoothKnob.getValue());
        patternEdited();
    };
    smooth.onDragStart = [this] { grid.repaint(); };
    smooth.onDragEnd = [this] { grid.repaint(); };
    grid.addAndMakeVisible (smooth);

    clearButton.setTooltip ("Turn every step of this pattern into a rest and empty its cutoff lane");
    clearButton.onClick = [this]
    {
        const auto length = edit().length;
        edit() = {};
        edit().length = length;
        patternEdited();
    };

    randomButton.setTooltip ("Make up a new line for this pattern (keeps its length, transpose and cutoff lane)");
    randomButton.onClick = [this]
    {
        const auto lane = edit().cutoffLane;
        edit() = basssynth::randomPattern ((uint32_t) juce::Random::getSystemRandom().nextInt(), edit().length, edit().transpose);
        edit().cutoffLane = lane;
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

void PatternEditor::refresh (int currentIndex, double swing)
{
    if (isMouseButtonDown (true))
        return;

    if (currentIndex != current)
    {
        current = basssynth::clampPatternIndex (currentIndex);
        refreshControls();
    }
    if (! juce::approximatelyEqual (swing, getSwing()))
        setSwing (swing);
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
    if (onPatternSelected)
        onPatternSelected (index);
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
    grid.smoothKnob.setValue (getPattern().cutoffSmooth, juce::dontSendNotification);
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
    // Note rows, a gap the height of half a row, the control rows, another
    // half-row gap, then the cutoff lane.
    return (float) getHeight() / ((float) (numNoteRows + numControlRows) + 1.0f + laneRows);
}

juce::Rectangle<float> PatternEditor::StepGrid::laneBounds() const
{
    const float top = controlTop() + rowHeight() * ((float) numControlRows + 0.5f);
    return { labelWidth(), top, (float) getWidth() - labelWidth(), rowHeight() * laneRows };
}

juce::Rectangle<float> PatternEditor::StepGrid::laneCell (int step) const
{
    const auto lane = laneBounds();
    const auto col = cellBounds (step, 0);
    return { col.getX(), lane.getY(), col.getWidth(), lane.getHeight() };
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
    if (const auto lane = laneBounds(); y >= lane.getY())
    {
        const float n = (lane.getBottom() - y) / juce::jmax (1.0f, lane.getHeight());
        c.laneValue = juce::jlimit (0, basssynth::kMaxLaneValue, juce::roundToInt (n * (float) basssynth::kMaxLaneValue));
    }
    else if (y < rowHeight() * (float) numNoteRows)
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

    drawLane (g);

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

void PatternEditor::StepGrid::drawLane (juce::Graphics& g)
{
    const auto& pattern = editor.getPattern();
    const auto lane = laneBounds();

    g.setColour (juce::Colours::black.withAlpha (0.32f));
    g.fillRect (lane.reduced (0.0f, 0.5f));
    g.setColour (juce::Colours::white.withAlpha (0.06f));
    g.drawHorizontalLine ((int) lane.getCentreY(), lane.getX(), lane.getRight());

    // The label, and the value of the step under the pointer (or being drawn).
    const auto label = juce::Rectangle<float> (0.0f, lane.getY(), labelWidth() - 6.0f, lane.getHeight());
    // "Cutoff", or what the pointer is over: a step's value, or the Smooth knob's.
    juce::String text ("Cutoff");
    bool value = true;
    if (smoothKnob.isMouseButtonDown())
        text = juce::String (juce::roundToInt (smoothKnob.getValue())) + "%";
    else if (hoverLaneStep >= 0 && hoverLaneStep < pattern.length)
        text = laneValueText (basssynth::cutoffLaneValueAt (pattern, hoverLaneStep));
    else
        value = false;
    g.setColour (value ? laneColour.withAlpha (0.9f) : juce::Colours::white.withAlpha (0.7f));
    g.setFont (juce::FontOptions (value ? 10.0f : 11.0f));
    g.drawFittedText (text, label.withHeight (rowHeight()).toNearestInt(), juce::Justification::centredRight, 1, 0.7f);

    // A bar for each step with a value; a faint one where a step holds the value before it.
    for (int step = 0; step < pattern.length; ++step)
    {
        const int own = pattern.cutoffLane[(size_t) step];
        const int value = basssynth::cutoffLaneValueAt (pattern, step);
        if (value == basssynth::kNoLaneValue)
            continue;

        auto cell = laneCell (step).reduced (2.0f, 1.5f);
        const float h = cell.getHeight() * (float) value / (float) basssynth::kMaxLaneValue;
        const auto bar = cell.withTop (cell.getBottom() - juce::jmax (2.0f, h));
        const bool here = step == editor.playhead;

        if (own != basssynth::kNoLaneValue)
        {
            g.setColour (here ? laneColour.brighter (0.4f) : laneColour.withAlpha (0.85f));
            g.fillRoundedRectangle (bar, 2.0f);
        }
        else
        {
            g.setColour (laneColour.withAlpha (here ? 0.35f : 0.18f));
            g.fillRect (bar);
            g.setColour (laneColour.withAlpha (0.5f));
            g.drawHorizontalLine ((int) bar.getY(), bar.getX(), bar.getRight());
        }
    }
}

bool PatternEditor::StepGrid::setLaneSteps (int from, int fromValue, int to, int toValue)
{
    // A quick drag skips columns: fill the ones in between along a straight line.
    auto& lane = editor.edit().cutoffLane;
    const int dir = to >= from ? 1 : -1;
    bool changed = false;
    for (int step = from;; step += dir)
    {
        int value = toValue;
        if (toValue != basssynth::kNoLaneValue && fromValue != basssynth::kNoLaneValue && to != from)
            value = juce::roundToInt (juce::jmap ((float) (step - from), 0.0f, (float) (to - from), (float) fromValue, (float) toValue));

        changed = changed || lane[(size_t) step] != value;
        lane[(size_t) step] = value;
        if (step == to)
            break;
    }
    return changed;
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
    else if ((mode == Mode::laneDraw || mode == Mode::laneErase) && c.laneValue >= 0)
    {
        const int value = mode == Mode::laneDraw ? c.laneValue : basssynth::kNoLaneValue;
        const bool joined = ! first && lastStep >= 0;
        changed = setLaneSteps (joined ? lastStep : c.step, joined ? lastLaneValue : value, c.step, value);
        lastLaneValue = value;
        hoverLaneStep = c.step;
        if (! changed)
            repaint(); // the value shown by the label may still have moved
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

    if (c.laneValue >= 0)
    {
        mode = e.mods.isPopupMenu() || e.mods.isAltDown() ? Mode::laneErase : Mode::laneDraw;
    }
    else if (c.noteRow >= 0)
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

    const bool laneMode = mode == Mode::laneDraw || mode == Mode::laneErase;
    auto pos = e.getPosition();
    if (laneMode)
    {
        // Keep drawing the lane when the pointer strays above or below it.
        const auto lane = laneBounds();
        pos.y = juce::jlimit ((int) std::ceil (lane.getY()), (int) lane.getBottom(), pos.y);
        pos.x = juce::jmax ((int) std::ceil (labelWidth()), pos.x);
    }

    const auto c = cellAt (pos);
    if (c.step < 0)
        return;

    if (laneMode)
    {
        if (c.step != lastStep || c.laneValue != lastLaneValue)
            apply (c, false);
        return;
    }

    // Drawing follows the pointer to whatever note row it is over.
    if (mode == Mode::draw && c.noteRow >= 0 && (c.step != lastStep || noteForRow (c.noteRow) != lastNote))
        apply (c, false);
    else if (c.step != lastStep)
        apply (c, false);
}

void PatternEditor::StepGrid::mouseMove (const juce::MouseEvent& e)
{
    const auto c = cellAt (e.getPosition());
    const int step = c.laneValue >= 0 ? c.step : -1;
    if (step != hoverLaneStep)
    {
        hoverLaneStep = step;
        repaint (laneBounds().withX (0.0f).withWidth ((float) getWidth()).toNearestInt());
    }
}

void PatternEditor::StepGrid::mouseExit (const juce::MouseEvent&)
{
    if (mode == Mode::none && hoverLaneStep >= 0)
    {
        hoverLaneStep = -1;
        repaint();
    }
}

void PatternEditor::StepGrid::resized()
{
    // The Smooth knob sits under the lane's label.
    const auto lane = laneBounds();
    const float size = juce::jmin (labelWidth() - 14.0f, lane.getHeight() - rowHeight() - 2.0f);
    smoothKnob.setBounds (juce::Rectangle<float> (size, size)
                              .withCentre ({ (labelWidth() - 4.0f) * 0.5f + 4.0f, lane.getY() + rowHeight() + (lane.getHeight() - rowHeight()) * 0.5f })
                              .toNearestInt());
}

void PatternEditor::StepGrid::mouseUp (const juce::MouseEvent& e)
{
    if (mode == Mode::laneDraw || mode == Mode::laneErase)
        mouseMove (e);

    if (mode == Mode::draw && editor.onAuditionEnd)
        editor.onAuditionEnd();
    mode = Mode::none;
}
