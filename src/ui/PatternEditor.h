#pragma once

#include "Pattern.h"
#include "Timing.h"
#include "ui/KnobLook.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <functional>

// The pattern editor: eight pattern slots, the current pattern's length,
// transpose and swing, and a grid with one column per step.
//
// The grid's upper rows are a keyboard from C to the C above: click a cell to
// set the step's note (and turn the step on), click the lit cell again to
// make the step a rest, or drag to draw a line. The rows underneath switch
// each step's octave up or down, accent, slide and tie (a tied step carries
// on the note before it, for longer notes).
//
// Under those is the cutoff lane, one bar per step: click or drag to set the
// Cutoff for each step (the bar's height is the knob's travel, 0..127 like
// CC 74), right-click or Alt-drag to empty steps. An empty step holds the
// value before it; with the lane empty the Cutoff knob is in charge. The
// Smooth knob beside the lane sets how gradually the cutoff moves from one
// step's value to the next.
class PatternEditor final : public juce::Component
{
public:
    PatternEditor();

    using Patterns = std::array<basssynth::Pattern, basssynth::kNumPatterns>;

    // Replaces every pattern (used when a project opens). Does not notify.
    void setPatterns (const Patterns& patterns, int current);
    const Patterns& getPatterns() const { return patterns; }
    int getCurrentIndex() const { return current; }
    const basssynth::Pattern& getPattern() const { return patterns[(size_t) current]; }

    double getSwing() const { return swingKnob.getValue(); } // percent, 50 = straight
    void setSwing (double swing);                              // does not notify

    // Shows another pattern, or the swing, after a plugin's host changed it.
    // Does nothing while the user is drawing or turning the knob. Does not notify.
    void refresh (int currentIndex, double swing);

    void setPlayheadStep (int step); // -1 hides the playhead

    void paint (juce::Graphics& g) override;
    void resized() override;
    void mouseEnter (const juce::MouseEvent& e) override;
    void mouseExit (const juce::MouseEvent& e) override;
    void mouseUp (const juce::MouseEvent& e) override;

    // The current pattern was edited.
    std::function<void()> onPatternChanged;
    // Another pattern was chosen.
    std::function<void (int index)> onPatternSelected;
    std::function<void (double swing)> onSwingChanged;
    // A note cell is held down: play that step so it can be heard. Ends with onAuditionEnd.
    std::function<void (int midiNote, bool accent)> onAudition;
    std::function<void()> onAuditionEnd;

private:
    class StepGrid final : public juce::Component
    {
    public:
        explicit StepGrid (PatternEditor& owner) : editor (owner) {}
        void paint (juce::Graphics& g) override;
        void mouseDown (const juce::MouseEvent& e) override;
        void mouseDrag (const juce::MouseEvent& e) override;
        void mouseUp (const juce::MouseEvent& e) override;
        void mouseMove (const juce::MouseEvent& e) override;
        void mouseExit (const juce::MouseEvent& e) override;
        void resized() override;

        juce::Slider smoothKnob { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox };

        static constexpr int numNoteRows = basssynth::kMaxNote + 1;
        enum ControlRow { upRow = 0, downRow, accentRow, slideRow, tieRow, numControlRows };
        static constexpr float laneRows = 3.0f; // the cutoff lane's height, in rows

    private:
        struct Cell
        {
            int step = -1;
            int noteRow = -1;    // 0 = top (C'), or -1
            int controlRow = -1; // ControlRow, or -1
            int laneValue = -1;  // 0..127 where the pointer is in the cutoff lane, or -1
        };

        Cell cellAt (juce::Point<int> p) const;
        juce::Rectangle<float> cellBounds (int step, int row) const; // row counts note rows then control rows
        int numColumns() const;
        float labelWidth() const { return 44.0f; }
        float rowHeight() const;
        float controlTop() const;
        juce::Rectangle<float> laneBounds() const; // the lane, right of the labels
        juce::Rectangle<float> laneCell (int step) const;
        void drawLane (juce::Graphics& g);
        bool setLaneSteps (int from, int fromValue, int to, int toValue); // true if anything changed

        void apply (const Cell& c, bool first);

        PatternEditor& editor;
        enum class Mode { none, draw, erase, toggle, laneDraw, laneErase } mode = Mode::none;
        int toggleRow = -1;
        bool toggleValue = false;
        int lastStep = -1, lastNote = -1, lastLaneValue = -1;
        int hoverLaneStep = -1;
    };

    basssynth::Pattern& edit() { return patterns[(size_t) current]; }
    void selectPattern (int index);
    void patternEdited();
    void refreshControls();
    void updateSlotButtons();
    void updateSwingCaption (const juce::Component* leaving = nullptr);

    Patterns patterns;
    int current = 0;
    int playhead = -1;
    basssynth::Pattern clipboard;
    bool hasClipboard = false;

    juce::Label titleLabel { {}, "Pattern" };
    std::array<juce::TextButton, basssynth::kNumPatterns> slotButtons;
    juce::Label lengthLabel { {}, "Steps" }, transposeLabel { {}, "Transpose" };
    juce::Slider lengthSlider { juce::Slider::IncDecButtons, juce::Slider::TextBoxLeft };
    juce::Slider transposeSlider { juce::Slider::IncDecButtons, juce::Slider::TextBoxLeft };
    KnobLook knobLook; // declared before the knob so it outlives it
    juce::Slider swingKnob { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox };
    juce::Label swingLabel { {}, "Swing" };
    juce::TextButton clearButton { "Clear" }, randomButton { "Random" }, copyButton { "Copy" }, pasteButton { "Paste" };
    StepGrid grid { *this };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PatternEditor)
};
