#pragma once
#include <array>
#include <juce_audio_processors/juce_audio_processors.h>
#include "BeadsEngine.h"
#include "NoteTracker.h"

class BeadsAudioProcessor : public juce::AudioProcessor
{
public:
    BeadsAudioProcessor();
    ~BeadsAudioProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    using AudioProcessor::processBlock;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 8.0; }

    // Factory presets (starting points; they set the sound knobs and Quality, not Freeze/Mono/Grain Gate)
    int getNumPrograms() override;
    int getCurrentProgram() override { return currentProgram; }
    void setCurrentProgram (int) override;
    const juce::String getProgramName (int) override;
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    juce::AudioProcessorValueTreeState apvts;

    // --- Wavetable banks for synth mode ---
    // Replace wavetable bank `bank` (0..11) with the contents of a WAV file. `message` says what happened either way.
    bool loadBankFromFile (int bank, const juce::File& file, juce::String& message);
    void resetBank (int bank);                    // back to the factory bank
    bool isUserBank (int bank) const;
    juce::String describeBank (int bank) const;   // "Factory" or "User: file name"
    // The 16 waves of a bank in the stored form (WavetableLoader::kBankValues values), user or factory. For the panel's strip.
    void copyBank (int bank, int16_t* out) const;
    // The recording buffer drawn as peaks, for the panel's waveform strip (message thread; read only).
    void readPicture (float* peaks, BeadsEngine::PictureInfo& info) const { engine.readPicture (peaks, info); }

    // The panel's size (the Zoom menu), saved with the project. Index into kZooms.
    static constexpr int kNumZooms = 5;
    static constexpr float kZooms[kNumZooms] = { 0.75f, 1.0f, 1.25f, 1.5f, 2.0f };
    static constexpr int kDefaultZoom = 1;        // 100%
    int getZoom() const { return zoom.load(); }
    void setZoom (int z) { zoom = juce::jlimit (0, kNumZooms - 1, z); }

private:
    struct UserBank { bool loaded = false; juce::String name; std::vector<int16_t> data; };
    mutable juce::CriticalSection bankLock;       // guards userBanks (message thread only touches them; the audio thread never does)
    std::array<UserBank, 12> userBanks;

    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    BeadsEngine::Params readParams() const;

    BeadsEngine engine;
    std::vector<uint8_t> gateFlags;
    std::vector<float> scratchL, scratchR;
    NoteTracker notes;
    int currentProgram = 0;
    std::atomic<int> zoom { kDefaultZoom };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BeadsAudioProcessor)
};
