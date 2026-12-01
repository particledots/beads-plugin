// BeadsCheck: runs the plugin layer of Thirty Heads (formerly Unofficial Beads) without a host.
//
//   1. The list of controls is exactly the one that shipped (same ids, order, ranges, defaults, menu lists), so saved
//      projects and automation keep working. Anything added later must be at the end, with a version above 1.
//   2. Saved projects: this version's state comes back exactly (with the zoom and a loaded wavetable); a project saved by
//      the old version (no zoom) loads with every control as saved.
//   3. The panel: opens at every zoom size with the right window size; "THIRTY HEADS" fits its title area at every size
//      (measured, and checked in the drawn pixels); every control is on the panel and live; every text fits its place;
//      the Pitch read-out follows Pitch Snap; Source greys Feedback / enables Bank, MIDI Pitch, Drone; Freeze greys
//      Quality, Mono and Source; the Zoom menu works.
//   4. The waveform strip: the Time marker and grain window sit where the engine says; labels stay inside the strip;
//      the synth strip shows the 16 waves of the chosen bank.
//   5. The 30-times-a-second update (live areas only) is much lighter than drawing the whole panel.
//
// The build workflow runs it on every push and fails if any check fails. "--snapshot <folder>" writes pictures of the panel.

#include "PluginEditor.h"
#include "PluginProcessor.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <functional>
#include <memory>
#include <random>
#include <vector>

static int checks = 0, failures = 0;

#define CHECK(cond, ...)                                                   \
    do {                                                                   \
        ++checks;                                                          \
        if (! (cond)) {                                                    \
            std::printf ("FAIL line %d: %s   ", __LINE__, #cond);          \
            std::printf (__VA_ARGS__);                                     \
            std::printf ("\n");                                            \
            ++failures;                                                    \
        }                                                                  \
    } while (0)

static constexpr double kPi = 3.14159265358979323846;

static std::vector<juce::RangedAudioParameter*> allParams (BeadsAudioProcessor& proc)
{
    std::vector<juce::RangedAudioParameter*> v;
    for (auto* base : proc.getParameters())
        if (auto* p = dynamic_cast<juce::RangedAudioParameter*> (base))
            v.push_back (p);
    return v;
}
static juce::RangedAudioParameter* param (BeadsAudioProcessor& proc, const char* id)
{
    return dynamic_cast<juce::RangedAudioParameter*> (proc.apvts.getParameter (id));
}
static float realValue (juce::RangedAudioParameter* p) { return p->convertFrom0to1 (p->getValue()); }
static void setReal (juce::RangedAudioParameter* p, float v) { p->setValueNotifyingHost (p->convertTo0to1 (v)); }
static void set (BeadsAudioProcessor& proc, const char* id, float v) { setReal (param (proc, id), v); }

// Plays a sound through the whole plugin, block by block, like a host would.
struct Runner
{
    BeadsAudioProcessor proc;
    double rate;
    long done = 0;
    explicit Runner (double sr = 48000.0) : rate (sr)
    {
        proc.setPlayConfigDetails (2, 2, sr, 512);
        proc.prepareToPlay (sr, 512);
    }
    ~Runner() { proc.releaseResources(); }
    float run (double seconds, const std::function<float (long)>& in)
    {
        juce::AudioBuffer<float> buf (2, 512);
        juce::MidiBuffer midi;
        float peak = 0.0f;
        const long total = (long) (seconds * rate);
        for (long n = 0; n < total; n += 512)
        {
            for (int i = 0; i < 512; ++i)
            {
                const float s = in (done + n + i);
                buf.setSample (0, i, s); buf.setSample (1, i, s);
            }
            midi.clear();
            proc.processBlock (buf, midi);
            for (int i = 0; i < 512; ++i) peak = std::max (peak, std::fabs (buf.getSample (0, i)));
        }
        done += total;
        return peak;
    }
};
static float burst (double sr, long i)                      // a tone that comes and goes, so the strip has a shape
{
    const double t = (double) i / sr;
    return (float) (0.6 * std::fabs (std::sin (t * 1.3)) * std::sin (2.0 * kPi * 220.0 * t));
}

// ------------------------------------------------------------------------------------------------ 1. the control list

static juce::StringArray dumpLayout (BeadsAudioProcessor& proc)
{
    juce::StringArray lines;
    int i = 0;
    for (auto* p : allParams (proc))
    {
        const auto& r = p->getNormalisableRange();
        // rounded to 4 places (a default such as 0 can come out as -0.000001 from the float conversion on another machine)
        auto num = [] (float v, int places) { const double r = std::round ((double) v * 10000.0) / 10000.0; return juce::String (r == 0.0 ? 0.0 : r, places); };
        juce::String line;
        line << i++ << " " << p->paramID << " v" << p->getVersionHint() << " | " << p->getName (100)
             << " | range " << num (r.start, 4) << ".." << num (r.end, 4) << " step " << num (r.interval, 4)
             << " | default " << num (p->convertFrom0to1 (p->getDefaultValue()), 4);
        if (auto* c = dynamic_cast<juce::AudioParameterChoice*> (p)) line << " | choices " << c->choices.joinIntoString (";");
        if (dynamic_cast<juce::AudioParameterBool*> (p) != nullptr) line << " | switch";
        lines.add (line);
    }
    return lines;
}

static void testControlList (BeadsAudioProcessor& proc, const juce::File& goldenDir, bool writeGolden)
{
    const auto now = dumpLayout (proc);
    const juce::File first = goldenDir.getChildFile ("layout-0.1.0.txt");
    if (writeGolden)
    {
        first.replaceWithText (now.joinIntoString ("\n") + "\n");
        std::printf ("wrote %s (%d controls)\n", first.getFullPathName().toRawUTF8(), now.size());
        return;
    }
    CHECK (first.existsAsFile(), "the shipped control list is stored");
    for (const auto& f : goldenDir.findChildFiles (juce::File::findFiles, false, "layout-*.txt"))
    {
        juce::StringArray old;
        old.addLines (f.loadFileAsString());
        old.removeEmptyStrings();
        CHECK (now.size() >= old.size(), "%s: control count %d is smaller than the shipped %d", f.getFileName().toRawUTF8(), now.size(), old.size());
        int same = 0;
        for (int i = 0; i < old.size() && i < now.size(); ++i)
        {
            if (old[i] == now[i]) ++same;
            else std::printf ("control %d differs from %s:\n   shipped: %s\n   now:     %s\n", i, f.getFileName().toRawUTF8(), old[i].toRawUTF8(), now[i].toRawUTF8());
        }
        CHECK (same == old.size(), "%s: %d of %d controls identical (ids, order, version, range, default, menus)", f.getFileName().toRawUTF8(), same, old.size());
        for (int i = old.size(); i < now.size(); ++i)
            CHECK (! now[i].contains (" v1 "), "control added after %s must be version 2 or later: %s", f.getFileName().toRawUTF8(), now[i].toRawUTF8());
        std::printf ("control list: %d controls, first %d identical to %s\n", now.size(), same, f.getFileName().toRawUTF8());
    }
}

// ------------------------------------------------------------------------------------------------ 2. saved projects

static void testSavedProjects()
{
    BeadsAudioProcessor a;
    std::mt19937 rng (7);
    for (auto* p : allParams (a)) p->setValueNotifyingHost (std::uniform_real_distribution<float> (0.0f, 1.0f) (rng));
    a.setZoom (3);
    // a wavetable of the user's own in bank 5
    std::vector<int16_t> bank ((size_t) WavetableLoader::kBankValues);
    for (size_t i = 0; i < bank.size(); ++i) bank[i] = (int16_t) ((i * 37) % 900 - 450);
    {
        std::vector<uint8_t> wav;      // a tiny 16-bit mono WAV of 4096 samples = 16 cycles of 256
        auto put32 = [&] (uint32_t v) { for (int i = 0; i < 4; ++i) wav.push_back ((uint8_t) (v >> (8 * i))); };
        auto put16 = [&] (uint16_t v) { wav.push_back ((uint8_t) v); wav.push_back ((uint8_t) (v >> 8)); };
        for (char c : { 'R','I','F','F' }) wav.push_back ((uint8_t) c);
        put32 (36 + 8192);
        for (char c : { 'W','A','V','E','f','m','t',' ' }) wav.push_back ((uint8_t) c);
        put32 (16); put16 (1); put16 (1); put32 (48000); put32 (96000); put16 (2); put16 (16);
        for (char c : { 'd','a','t','a' }) wav.push_back ((uint8_t) c);
        put32 (8192);
        for (int i = 0; i < 4096; ++i) put16 ((uint16_t) (int16_t) (12000.0 * std::sin (2.0 * kPi * (i % 256) / 256.0 * (1 + i / 256 % 3))));
        auto f = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("th-check-bank.wav");
        f.replaceWithData (wav.data(), wav.size());
        juce::String msg;
        CHECK (a.loadBankFromFile (4, f, msg), "a wavetable loads: %s", msg.toRawUTF8());
        f.deleteFile();
    }
    juce::MemoryBlock saved;
    a.getStateInformation (saved);

    BeadsAudioProcessor b;
    b.setStateInformation (saved.getData(), (int) saved.getSize());
    int same = 0, total = 0;
    for (auto* p : allParams (a)) { ++total; same += realValue (p) == realValue (param (b, p->paramID.toRawUTF8())) ? 1 : 0; }
    CHECK (same == total, "state round trip: %d of %d controls equal", same, total);
    CHECK (b.getZoom() == 3, "the zoom comes back with the project (%d)", b.getZoom());
    CHECK (b.isUserBank (4) && b.describeBank (4).startsWith ("User"), "the loaded wavetable comes back (%s)", b.describeBank (4).toRawUTF8());
    std::vector<int16_t> d1 ((size_t) WavetableLoader::kBankValues), d2 (d1);
    a.copyBank (4, d1.data()); b.copyBank (4, d2.data());
    CHECK (d1 == d2, "the wavetable's data comes back exactly");
    juce::MemoryBlock again;
    b.getStateInformation (again);
    CHECK (again == saved, "saving the loaded project gives the same bytes");

    // a project from the old version (no zoom in it) loads with every control as saved; the panel stays at 100%
    auto xml = juce::AudioProcessor::getXmlFromBinary (saved.getData(), (int) saved.getSize());
    CHECK (xml != nullptr && xml->hasAttribute ("zoom"), "the saved state carries the zoom");
    if (xml != nullptr)
    {
        xml->removeAttribute ("zoom");
        juce::MemoryBlock old;
        juce::AudioProcessor::copyXmlToBinary (*xml, old);
        BeadsAudioProcessor c;
        c.setStateInformation (old.getData(), (int) old.getSize());
        int sameOld = 0;
        for (auto* p : allParams (a)) sameOld += realValue (p) == realValue (param (c, p->paramID.toRawUTF8())) ? 1 : 0;
        CHECK (sameOld == total, "an old project (no zoom) loads: %d of %d controls as saved", sameOld, total);
        CHECK (c.getZoom() == BeadsAudioProcessor::kDefaultZoom, "an old project opens at 100%% (%d)", c.getZoom());
    }
    std::printf ("saved projects: %d controls round trip, zoom, user wavetable, old project\n", total);
}

// ------------------------------------------------------------------------------------------------ 3. the panel

static juce::Component* findById (juce::Component& c, const juce::String& id)
{
    if (c.getComponentID() == id) return &c;
    for (auto* child : c.getChildren())
        if (auto* f = findById (*child, id)) return f;
    return nullptr;
}

static void testPanel()
{
    using namespace ThStyle;
    const float w = titleWidth();
    CHECK (w > 100.0f && w <= titleRight - titleLeft, "title width %.1f fits the title area (%.0f)", w, titleRight - titleLeft);
    std::printf ("title \"THIRTY HEADS\": %.1f of %.0f panel units\n", w, titleRight - titleLeft);

    for (int z = 0; z < BeadsAudioProcessor::kNumZooms; ++z)
    {
        BeadsAudioProcessor proc;
        proc.setZoom (z);
        std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditor());
        const float s = BeadsAudioProcessor::kZooms[z];
        CHECK (ed != nullptr && ed->getWidth() == juce::roundToInt (panelW * s) && ed->getHeight() == juce::roundToInt (panelH * s),
               "zoom %.0f%%: window %d x %d", s * 100.0f, ed->getWidth(), ed->getHeight());
        const auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
        CHECK (img.isValid() && img.getWidth() == ed->getWidth(), "zoom %.0f%%: the panel draws", s * 100.0f);
        // in the drawn pixels: the title's gold stays inside its area, and nothing bright sits in the gaps between the
        // title area and the two ornament lines
        int spill = 0, inside = 0;
        for (int y = (int) (10 * s); y < (int) (40 * s); ++y)
        {
            for (int x = (int) std::ceil (titleLeft * s); x < (int) (titleRight * s); ++x)
                if (img.getPixelAt (x, y).getBrightness() > 0.6f) ++inside;
            for (int x = (int) std::ceil ((ornamentLeftEnd + 1.5f) * s); x < (int) ((titleLeft - 0.5f) * s); ++x)
                if (img.getPixelAt (x, y).getBrightness() > 0.6f) ++spill;
            for (int x = (int) std::ceil ((titleRight + 0.5f) * s); x < (int) ((ornamentRightStart - 1.5f) * s); ++x)
                if (img.getPixelAt (x, y).getBrightness() > 0.6f) ++spill;
        }
        CHECK (inside > 100 && spill == 0, "zoom %.0f%%: title drawn inside its area (%d lit pixels inside, %d outside)", s * 100.0f, inside, spill);
    }

    BeadsAudioProcessor proc;
    std::unique_ptr<juce::AudioProcessorEditor> edBase (proc.createEditor());
    auto* ed = dynamic_cast<ThirtyHeadsEditor*> (edBase.get());
    CHECK (ed != nullptr, "the panel opens");
    if (ed == nullptr) return;
    auto& panel = ed->getPanel();

    // every control of the plugin is on the panel, live, inside the panel
    int found = 0, total = 0;
    for (auto* p : allParams (proc))
    {
        ++total;
        auto* c = findById (panel, p->paramID);
        // Bank, MIDI Pitch and Drone are greyed while the source is Audio In (they only matter to the synth)
        const bool synthOnly = p->paramID == "bank" || p->paramID == "midi_pitch" || p->paramID == "drone";
        const bool ok = c != nullptr && c->isEnabled() == ! synthOnly && c->isVisible() && panel.getLocalBounds().contains (c->getBounds());
        found += ok ? 1 : 0;
        CHECK (ok, "control %s is on the panel and live", p->paramID.toRawUTF8());
    }
    std::printf ("panel: %d of %d controls found on the panel\n", found, total);
    for (const char* id : { "Load wavetable", "Reset bank" }) CHECK (findById (panel, id) != nullptr, "%s button is on the panel", id);
    CHECK (panel.getBackdrop().getCachedComponentImage() != nullptr, "the panel's fixed artwork is stored as a picture");

    // texts fit their places (panel units)
    {
        float worst = 0.0f;
        auto fits = [&] (const juce::String& s, float room, const char* what, float size = 11.0f, float spacing = 1.0f)
        {
            const float tw = textWidth (s, size, false, spacing);
            worst = std::max (worst, tw / room);
            CHECK (tw <= room, "%s \"%s\" is %.1f wide, room %.1f", what, s.toRawUTF8(), tw, room);
        };
        for (auto* c : panel.getChildren())
        {
            if (auto* sg = dynamic_cast<ThSegments*> (c))
            {
                const auto b = sg->getBounds().toFloat();
                for (const auto& l : sg->getLabels())
                {
                    if (sg->isToggle())
                        fits (l, b.getWidth() - (sg->getComponentID() == "freeze" || sg->getComponentID() == "seed" ? 20.0f + ThDraw::roundR + ThDraw::roundTextGap : 17.0f), "switch label",
                              ThDraw::labelSize, sg->getComponentID() == "freeze" || sg->getComponentID() == "seed" ? ThDraw::labelSpacing : 1.3f);
                    else if (sg->getLabels().size() == 2 || sg->getComponentID() == "source")
                        fits (l, b.getWidth() / (float) sg->getLabels().size() - 2.0f * (2.2f + 7.0f) - 4.0f, "pill choice", 11.0f, 1.2f);
                    else
                        fits (l, b.getWidth() - 18.0f, "list choice", 11.0f, 1.2f);
                }
            }
            if (auto* b = dynamic_cast<ThButton*> (c))
                fits (b->getShown(), b->getWidth() - 12.0f, "button", 11.0f, 1.2f);
        }
        // the combo boxes: every entry fits (the text shrinks a little at the very most)
        // (the text area is the box less the arrow's 14; a long name may be squeezed to 80% before it is cut, so ask for 93%)
        for (const char* id : { "bank", "pitch_scale", "zoom" })
            if (auto* cb = dynamic_cast<juce::ComboBox*> (findById (panel, id)))
                for (int i = 0; i < cb->getNumItems(); ++i)
                    fits (cb->getItemText (i), ((float) cb->getWidth() - 14.0f) / 0.93f, (juce::String ("menu ") + id).toRawUTF8(), 11.0f, 1.0f);
        // knob names and values
        for (const char* n : { "TIME", "SIZE", "SHAPE", "PITCH", "DENSITY", "FEEDBACK", "DRY/WET", "REVERB" }) fits (n, 100.0f, "knob name", 11.0f, 2.0f);
        for (const char* n : { "-1.00", "+48", "-48", "0.00", "1.00" }) fits (n, 60.0f, "knob value", 11.0f, 0.0f);
        std::printf ("panel texts: the tightest text uses %.0f%% of its room\n", worst * 100.0f);
    }

    // Pitch read-out follows Pitch Snap
    set (proc, "pitch", 6.7f);
    set (proc, "pitch_snap_mode", 0.0f);
    panel.refreshNow();
    CHECK (panel.valueText (3) == "6.70", "Pitch read-out with snap off: %s", panel.valueText (3).toRawUTF8());
    set (proc, "pitch_snap_mode", 2.0f);
    panel.refreshNow();
    CHECK (panel.valueText (3) == "+7", "Pitch read-out with Semitones: %s", panel.valueText (3).toRawUTF8());
    set (proc, "pitch_snap_mode", 0.0f);

    // Source: synth mode greys Feedback and turns on Bank, MIDI Pitch, Drone
    auto live = [&] (const char* id) { auto* c = findById (panel, id); return c != nullptr && c->isEnabled() && c->getAlpha() > 0.99f; };
    CHECK (! live ("bank") && ! live ("midi_pitch") && ! live ("drone") && live ("feedback"), "audio source: Feedback live; Bank, MIDI Pitch, Drone greyed");
    set (proc, "source", 1.0f);
    CHECK (live ("bank") && live ("midi_pitch") && live ("drone") && ! live ("feedback"), "synth source: Bank, MIDI Pitch, Drone live; Feedback greyed");
    set (proc, "source", 0.0f);
    // Freeze greys Quality, Mono, Source
    set (proc, "freeze", 1.0f);
    CHECK (! live ("media") && ! live ("mono") && ! live ("source") && live ("time"), "frozen: Quality, Mono, Source greyed");
    set (proc, "freeze", 0.0f);
    CHECK (live ("media") && live ("mono") && live ("source"), "not frozen: Quality, Mono, Source live again");

    // Zoom menu
    auto& zoom = panel.getZoomMenu();
    CHECK (zoom.getNumItems() == 5 && zoom.getItemText (1) == "ZOOM 100%", "Zoom menu: %d entries", zoom.getNumItems());
    zoom.setSelectedId (4, juce::sendNotificationSync);
    CHECK (proc.getZoom() == 3 && ed->getWidth() == juce::roundToInt (panelW * 1.5f), "choosing Zoom 150%% resizes the window (%d)", ed->getWidth());
}

// ------------------------------------------------------------------------------------------------ 4. the waveform strip

static void testStrip()
{
    using namespace ThStyle;
    // the engine's picture, then the panel's view of it
    for (int media = 0; media < 4; ++media)
    {
        Runner r (48000.0);
        set (r.proc, "media", (float) media);
        set (r.proc, "time", 0.5f);
        set (r.proc, "size", 0.5f);
        r.run (3.0, [&] (long i) { return burst (48000.0, i); });
        std::unique_ptr<juce::AudioProcessorEditor> edBase (r.proc.createEditor());
        auto* ed = dynamic_cast<ThirtyHeadsEditor*> (edBase.get());
        auto& panel = ed->getPanel();
        panel.refreshNow();
        const auto v = panel.currentView();
        const double expect[4] = { 16.0, 32.0 / 3.0, 8.0, 4.0 };
        CHECK (v.hasPicture && std::fabs (v.seconds - expect[media]) < 0.02, "quality %d: strip covers %.2f s (expected %.2f)", media, v.seconds, expect[media]);
        CHECK (std::fabs (v.recorded - v.seconds) < 0.01, "quality %d: Time reaches the whole buffer (%.2f of %.2f s)", media, v.recorded, v.seconds);
        CHECK (std::fabs (v.markerBack - 0.5 * v.recorded) < 1e-6, "quality %d: Time 0.5 marks half of what is recorded (%.2f s)", media, v.markerBack);
        CHECK (v.grainSeconds > 0.001 && v.grainSeconds <= 4.0, "quality %d: grain length %.3f s", media, v.grainSeconds);
        std::printf ("strip: quality %d buffer %.2f s, recorded %.2f s, Time marks %.2f s ago, grain %.3f s\n", media, v.seconds, v.recorded, v.markerBack, v.grainSeconds);
    }

    // labels stay inside the strip at every Time and Size, in every quality's buffer length
    int bad = 0, tried = 0;
    for (double seconds : { 4.0, 8.0, 10.6667, 16.0, 21.3333, 32.0 })
        for (double recorded : { 0.0, 1.5, 4.0, seconds })
            for (int t = 0; t <= 20; ++t)
                for (int sz = 0; sz <= 20; ++sz)
                {
                    ThirtyHeadsPanel::StripView v;
                    v.hasPicture = true; v.seconds = seconds; v.recorded = std::min (recorded, seconds);
                    v.markerBack = (double) t / 20.0 * v.recorded;
                    const float size = (float) sz / 20.0f;
                    // the grain length from the firmware's curve, as the panel computes it
                    const bool low = size < 0.3333333f;
                    const double clamped = low ? size * 3.0 * (2.0 - size * 3.0) : 1.0 - 1.5 * (size - 0.3333333);
                    v.grainSeconds = 4.0 * std::pow (2.0, std::min (1.0, 1.025 * clamped) * -9.0);
                    const auto L = ThirtyHeadsPanel::layoutStrip (v);
                    const juce::Rectangle<float> strip (24.0f, 60.0f, 812.0f, 62.0f);
                    ++tried;
                    const bool ok = strip.reduced (2.0f, 0.0f).contains (L.timeRect) && strip.reduced (2.0f, 0.0f).contains (L.grainRect)
                                    && L.markX >= 24.0f - 0.01f && L.markX <= 836.01f && L.markX + L.bandW <= 836.01f;
                    if (! ok) { ++bad; if (bad < 4) std::printf ("label outside the strip: buffer %.1f t %d size %d: time %s grain %s\n", seconds, t, sz, L.timeText.toRawUTF8(), L.grainText.toRawUTF8()); }
                }
    CHECK (bad == 0, "strip labels inside the strip: %d of %d positions outside", bad, tried);
    std::printf ("strip labels: %d positions tried, %d outside\n", tried, bad);

    // synth strip: the 16 waves of the chosen bank
    {
        Runner r (48000.0);
        set (r.proc, "source", 1.0f);
        set (r.proc, "bank", 2.0f);
        set (r.proc, "time", 0.4f);
        r.run (0.3, [] (long) { return 0.0f; });
        std::unique_ptr<juce::AudioProcessorEditor> edBase (r.proc.createEditor());
        auto& panel = dynamic_cast<ThirtyHeadsEditor*> (edBase.get())->getPanel();
        panel.refreshNow();
        const auto v = panel.currentView();
        CHECK (v.synth && v.wave == 6, "synth strip: Time 0.4 points at wave 7 of 16 (index %d)", v.wave);
        const auto img = edBase->createComponentSnapshot (edBase->getLocalBounds(), true, 1.0f);
        int lit = 0;
        for (int y = 62; y < 120; ++y) for (int x = 26; x < 834; ++x) if (img.getPixelAt (x, y).getBrightness() > 0.25f) ++lit;
        CHECK (lit > 600, "synth strip: the waves are drawn (%d lit pixels)", lit);
    }
}

// ------------------------------------------------------------------------------------------------ 5. drawing cost

static void testDrawingCost()
{
    for (int synth = 0; synth < 2; ++synth)
    {
        Runner r (48000.0);
        if (synth) set (r.proc, "source", 1.0f);
        r.run (6.0, [&] (long i) { return burst (48000.0, i); });
        for (int z : { 1, 4 })
        {
            r.proc.setZoom (z);
            std::unique_ptr<juce::AudioProcessorEditor> edBase (r.proc.createEditor());
            auto* ed = dynamic_cast<ThirtyHeadsEditor*> (edBase.get());
            if (ed == nullptr) { CHECK (false, "the panel opens"); return; }
            ed->getPanel().refreshNow();
            const float s = BeadsAudioProcessor::kZooms[z];
            juce::Image img (juce::Image::ARGB, ed->getWidth(), ed->getHeight(), true);
            juce::RectangleList<int> live;
            for (const auto& a : ThirtyHeadsPanel::liveAreas())
                live.add (a.toFloat().transformedBy (juce::AffineTransform::scale (s)).getSmallestIntegerContainer());
            auto timeIt = [&] (bool liveOnly, int n)
            {
                const auto t0 = std::chrono::steady_clock::now();
                for (int i = 0; i < n; ++i)
                {
                    juce::Graphics g (img);
                    if (liveOnly) g.reduceClipRegion (live);
                    ed->paintEntireComponent (g, true);
                }
                return std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - t0).count() / n;
            };
            auto& backdrop = ed->getPanel().getBackdrop();
            backdrop.setBufferedToImage (false);
            timeIt (false, 3);
            const double whole = timeIt (false, 20);
            backdrop.setBufferedToImage (true);
            timeIt (true, 3);
            const double tick = timeIt (true, 60);
            std::printf ("drawing (%s) at zoom %.0f%%: live update %.2f ms, whole panel every time %.2f ms\n", synth ? "synth" : "audio", s * 100.0f, tick, whole);
            CHECK (tick < 0.6 * whole, "%s zoom %.0f%%: the live update (%.2f ms) is much lighter than drawing the whole panel (%.2f ms)", synth ? "synth" : "audio", s * 100.0f, tick, whole);
            CHECK (tick < 6.0, "%s zoom %.0f%%: the live update takes %.2f ms (limit 6 ms; 30 updates a second)", synth ? "synth" : "audio", s * 100.0f, tick);
        }
    }
}

// ------------------------------------------------------------------------------------------------ pictures of the panel

static void shoot (BeadsAudioProcessor& proc, const juce::File& dir, const char* name)
{
    std::unique_ptr<juce::AudioProcessorEditor> editor (proc.createEditor());
    if (auto* e = dynamic_cast<ThirtyHeadsEditor*> (editor.get())) e->getPanel().refreshNow();   // what the panel's timer does
    const auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f);
    juce::PNGImageFormat png;
    juce::FileOutputStream out (dir.getChildFile (name));
    out.setPosition (0);
    out.truncate();
    png.writeImageToStream (image, out);
}

static void writeSnapshots (const juce::File& dir)
{
    dir.createDirectory();
    {   Runner r; shoot (r.proc, dir, "panel-first-open-100.png"); }
    {
        Runner r;
        set (r.proc, "time", 0.62f); set (r.proc, "size", 0.45f); set (r.proc, "density", 0.7f);
        r.run (14.0, [&] (long i) { return burst (48000.0, i); });
        r.proc.setZoom (2); shoot (r.proc, dir, "panel-audio-recorded-125.png");
        r.proc.setZoom (0); shoot (r.proc, dir, "panel-zoom-75.png");
        r.proc.setZoom (4); shoot (r.proc, dir, "panel-zoom-200.png");
        r.proc.setZoom (1);
        set (r.proc, "media", 0.0f);
        r.run (6.0, [&] (long i) { return burst (48000.0, i); });
        set (r.proc, "time", 0.95f); set (r.proc, "size", 0.1f);
        shoot (r.proc, dir, "panel-dirty-tape-time-high-size-low-100.png");
        set (r.proc, "size", 0.995f);
        r.run (2.0, [] (long) { return 0.0f; });
        shoot (r.proc, dir, "panel-delay-mode-100.png");
    }
    {
        Runner r;
        set (r.proc, "media", 1.0f); set (r.proc, "mono", 1.0f); set (r.proc, "freeze", 1.0f);
        set (r.proc, "seed_mode", 2.0f); set (r.proc, "pitch_snap_mode", 2.0f); set (r.proc, "pitch", 7.2f);
        set (r.proc, "pitch_scale", 28.0f);       // the longest scale name
        r.run (4.0, [&] (long i) { return burst (48000.0, i); });
        r.proc.setZoom (2); shoot (r.proc, dir, "panel-frozen-mono-snap-longest-scale-125.png");
    }
    {
        Runner r;
        set (r.proc, "source", 1.0f); set (r.proc, "bank", 6.0f); set (r.proc, "time", 0.5f);
        set (r.proc, "midi_pitch", 0.0f); set (r.proc, "drone", 1.0f);
        r.run (0.4, [] (long) { return 0.0f; });
        r.proc.setZoom (2); shoot (r.proc, dir, "panel-synth-125.png");
        r.proc.setZoom (1);
        set (r.proc, "bank", 11.0f); set (r.proc, "time", 1.0f);
        shoot (r.proc, dir, "panel-synth-bank12-100.png");
    }
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;

    bool writeGolden = false;
    juce::File goldenDir (BEADS_GOLDEN_DIR);
    for (int i = 1; i < argc; ++i)
    {
        if (juce::String (argv[i]) == "--write-golden") writeGolden = true;
        if (juce::String (argv[i]) == "--snapshot" && i + 1 < argc) { writeSnapshots (juce::File (argv[i + 1])); return 0; }
    }
    {
        BeadsAudioProcessor proc;
        testControlList (proc, goldenDir, writeGolden);
    }
    if (writeGolden) return 0;

    testSavedProjects();
    testPanel();
    testStrip();
    testDrawingCost();

    std::printf ("plugin checks: %d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
