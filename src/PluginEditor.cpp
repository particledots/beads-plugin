#include "PluginEditor.h"

using namespace ThStyle;
using Kind = ThSegments::Kind;

namespace
{
    // Strip geometry (panel units)
    constexpr float kStripX = 24.0f, kStripY = 60.0f, kStripW = 812.0f, kStripH = 62.0f, kStripMid = 91.0f;
    constexpr float kStripBottomLine = 150.5f;          // the waveform frame's lower line (where the flow lines arrive)
    constexpr float kRing = 31.0f, kModRing = 19.0f;

    // Knob centres (panel units)
    constexpr float kGrainsY = 238.0f, kMixY = 410.0f;
    constexpr float kMainX[4] = { 54.0f, 189.0f, 324.0f, 459.0f };
    constexpr float kModX[4]  = { 122.0f, 257.0f, 392.0f, 527.0f };
    constexpr float kDensityX = 626.0f;
    constexpr float kMixX[3] = { 70.0f, 180.0f, 290.0f };
    constexpr float kLaneHigh = 157.0f, kLaneLow = 163.0f;
    constexpr float kFeedbackRiseX = 852.0f;

    const juce::Font& capsFont() { static const juce::Font f = font (11.0f, false, 2.0f); return f; }
    const juce::Font& rowFont()  { static const juce::Font f = font (11.0f, false, 1.5f); return f; }
    const char* kDot = "\xc2\xb7";

    // A path with softly rounded corners through the given points.
    juce::Path run (std::initializer_list<juce::Point<float>> pts)
    {
        juce::Path p;
        std::vector<juce::Point<float>> v (pts);
        p.startNewSubPath (v[0]);
        for (size_t i = 1; i < v.size(); ++i) p.lineTo (v[i]);
        return p.createPathWithRoundedCorners (4.0f);
    }
    void stroke (juce::Graphics& g, const juce::Path& p, float w = 0.9f, bool dotted = false)
    {
        g.setColour (gold());
        if (! dotted) { g.strokePath (p, juce::PathStrokeType (w)); return; }
        juce::Path d;
        const float dash[2] = { 2.0f, 2.5f };
        juce::PathStrokeType (w).createDashedStroke (d, p, dash, 2);
        g.fillPath (d);
    }
    void node (juce::Graphics& g, float x, float y)
    {
        g.setColour (panel());
        g.fillEllipse (x - 2.6f, y - 2.6f, 5.2f, 5.2f);
        g.setColour (gold());
        g.drawEllipse (x - 2.6f, y - 2.6f, 5.2f, 5.2f, 0.9f);
    }

    // The grain length the Size knob sets (the firmware's own curve; the longest grain is 4 seconds).
    double grainSeconds (float size)
    {
        const bool low = size < 0.3333333f;
        const double clamped = low ? size * 3.0 * (2.0 - size * 3.0) : 1.0 - 1.5 * (size - 0.3333333);
        const double shortness = std::min (1.0, 1.025 * clamped);
        return 4.0 * std::pow (2.0, shortness * -108.0 / 12.0);
    }

    // "2.5 S", "16 S": whole numbers without the decimal
    juce::String secsText (double s)
    {
        if (std::fabs (s - std::round (s)) < 0.05 || s >= 100.0) return juce::String (juce::roundToInt (s)) + " S";
        return juce::String (s, s < 10.0 ? 2 : 1) + " S";
    }
    juce::String axisText (double s)
    {
        if (std::fabs (s - std::round (s)) < 0.05) return juce::String (juce::roundToInt (s)) + " S";
        return juce::String (s, 1) + " S";
    }

    // Shortens a text with "..." until it fits the room, in the given font.
    juce::String fitText (const juce::String& s, const juce::Font& f, float room)
    {
        if (widthOf (s, f) <= room) return s;
        juce::String t = s;
        while (t.length() > 1 && widthOf (t + "...", f) > room) t = t.dropLastCharacters (1);
        return t.trimEnd() + "...";
    }
}

// ================================================================================================ panel

ThirtyHeadsPanel::ThirtyHeadsPanel (BeadsAudioProcessor& p) : proc (p)
{
    setLookAndFeel (&lnf);

    // The fixed artwork, drawn once into a stored picture
    backdrop.setBounds (0, 0, panelW, panelH);
    backdrop.setInterceptsMouseClicks (false, false);
    backdrop.setBufferedToImage (true);
    addAndMakeVisible (backdrop);

    // Header: Zoom
    for (int i = 0; i < BeadsAudioProcessor::kNumZooms; ++i)
        zoomMenu.addItem ("ZOOM " + juce::String (juce::roundToInt (BeadsAudioProcessor::kZooms[i] * 100.0f)) + "%", i + 1);
    zoomMenu.setSelectedId (proc.getZoom() + 1, juce::dontSendNotification);
    zoomMenu.setBounds (744, 14, 96, 22);
    zoomMenu.setName ("Zoom");
    zoomMenu.setComponentID ("zoom");
    zoomMenu.onChange = [this]
    {
        const int z = zoomMenu.getSelectedId() - 1;
        if (z >= 0 && onZoomChosen) onZoomChosen (z);
    };
    addAndMakeVisible (zoomMenu);

    // Grains: four main knobs, each with its mod knob
    const char* mainIds[4] = { "time", "size", "shape", "pitch" };
    const char* modIds[4]  = { "time_mod", "size_mod", "shape_mod", "pitch_mod" };
    for (int c = 0; c < 4; ++c)
    {
        auto& k = knob (mainIds[c], kMainX[c], kGrainsY, kRing);
        if (c == 3) pitchKnob = &k;
        knob (modIds[c], kModX[c], kGrainsY, kModRing);
    }
    // The Pitch read-out (and the bubble while dragging) shows the note that actually plays: with Pitch Snap on it is
    // the snapped value, a whole number of semitones, not the raw knob position.
    pitchKnob->textFromValueFunction = [this] (double v)
    {
        const int mode = (int) proc.apvts.getRawParameterValue ("pitch_snap_mode")->load();
        if (mode == BeadsEngine::SnapOff) return juce::String (v, 2);
        const int st = (int) std::lround (BeadsEngine::snapPitch ((float) v, mode));
        return st > 0 ? "+" + juce::String (st) : juce::String (st);
    };

    // Seeding
    knob ("density", kDensityX, kGrainsY, kRing);
    segs ("seed_mode", { "FREE-RUN", "MIDI GATE", "MANUAL" }, { 704, 214, 120, 54 }, Kind::List);
    segs ("seed", { "SEED" }, { 704, 287, (int) std::ceil (ThSegments::naturalWidth ("SEED", Kind::Round)), 34 }, Kind::Round);

    // Mix
    feedbackKnob = &knob ("feedback", kMixX[0], kMixY, kRing);
    knob ("dry_wet", kMixX[1], kMixY, kRing);
    knob ("reverb",  kMixX[2], kMixY, kRing);

    // Memory
    qualityList = &segs ("media", { "DIRTY TAPE", "CLEAN TAPE", "VINTAGE DIGITAL", "DIGITAL" }, { 374, 390, 124, 80 }, Kind::List);
    segs ("freeze", { "FREEZE" }, { 506, 391, (int) std::ceil (ThSegments::naturalWidth ("FREEZE", Kind::Round)), 34 }, Kind::Round);
    monoSwitch = &segs ("mono", { "MONO" }, { 512, 445, (int) std::ceil (ThSegments::naturalWidth ("MONO", Kind::Option)), 26 }, Kind::Option);

    // Tuning
    segs ("pitch_snap_mode", { "OFF", "STEPS", "SEMITONES" }, { 638, 390, 120, 54 }, Kind::List);
    scaleMenu.addItem ("Off", 1);
    for (int i = 0; i < Scales::kNumScales; ++i) scaleMenu.addItem (Scales::kScales[i].name, i + 2);
    scaleMenu.setBounds (638, 463, 192, 22);
    scaleMenu.setComponentID ("pitch_scale");
    scaleMenu.setTooltip ("The random pitch jumps from the Pitch mod knob land only on notes of this scale, built on the note being played (or the Pitch knob if no note).");
    addAndMakeVisible (scaleMenu);
    scaleAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (proc.apvts, "pitch_scale", scaleMenu);

    // Source
    sourcePill = &segs ("source", { "AUDIO IN", "WAVETABLE SYNTH" }, { 30, 524, 320, 22 }, Kind::Pill);
    for (int i = 1; i <= BeadsEngine::kNumBanks; ++i) bankMenu.addItem (juce::String (i), i);
    bankMenu.setBounds (408, 524, 60, 22);
    bankMenu.setComponentID ("bank");
    addAndMakeVisible (bankMenu);
    bankAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (proc.apvts, "bank", bankMenu);
    loadButton = &action ("Load wavetable", "LOAD WAVETABLE...", { 486, 524, 150, 22 });
    loadButton->onPress = [this] { chooseWavetable(); };
    resetButton = &action ("Reset bank", "RESET BANK", { 644, 524, 104, 22 });
    resetButton->onPress = [this]
    {
        const int b = selectedBank();
        proc.resetBank (b);
        statusBank = b;
        statusText = "Bank " + juce::String (b + 1) + " is back to the factory wavetable.";
        refreshBank();
    };

    // Options
    segs ("soft_edges", { "SOFT GRAIN EDGES" }, { 30, 595, (int) std::ceil (ThSegments::naturalWidth ("SOFT GRAIN EDGES", Kind::Option)), 27 }, Kind::Option);
    midiPitchSwitch = &segs ("midi_pitch", { "MIDI PITCH" }, { 330, 595, (int) std::ceil (ThSegments::naturalWidth ("MIDI PITCH", Kind::Option)), 27 }, Kind::Option);
    midiPitchSwitch->setTooltip ("Synth mode: MIDI notes set the oscillator pitch (C3 = the Pitch knob's own pitch).");
    droneSwitch = &segs ("drone", { "DRONE" }, { 560, 595, (int) std::ceil (ThSegments::naturalWidth ("DRONE", Kind::Option)), 27 }, Kind::Option);
    droneSwitch->setTooltip ("Synth mode: on = the oscillator always sounds; off = only while a MIDI note is held.");
    // In synth mode the Feedback knob does nothing (the module uses it to pick the bank, which has its own control
    // here) and Bank, MIDI Pitch and Drone only matter there.
    sourceAtt = std::make_unique<juce::ParameterAttachment> (*proc.apvts.getParameter ("source"),
        [this] (float v) { sourceChanged (v > 0.5f); });
    sourceAtt->sendInitialUpdate();

    // Quality, Mono and Source changes are held back while Freeze is on (they would clear or change the frozen sound),
    // so those controls show as unavailable meanwhile.
    freezeAtt = std::make_unique<juce::ParameterAttachment> (*proc.apvts.getParameter ("freeze"),
        [this] (float v)
        {
            frozen = v > 0.5f;
            for (auto* c : { (juce::Component*) qualityList, (juce::Component*) monoSwitch, (juce::Component*) sourcePill })
            {
                c->setEnabled (! frozen);
                c->setAlpha (frozen ? dimAlpha : 1.0f);
            }
        });
    freezeAtt->sendInitialUpdate();

    // Choosing another bank clears the message about the last Load
    bankSelAtt = std::make_unique<juce::ParameterAttachment> (*proc.apvts.getParameter ("bank"),
        [this] (float) { refreshBank(); refreshWaves(); });

    refreshTexts();
    refreshBank();
    refreshWaves();
    startTimerHz (30);
}

ThirtyHeadsPanel::~ThirtyHeadsPanel()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

ThKnob& ThirtyHeadsPanel::knob (const char* id, float cx, float cy, float ring)
{
    knobs.push_back (std::make_unique<ThKnob> (proc.apvts, id));
    auto& k = *knobs.back();
    k.setBounds (juce::roundToInt (cx - ring), juce::roundToInt (cy - ring), juce::roundToInt (ring * 2.0f), juce::roundToInt (ring * 2.0f));
    k.setComponentID (id);
    addAndMakeVisible (k);
    return k;
}

ThSegments& ThirtyHeadsPanel::segs (const char* id, juce::StringArray labels, juce::Rectangle<int> r, Kind kind)
{
    auto* prm = dynamic_cast<juce::RangedAudioParameter*> (proc.apvts.getParameter (id));
    jassert (prm != nullptr);
    segments.push_back (std::make_unique<ThSegments> (*prm, std::move (labels), kind));
    auto& s = *segments.back();
    s.setBounds (r);
    s.setComponentID (id);
    addAndMakeVisible (s);
    return s;
}

ThButton& ThirtyHeadsPanel::action (const juce::String& label, const juce::String& shown, juce::Rectangle<int> r)
{
    buttons.push_back (std::make_unique<ThButton> (label, shown, false));
    auto& b = *buttons.back();
    b.setBounds (r);
    b.setComponentID (label);
    addAndMakeVisible (b);
    return b;
}

int ThirtyHeadsPanel::selectedBank() const
{
    return juce::jlimit (0, BeadsEngine::kNumBanks - 1, (int) proc.apvts.getRawParameterValue ("bank")->load());
}

void ThirtyHeadsPanel::sourceChanged (bool synth)
{
    synthMode = synth;
    feedbackKnob->setEnabled (! synth);
    feedbackKnob->setAlpha (synth ? dimAlpha : 1.0f);
    for (auto* c : { (juce::Component*) &bankMenu, (juce::Component*) midiPitchSwitch, (juce::Component*) droneSwitch })
    {
        c->setEnabled (synth);
        c->setAlpha (synth ? 1.0f : dimAlpha);
    }
    refreshWaves();
    backdrop.repaint();           // the Size and Feedback flow lines depend on the source
}

void ThirtyHeadsPanel::chooseWavetable()
{
    static juce::File lastFolder;
    const int b = selectedBank();
    chooser = std::make_unique<juce::FileChooser> ("Choose a wavetable (.wav) for bank " + juce::String (b + 1), lastFolder, "*.wav", true);
    juce::Component::SafePointer<ThirtyHeadsPanel> safe (this);
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [safe, b] (const juce::FileChooser& fc)
        {
            const auto f = fc.getResult();
            if (f == juce::File()) return;                         // cancelled
            lastFolder = f.getParentDirectory();
            if (safe == nullptr) return;
            juce::String message;
            const bool ok = safe->proc.loadBankFromFile (b, f, message);
            safe->useBankMessage (b, ok ? "Bank " + juce::String (b + 1) + " - " + message : "Couldn't load: " + message);
            safe->refreshWaves();
        });
}

void ThirtyHeadsPanel::refreshBank()
{
    const int b = selectedBank();
    if (statusText.isNotEmpty() && statusBank != b) statusText = {};      // the message belonged to another bank
    const juce::String text = statusText.isNotEmpty() ? statusText : "Bank " + juce::String (b + 1) + ": " + proc.describeBank (b);
    bankLine = fitText (text, font (11.0f, false, 0.0f), bankTextRoom);
    if (resetButton != nullptr)
    {
        const bool user = proc.isUserBank (b);
        resetButton->setEnabled (user);
        resetButton->setAlpha (user ? 1.0f : dimAlpha);
    }
}

void ThirtyHeadsPanel::refreshWaves()
{
    const int b = selectedBank();
    proc.copyBank (b, bankData.data());
    if (b == shownBank && bankData == shownBankData) return;
    shownBank = b;
    shownBankData = bankData;
    for (int w = 0; w < 16; ++w)
    {
        auto& path = wavePaths[(size_t) w];
        path.clear();
        const int16_t* base = bankData.data() + (size_t) w * WavetableLoader::kStoredSize;
        for (int i = 0; i < 64; ++i)
        {
            // the stored form is the running total of the wave: its difference is the wave itself (peak +-512)
            const int j = std::min (255, i * 4);
            const float v = juce::jlimit (-1.0f, 1.0f, (float) (base[j + 1] - base[j]) / (float) WavetableLoader::kPeak);
            const float x = (float) i / 63.0f;
            if (i == 0) path.startNewSubPath (x, v); else path.lineTo (x, v);
        }
    }
}

void ThirtyHeadsPanel::refreshTexts()
{
    auto raw = [this] (const char* id) { return proc.apvts.getRawParameterValue (id)->load(); };
    const char* ids[kNumValues] = { "time", "size", "shape", "pitch", "time_mod", "size_mod", "shape_mod", "pitch_mod",
                                    "density", "feedback", "dry_wet", "reverb" };
    for (int i = 0; i < kNumValues; ++i)
        values[(size_t) i] = juce::String (raw (ids[i]), 2);
    const int mode = (int) raw ("pitch_snap_mode");
    if (mode != BeadsEngine::SnapOff)
    {
        const int st = (int) std::lround (BeadsEngine::snapPitch (raw ("pitch"), mode));
        values[3] = st > 0 ? "+" + juce::String (st) : juce::String (st);
    }
}

ThirtyHeadsPanel::StripView ThirtyHeadsPanel::currentView() const
{
    StripView v;
    const float time = proc.apvts.getRawParameterValue ("time")->load();
    const float size = proc.apvts.getRawParameterValue ("size")->load();
    v.synth = synthMode;
    if (synthMode)
    {
        v.wave = juce::jlimit (0, 15, juce::roundToInt (time * 15.0f));
        return v;
    }
    v.hasPicture = pictureInfo.valid;
    v.delayMode = pictureInfo.delayMode;
    v.seconds = pictureInfo.seconds;
    v.recorded = pictureInfo.recordedSeconds;
    v.markerBack = juce::jlimit (0.0, v.seconds, (double) time * v.recorded);       // Time = a place in what has been recorded
    v.grainSeconds = grainSeconds (size);
    return v;
}

juce::Array<juce::Rectangle<int>> ThirtyHeadsPanel::liveAreas()
{
    juce::Array<juce::Rectangle<int>> a;
    a.add ({ 0, 42, panelW, 136 });         // the waveform strip, its time labels, the moving ends of the flow lines
    a.add ({ 48, 176, 12, 34 });            // the lower ends of the Time and Size flow lines
    a.add ({ 183, 176, 12, 34 });
    a.add ({ 14, 294, 832, 18 });           // the values under the Grains and Seeding knobs
    a.add ({ 14, 449, 330, 34 });           // Mix names and values
    a.add ({ 364, 528, 44, 16 });           // the BANK title
    a.add ({ 24, 552, 820, 20 });           // the bank text
    return a;
}

void ThirtyHeadsPanel::refreshNow()
{
    refreshTexts();
    if (! synthMode) proc.readPicture (peaks.data(), pictureInfo); else pictureInfo = {};
    refreshBank();
    refreshWaves();
}

void ThirtyHeadsPanel::timerCallback()
{
    refreshTexts();
    if (! synthMode) proc.readPicture (peaks.data(), pictureInfo); else pictureInfo = {};
    if (++tickCount % 8 == 0) { refreshBank(); if (synthMode) refreshWaves(); }
    for (auto& b : buttons) b->tick();
    for (const auto& r : liveAreas()) repaint (r);
}

// ------------------------------------------------------------------------------------------------ fixed artwork

void ThirtyHeadsPanel::paintBackdrop (juce::Graphics& g)
{
    g.setColour (panel());
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 12.0f);

    // Header
    textIn (g, "THIRTY HEADS", titleFont(), titleCentre, titleBaseline, goldText(), juce::Justification::centred);
    g.setColour (gold());
    g.fillRect (ornamentLeftStart, 24.6f, ornamentLeftEnd - ornamentLeftStart, 0.8f);
    g.fillRect (ornamentRightStart, 24.6f, ornamentRightEnd - ornamentRightStart, 0.8f);
    g.fillEllipse (ornamentLeftStart - 3.8f, 23.2f, 3.6f, 3.6f);
    g.fillEllipse (ornamentRightEnd + 0.2f, 23.2f, 3.6f, 3.6f);
    textAt (g, "PARTICLEDOTS", 22.0f, 29.0f, muted(), 11.0f, juce::Justification::centredLeft, false, 2.5f);

    // Section frames, each with its title set into the top line
    struct Frame { float x, y, w, h; const char* title; bool centred; };
    const Frame frames[] = { { 14.5f, 48.5f, 831.0f, 102.0f, "WAVEFORM", true },
                             { 14.5f, 172.5f, 540.0f, 160.0f, "GRAINS", true },
                             { 568.5f, 172.5f, 277.0f, 160.0f, "SEEDING", false },
                             { 14.5f, 350.5f, 330.0f, 140.0f, "MIX", false },
                             { 358.5f, 350.5f, 250.0f, 140.0f, "MEMORY", false },
                             { 622.5f, 350.5f, 223.0f, 140.0f, "TUNING", false },
                             { 14.5f, 508.5f, 831.0f, 70.0f, "SOURCE", false },
                             { 14.5f, 588.5f, 831.0f, 40.0f, "OPTIONS", false } };
    for (const auto& f : frames)
    {
        g.setColour (gold());
        g.drawRoundedRectangle (f.x, f.y, f.w, f.h, 10.0f, 0.9f);
        const juce::String t (f.title);
        const float tw = widthOf (t, capsFont());
        const float tx = f.centred ? f.x + f.w * 0.5f - tw * 0.5f : f.x + 18.0f;
        g.setColour (panel());
        g.fillRect (tx - 6.0f, f.y - 5.0f, tw + 12.0f, 10.0f);
        textIn (g, t, capsFont(), tx, f.y + 4.0f, goldText(), juce::Justification::centredLeft);
    }
    g.setColour (gold().withAlpha (0.6f));
    g.drawRoundedRectangle (kStripX + 0.5f, kStripY + 0.5f, kStripW - 1.0f, kStripH - 1.0f, 5.0f, 0.6f);

    // The knobs' range arcs (7:30 round to 4:30) with a dot at each end, and their names. Feedback's name is drawn live.
    auto arc = [&] (float x, float y, float ring)
    {
        juce::Path a;
        a.addCentredArc (x, y, ring, ring, 0.0f, juce::degreesToRadians (-135.0f), juce::degreesToRadians (135.0f), true);
        g.setColour (gold());
        g.strokePath (a, juce::PathStrokeType (0.9f));
        const float d = ring * 0.70710678f;
        g.fillEllipse (x - d - 1.8f, y + d - 1.8f, 3.6f, 3.6f);
        g.fillEllipse (x + d - 1.8f, y + d - 1.8f, 3.6f, 3.6f);
    };
    const char* mainNames[4] = { "TIME", "SIZE", "SHAPE", "PITCH" };
    for (int c = 0; c < 4; ++c)
    {
        arc (kMainX[c], kGrainsY, kRing);
        arc (kModX[c], kGrainsY, kModRing);
        textIn (g, mainNames[c], capsFont(), kMainX[c], kGrainsY + 52.0f, text(), juce::Justification::centred);
        textIn (g, "MOD", capsFont(), kModX[c], kGrainsY + 52.0f, soft(), juce::Justification::centred);
        stroke (g, run ({ { kMainX[c] + kRing, kGrainsY }, { kModX[c] - kModRing, kGrainsY } }));
        node (g, kModX[c] - kModRing, kGrainsY);
    }
    arc (kDensityX, kGrainsY, kRing);
    textIn (g, "DENSITY", capsFont(), kDensityX, kGrainsY + 52.0f, text(), juce::Justification::centred);
    for (int m = 0; m < 3; ++m) arc (kMixX[m], kMixY, kRing);
    textIn (g, "DRY/WET", capsFont(), kMixX[1], kMixY + 52.0f, text(), juce::Justification::centred);
    textIn (g, "REVERB", capsFont(), kMixX[2], kMixY + 52.0f, text(), juce::Justification::centred);

    // Row titles
    textIn (g, "GRAIN GATE", rowFont(), 704.0f, 205.0f, goldText(), juce::Justification::centredLeft);
    textIn (g, "QUALITY", rowFont(), 374.0f, 382.0f, goldText(), juce::Justification::centredLeft);
    textIn (g, "PITCH SNAP", rowFont(), 638.0f, 382.0f, goldText(), juce::Justification::centredLeft);
    textIn (g, "PITCH SCALE", rowFont(), 638.0f, 458.0f, goldText(), juce::Justification::centredLeft);

    // The flow lines that stay put: Feedback records into the buffer (audio source only)
    if (! synthMode)
    {
        stroke (g, run ({ { kMixX[0], kMixY - kRing }, { kMixX[0], 341.0f }, { kFeedbackRiseX, 341.0f },
                          { kFeedbackRiseX, kStripMid }, { 845.5f, kStripMid } }), 0.9f, true);
        node (g, kMixX[0], 350.5f);
        node (g, 845.5f, kStripMid);
    }
}

// ------------------------------------------------------------------------------------------------ live drawing

void ThirtyHeadsPanel::paintStrip (juce::Graphics& g)
{
    const auto v = currentView();
    const auto labelFont = font (11.0f, false, 1.0f);
    auto lamp = [&] (float x, float y) { drawLamp (g, x, y, true, 3.2f); };

    if (v.synth)
    {
        const float cw = kStripW / 16.0f;
        g.setColour (gold().withAlpha (0.35f));
        for (int k = 1; k < 16; ++k) g.fillRect (kStripX + cw * (float) k - 0.3f, kStripY + 4.0f, 0.6f, kStripH - 8.0f);
        for (int k = 0; k < 16; ++k)
        {
            const bool on = k == v.wave;
            const float x0 = kStripX + cw * (float) k;
            if (on)
            {
                g.setColour (text().withAlpha (0.10f));
                g.fillRoundedRectangle (x0 + 1.0f, kStripY + 2.0f, cw - 2.0f, kStripH - 4.0f, 4.0f);
            }
            g.setColour (text().withAlpha (on ? 0.95f : 0.35f));
            g.strokePath (wavePaths[(size_t) k], juce::PathStrokeType (on ? 1.4f : 1.0f),
                          juce::AffineTransform::scale (cw - 12.0f, -16.0f).translated (x0 + 6.0f, kStripMid + 4.0f));
        }
        lamp (kStripX + cw * ((float) v.wave + 0.5f), kStripY + 10.0f);
        const int bank = selectedBank();
        const juce::String desc = proc.describeBank (bank).toUpperCase();
        const juce::String dot = juce::String::fromUTF8 (kDot);
        const juce::String tail = " " + dot + " WAVE " + juce::String (v.wave + 1) + " OF 16";
        const juce::String head = "BANK " + juce::String (bank + 1) + " " + dot + " ";
        const juce::String mid = head + fitText (desc, labelFont, stripLabelRoom - widthOf (head + tail, labelFont)) + tail;
        textAt (g, "WAVE 1", kStripX + 4.0f, 141.0f, muted(), 11.0f, juce::Justification::centredLeft, false, 1.0f);
        textAt (g, mid, kStripX + kStripW * 0.5f, 141.0f, muted(), 11.0f, juce::Justification::centred, false, 1.0f);
        textAt (g, "WAVE 16", kStripX + kStripW - 2.0f, 141.0f, muted(), 11.0f, juce::Justification::centredRight, false, 1.0f);
        return;
    }

    if (! v.hasPicture)
    {
        textAt (g, "NOT YET RECORDED", kStripX + kStripW * 0.5f, kStripMid + 4.0f, faint(), 11.0f, juce::Justification::centred, false, 1.5f);
        return;
    }

    // time labels under the strip
    textAt (g, axisText (v.seconds) + " AGO", 26.0f, 141.0f, muted(), 11.0f, juce::Justification::centredLeft, false, 1.0f);
    for (int q = 1; q < 4; ++q)
        textAt (g, axisText (v.seconds * (4 - q) / 4.0), kStripX + kStripW * (float) q / 4.0f, 141.0f, muted(), 11.0f, juce::Justification::centred, false, 1.0f);
    textAt (g, "NOW", kStripX + kStripW - 2.0f, 141.0f, muted(), 11.0f, juce::Justification::centredRight, false, 1.0f);

    if (v.delayMode)
    {
        textAt (g, "DELAY MODE: SIZE IS ALL THE WAY UP, SO TIME SETS DELAY TIMES, NOT A PLACE IN THE BUFFER", kStripX + kStripW * 0.5f,
                kStripMid + 4.0f, faint(), 11.0f, juce::Justification::centred, false, 1.0f);
        return;
    }

    // the recorded audio, one bar per slice (the buffer, oldest at the left)
    const int n = BeadsEngine::kPictureSlices;
    const float step = kStripW / (float) n;
    g.setColour (wave());
    for (int x = 0; x < n; ++x)
    {
        const float a = juce::jlimit (0.0f, 27.0f, std::sqrt (juce::jmin (1.0f, peaks[(size_t) x])) * 27.0f);
        if (a < 0.5f) continue;
        g.fillRect (kStripX + ((float) x + 0.5f) * step - 0.5f, kStripMid - a, 1.0f, 2.0f * a);
    }
    const float emptyW = (float) ((v.seconds - v.recorded) / v.seconds) * kStripW;
    if (emptyW > 150.0f)
        textAt (g, "NOT YET RECORDED", kStripX + emptyW * 0.5f + 2.0f, kStripMid + 4.0f, faint(), 11.0f, juce::Justification::centred, false, 1.5f);

    // the grain window (Size) starting at the Time marker, running towards now
    const auto L = layoutStrip (v);
    const float markX = L.markX, bandW = L.bandW;
    g.setColour (text().withAlpha (0.12f));
    g.fillRect (markX, kStripY + 2.0f, bandW, kStripH - 4.0f);

    // the Time marker: a blue line with a lit lamp
    const float top = kStripY + 12.0f;
    g.setColour (scan());
    g.fillRect (markX - 0.75f, top + 4.0f, 1.5f, kStripY + kStripH - top - 4.0f);
    lamp (markX, top);
    textIn (g, L.timeText, labelFont, L.timeLeft ? markX - 8.0f : markX + 8.0f, kStripY + 16.0f, lampText(),
            L.timeLeft ? juce::Justification::centredRight : juce::Justification::centredLeft);
    textIn (g, L.grainText, labelFont, L.grainAnchor, kStripY + kStripH - 6.0f, text(),
            L.grainLeftAligned ? juce::Justification::centredLeft : juce::Justification::centredRight);
}

ThirtyHeadsPanel::StripLayout ThirtyHeadsPanel::layoutStrip (const StripView& v)
{
    StripLayout L;
    const auto labelFont = font (11.0f, false, 1.0f);
    L.markX = kStripX + kStripW - (float) (v.markerBack / v.seconds) * kStripW;
    L.bandW = juce::jmin (kStripX + kStripW - L.markX, juce::jmax (3.0f, (float) (v.grainSeconds / v.seconds) * kStripW));
    L.timeText = v.markerBack < 0.05 ? juce::String ("TIME NOW") : "TIME " + secsText (v.markerBack) + " AGO";
    const float tw = widthOf (L.timeText, labelFont);
    L.timeLeft = L.markX - 8.0f - tw >= kStripX + 4.0f;
    L.grainText = "GRAIN " + (v.grainSeconds < 1.0 ? juce::String (v.grainSeconds, 2) : juce::String (v.grainSeconds, 1)) + " S";
    const float gw = widthOf (L.grainText, labelFont);
    // right of the grain window if there is room, else left of the marker, else inside the window at its right end
    if (L.markX + L.bandW + 8.0f + gw <= kStripX + kStripW - 4.0f)  { L.grainAnchor = L.markX + L.bandW + 8.0f; L.grainLeftAligned = true; }
    else if (L.markX - 8.0f - gw >= kStripX + 4.0f)                 { L.grainAnchor = L.markX - 8.0f;           L.grainLeftAligned = false; }
    else                                                            { L.grainAnchor = kStripX + kStripW - 8.0f; L.grainLeftAligned = false; }
    const float h = labelFont.getHeight(), asc = labelFont.getAscent();
    L.timeRect = { L.timeLeft ? L.markX - 8.0f - tw : L.markX + 8.0f, kStripY + 16.0f - asc, tw, h };
    L.grainRect = { L.grainLeftAligned ? L.grainAnchor : L.grainAnchor - gw, kStripY + kStripH - 6.0f - asc, gw, h };
    return L;
}

void ThirtyHeadsPanel::paintFlowLines (juce::Graphics& g)
{
    const auto v = currentView();
    if (! v.synth && (! v.hasPicture || v.delayMode)) return;       // nothing to point at

    const float timeX = kMainX[0], sizeX = kMainX[1], knobTop = kGrainsY - kRing;
    float markX, bandCentre = 0.0f;
    if (v.synth)
        markX = kStripX + kStripW / 16.0f * ((float) v.wave + 0.5f);
    else
    {
        const auto L = layoutStrip (v);
        markX = L.markX;
        bandCentre = L.markX + L.bandW * 0.5f;
    }

    // The two lanes never cross: if the grain window sits left of the Time knob, Size takes the upper lane.
    const bool swap = ! v.synth && bandCentre < timeX + 6.0f;
    const float timeLane = swap ? kLaneLow : kLaneHigh, sizeLane = swap ? kLaneHigh : kLaneLow;
    auto toTarget = [&] (float fromX, float lane, float toX)
    {
        if (std::abs (toX - fromX) < 1.0f) return run ({ { fromX, knobTop }, { fromX, kStripBottomLine } });
        return run ({ { fromX, knobTop }, { fromX, lane }, { toX, lane }, { toX, kStripBottomLine } });
    };
    stroke (g, toTarget (timeX, timeLane, markX));
    node (g, markX, kStripBottomLine);
    node (g, timeX, 172.5f);
    if (! v.synth)
    {
        stroke (g, toTarget (sizeX, sizeLane, bandCentre));
        node (g, bandCentre, kStripBottomLine);
        node (g, sizeX, 172.5f);
    }
}

void ThirtyHeadsPanel::paintOverChildren (juce::Graphics& g)
{
    paintStrip (g);
    paintFlowLines (g);

    // Values under the knobs
    for (int c = 0; c < 4; ++c)
    {
        textAt (g, values[(size_t) c], kMainX[c], kGrainsY + 67.0f, muted(), 11.0f);
        textAt (g, values[(size_t) (4 + c)], kModX[c], kGrainsY + 67.0f, muted(), 11.0f);
    }
    textAt (g, values[8], kDensityX, kGrainsY + 67.0f, muted(), 11.0f);
    const float a = synthMode ? dimAlpha : 1.0f;
    textIn (g, "FEEDBACK", capsFont(), kMixX[0], kMixY + 52.0f, text().withMultipliedAlpha (a), juce::Justification::centred);
    textAt (g, values[9], kMixX[0], kMixY + 67.0f, muted().withMultipliedAlpha (a), 11.0f);
    textAt (g, values[10], kMixX[1], kMixY + 67.0f, muted(), 11.0f);
    textAt (g, values[11], kMixX[2], kMixY + 67.0f, muted(), 11.0f);

    // Bank title and text: they matter only for the synth
    const float b = synthMode ? 1.0f : dimAlpha;
    textIn (g, "BANK", rowFont(), 368.0f, 539.0f, goldText().withMultipliedAlpha (b), juce::Justification::centredLeft);
    textAt (g, bankLine, 30.0f, 566.0f, muted().withMultipliedAlpha (b), 11.0f, juce::Justification::centredLeft);
}

// ================================================================================================ editor

ThirtyHeadsEditor::ThirtyHeadsEditor (BeadsAudioProcessor& p)
    : juce::AudioProcessorEditor (p), proc (p), panel (p)
{
    addAndMakeVisible (panel);
    panel.setBounds (0, 0, panelW, panelH);
    panel.onZoomChosen = [this] (int z) { applyZoom (z); };
    setResizable (false, false);
    applyZoom (proc.getZoom());
}

void ThirtyHeadsEditor::applyZoom (int z)
{
    proc.setZoom (z);
    const float s = BeadsAudioProcessor::kZooms[proc.getZoom()];
    setSize (juce::roundToInt ((float) panelW * s), juce::roundToInt ((float) panelH * s));
}

void ThirtyHeadsEditor::paint (juce::Graphics& g) { g.fillAll (window()); }

void ThirtyHeadsEditor::resized()
{
    const float s = (float) getWidth() / (float) panelW;
    panel.setTransform (juce::AffineTransform::scale (s));
}
