// The Thirty Heads panel (formerly "Unofficial Beads"). Laid out at 860 x 644 units like the approved mock-up
// (the Anamnesis "gold sections" look) and scaled to the window by the Zoom menu (75% to 200%).
//
// Drawing is split in two so the panel stays light to draw:
//   - the fixed artwork (frames, titles, labels, knob arcs, the fixed parts of the flow lines) is a child component
//     drawn once into a stored picture (redrawn only when the window opens, the zoom changes or the Source changes);
//   - 30 times a second only the live areas are redrawn: the waveform strip with its marker and the moving ends of the
//     flow lines, the value texts, and the bank text.
//
// Only the look is new. Every control keeps its id, order, range and behaviour.

#pragma once

#include "PluginProcessor.h"
#include "Controls.h"

class ThirtyHeadsPanel : public juce::Component, private juce::Timer
{
public:
    explicit ThirtyHeadsPanel (BeadsAudioProcessor&);
    ~ThirtyHeadsPanel() override;

    void paintOverChildren (juce::Graphics&) override;

    std::function<void (int)> onZoomChosen;
    juce::ComboBox& getZoomMenu() { return zoomMenu; }
    juce::Component& getBackdrop() { return backdrop; }
    // The areas redrawn 30 times a second (panel units).
    static juce::Array<juce::Rectangle<int>> liveAreas();
    // For the check program: redraw the texts and the strip now; the texts the panel shows.
    void refreshNow();                          // what the timer does, all at once
    const juce::String& valueText (int i) const { return values[(size_t) i]; }
    static constexpr int kNumValues = 12;       // time size shape pitch, their 4 mods, density feedback dry/wet reverb
    const juce::String& bankText() const { return bankLine; }
    void chooseWavetable();                     // the Load wavetable button
    void useBankMessage (int bank, const juce::String& m) { statusBank = bank; statusText = m; refreshBank(); }

    // Room for the panel's texts (panel units), also used by the check program.
    static constexpr float bankTextRoom = 800.0f;
    static constexpr float stripLabelRoom = 380.0f;

    // The strip's marker positions for a given state (also used by the check program).
    struct StripView
    {
        bool synth = false, hasPicture = false, delayMode = false;
        double seconds = 4.0, recorded = 0.0;      // the buffer's length and how much of it holds audio
        double markerBack = 0.0, grainSeconds = 0.0;
        int wave = 0;                               // synth: the wave Time points at (0..15)
    };
    StripView currentView() const;

    // Where the Time marker, the grain window and their two labels sit (audio source). Used by the drawing and by the check.
    struct StripLayout
    {
        float markX = 0.0f, bandW = 0.0f;
        juce::String timeText, grainText;
        bool timeLeft = true;                         // the Time label sits left of the marker (else right of it)
        float grainAnchor = 0.0f;                     // the grain label starts here (left aligned) or ends here
        bool grainLeftAligned = true;
        juce::Rectangle<float> timeRect, grainRect;   // the labels' boxes
    };
    static StripLayout layoutStrip (const StripView&);

private:
    struct Backdrop : public juce::Component
    {
        explicit Backdrop (ThirtyHeadsPanel& p) : owner (p) {}
        void paint (juce::Graphics& g) override { owner.paintBackdrop (g); }
        ThirtyHeadsPanel& owner;
    };

    void timerCallback() override;
    ThKnob& knob (const char* id, float cx, float cy, float ring);
    ThSegments& segs (const char* id, juce::StringArray labels, juce::Rectangle<int> r, ThSegments::Kind kind);
    ThButton& action (const juce::String& label, const juce::String& shown, juce::Rectangle<int> r);
    void refreshTexts();
    void refreshBank();
    void refreshWaves();
    int selectedBank() const;
    void sourceChanged (bool synth);
    void paintBackdrop (juce::Graphics&);
    void paintStrip (juce::Graphics&);
    void paintFlowLines (juce::Graphics&);

    BeadsAudioProcessor& proc;
    ThLookAndFeel lnf;
    Backdrop backdrop { *this };
    std::vector<std::unique_ptr<ThKnob>> knobs;
    std::vector<std::unique_ptr<ThSegments>> segments;
    std::vector<std::unique_ptr<ThButton>> buttons;
    juce::ComboBox zoomMenu, bankMenu, scaleMenu;
    ThKnob *feedbackKnob = nullptr, *pitchKnob = nullptr;
    ThSegments *qualityList = nullptr, *monoSwitch = nullptr, *sourcePill = nullptr, *midiPitchSwitch = nullptr, *droneSwitch = nullptr;
    ThButton* loadButton = nullptr;
    ThButton* resetButton = nullptr;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> bankAtt, scaleAtt;

    std::array<juce::String, kNumValues> values;
    juce::String bankLine;
    juce::String statusText;                 // result of the last Load, shown until the Bank selection changes
    int statusBank = -1;
    std::unique_ptr<juce::FileChooser> chooser;

    bool synthMode = false, frozen = false;
    std::array<float, BeadsEngine::kPictureSlices> peaks {};
    BeadsEngine::PictureInfo pictureInfo;
    // synth strip: the 16 waves of the selected bank, as paths in a 1 x 1 box, rebuilt when the bank's data changes
    std::array<int16_t, WavetableLoader::kBankValues> bankData {}, shownBankData {};
    std::array<juce::Path, 16> wavePaths;
    int shownBank = -1;
    int tickCount = 0;

    std::unique_ptr<juce::ParameterAttachment> sourceAtt, freezeAtt, snapAtt, bankSelAtt;
};

class ThirtyHeadsEditor : public juce::AudioProcessorEditor
{
public:
    explicit ThirtyHeadsEditor (BeadsAudioProcessor&);
    void paint (juce::Graphics&) override;
    void resized() override;
    ThirtyHeadsPanel& getPanel() { return panel; }
    void applyZoom (int zoomIndex);

private:
    BeadsAudioProcessor& proc;
    ThirtyHeadsPanel panel;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ThirtyHeadsEditor)
};
