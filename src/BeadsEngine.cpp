#include "BeadsEngine.h"
#include <algorithm>
#include <cstring>
#include "beads/dsp/processor.h"
#include "beads/dsp/synth.h"
#include "beads/resources.h"
#include "stmlib/utils/gate_flags.h"

BeadsEngine::BeadsEngine() : proc (new beads::Processor()), synth (new beads::Synth())
{
    delayBuf1.assign (512 * 1024, 0);
    delayBuf2.assign (256 * 1024, 0);
    reverbBuf.assign (32768, 0);
    uint8_t* bufs[3] = { delayBuf1.data(), delayBuf1.data() + 256 * 1024, delayBuf2.data() };
    proc->Init (bufs, reverbBuf.data());

    // The synth has its own reverb (same size as the effect's), so the two never share memory.
    synthReverbBuf.assign (32768, 0);
    synth->Init (synthReverbBuf.data());

    // Each plugin instance plays from its own copy of the factory banks so a bank can be replaced.
    static_assert (WavetableLoader::kBankValues * kNumBanks == WAV_INTEGRATED_WAVES_SIZE, "wavetable layout changed");
    wavetables.assign (beads::wav_integrated_waves, beads::wav_integrated_waves + WAV_INTEGRATED_WAVES_SIZE);
    synth->SetWavetables (wavetables.data());
}

const int16_t* BeadsEngine::factoryBank (int bank)
{
    return beads::wav_integrated_waves + (size_t) std::clamp (bank, 0, kNumBanks - 1) * WavetableLoader::kBankValues;
}

void BeadsEngine::queueBank (int bank, const int16_t* bankData)
{
    if (bank < 0 || bank >= kNumBanks || bankData == nullptr) return;
    std::lock_guard<std::mutex> lock (pendingMutex);
    std::copy (bankData, bankData + WavetableLoader::kBankValues, pending[(size_t) bank].data.begin());
    pending[(size_t) bank].dirty = true;
}

void BeadsEngine::queueFactoryBank (int bank)
{
    queueBank (bank, factoryBank (bank));
}

// Audio thread. try_lock never waits: if the message thread is mid-write, the bank simply arrives one block later.
void BeadsEngine::applyPendingBanks()
{
    std::unique_lock<std::mutex> lock (pendingMutex, std::try_to_lock);
    if (! lock.owns_lock()) return;
    for (int b = 0; b < kNumBanks; ++b)
    {
        auto& p = pending[(size_t) b];
        if (! p.dirty) continue;
        std::copy (p.data.begin(), p.data.end(), wavetables.begin() + (std::ptrdiff_t) b * WavetableLoader::kBankValues);
        p.dirty = false;
    }
}

BeadsEngine::~BeadsEngine() = default;

void BeadsEngine::prepare (double sr)
{
    hostRate = sr;
    curMedia = -1;                // force reconfigure
    curSource = AudioIn;          // the first process() call applies the host's Source choice
    paramsApplied = false;        // the first process() call applies the host's Quality/Mono/Source even if frozen
    configure (beads::Processor::MEDIA_DIGITAL, false);
}

void BeadsEngine::configure (int media, bool mono)
{
    curMedia = media; curMono = mono;
    proc->Configure ((beads::Processor::Media) media, mono);   // also clears delay memory, as on the module
    proc->SetSoftEdges (curSoft);                              // Configure resets the grains to the default fades
    setupRates();
}

void BeadsEngine::setupRates()
{
    // The effect runs at the rate of the chosen Quality. The synth is fixed at 48 kHz (Synth::Init hard-codes it).
    procRate = (curSource == WavetableSynth) ? 48000.0 : (double) proc->sample_rate();
    blockSize = (size_t) std::max (1.0, std::round (procRate / 4000.0));   // module's block rate is 4 kHz
    rsInL.init (hostRate, procRate);  rsInR.init (hostRate, procRate);
    rsOutL.init (procRate, hostRate); rsOutR.init (procRate, hostRate);
    inQueue.clear(); inQueueHead = 0;
    procOutL.clear(); procOutR.clear();
    hostQL.clear(); hostQR.clear(); hostQHead = 0;
    // prime the output with a few blocks of silence so the output resampler never starves
    const size_t prime = blockSize * 2 + SincResampler::kTaps;
    procOutL.assign (prime, 0.0f); procOutR.assign (prime, 0.0f);
    prevGateFlags = 0;
}

int BeadsEngine::latencyInHostSamples() const
{
    const double procFrames = (double) blockSize * 2 + SincResampler::kTaps;   // block + priming
    if (std::abs (hostRate - procRate) < 1e-6) return (int) procFrames;       // resamplers bypassed
    return (int) std::ceil (procFrames * hostRate / procRate);
}

// Our own addition (not from the Beads firmware): Pitch Snap on the Pitch knob.
//  Steps     - the knob lands on octaves and fifths across its whole +-48 range (0, +-7, +-12, +-19, +-24, +-31, +-36, +-43, +-48)
//  Semitones - the knob lands on whole semitones
float BeadsEngine::snapPitch (float semitones, int mode)
{
    if (mode == SnapSemitones) return std::round (semitones);
    if (mode != SnapSteps) return semitones;
    static const float kSteps[] = { 0.f, 7.f, 12.f, 19.f, 24.f, 31.f, 36.f, 43.f, 48.f };   // mirrored below zero
    const float a = std::fabs (semitones);
    float best = kSteps[0];
    for (float d : kSteps)
        if (std::fabs (a - d) < std::fabs (a - best)) best = d;
    return semitones < 0.f ? -best : best;
}

void BeadsEngine::runBlocks (const Params& p)
{
    using namespace beads;
    const size_t B = blockSize;

    Parameters prm;
    auto setp = [] (RandomizedParameter& r, float base, float att) {
        r.base = base; r.attenuverter = att; r.cv = 0.0f; r.has_cv = false;
    };
    setp (prm.time,  p.time,  p.timeMod);
    setp (prm.size,  p.size,  p.sizeMod);
    setp (prm.shape, p.shape, p.shapeMod);
    float pitch = snapPitch (p.pitchSemitones, p.pitchSnap);
    if (curSource == WavetableSynth)
        pitch = std::clamp (pitch + p.midiPitchOffset, -100.0f, 100.0f);   // the pitch tables end at +-127 semitones
    setp (prm.pitch, pitch, p.pitchMod);
    prm.pitch.scale_mask = Scales::maskFor (p.pitchScale);
    prm.monophonic_mode = false;

    ModulatedParameter d; d.base = p.density; d.cv = 0.0f;
    Processor::MixParameters m;
    m.feedback = p.feedback; m.dry_wet = p.dryWet; m.reverb_amount = p.reverb; m.output_gate = false;

    SeedButtonState seedState = SEED_BUTTON_STATE_OFF;
    bool useGateInput = false;
    switch (p.seedMode)
    {
        case FreeRun:  seedState = SEED_BUTTON_STATE_LOCKED; break;
        case MidiGate: seedState = SEED_BUTTON_STATE_OFF; useGateInput = true; break;
        case Manual:   seedState = p.seedButton ? SEED_BUTTON_STATE_ON : SEED_BUTTON_STATE_OFF; break;
    }

    std::vector<FloatFrame> in (B), out (B);
    std::unique_ptr<bool[]> freeze (new bool[B]);
    std::vector<stmlib::GateFlags> seed (B);

    while (inQueue.size() - inQueueHead >= B)
    {
        for (size_t i = 0; i < B; ++i)
        {
            const Frame& f = inQueue[inQueueHead + i];
            in[i].l = f.l; in[i].r = f.r;
            freeze[i] = p.freeze;
            prevGateFlags = seed[i] = stmlib::ExtractGateFlags ((stmlib::GateFlags) prevGateFlags, f.gate != 0);
        }
        inQueueHead += B;

        if (curSource == WavetableSynth)
        {
            // Drone off: the oscillator fades in while any note is held and out when all are up. Grains are untouched.
            bool noteHeld = false;
            for (size_t i = 0; i < B; ++i) noteHeld = noteHeld || inQueue[inQueueHead - B + i].gate != 0;
            const float target = (p.droneOn || noteHeld) ? 1.0f : 0.0f;
            const double blockSeconds = (double) B / procRate;
            const float coef = (float) (1.0 - std::exp (-blockSeconds / (target > oscLevel ? 0.003 : 0.050)));   // 3 ms in, 50 ms out
            oscLevel += (target - oscLevel) * coef;
            synth->SetOscillatorLevel (oscLevel);

            // In synth mode the module's Feedback knob picks the bank (quantised to 12 steps). We have a
            // dedicated Bank parameter instead, so aim at the middle of that bank's step. Quality sets the bit depth.
            m.feedback = ((float) std::clamp (p.bank, 0, kNumBanks - 1) + 0.5f) / (float) kNumBanks;
            synth->Render (seedState, useGateInput ? seed.data() : nullptr, freeze.get(),
                           (beads::Synth::Resolution) std::clamp (curMedia, 0, 3),
                           d, prm, m, out.data(), B);   // audio input is not used in synth mode
        }
        else
            proc->Process (seedState, useGateInput ? seed.data() : nullptr, freeze.get(),
                           d, prm, m, in.data(), out.data(), B);

        for (size_t i = 0; i < B; ++i)
        {
            float l = out[i].l, r = out[i].r;
            if (! std::isfinite (l)) l = 0.0f;
            if (! std::isfinite (r)) r = 0.0f;
            procOutL.push_back (std::clamp (l, -4.0f, 4.0f));
            procOutR.push_back (std::clamp (r, -4.0f, 4.0f));
        }
    }
    if (inQueueHead > 4096)   // compact
    {
        inQueue.erase (inQueue.begin(), inQueue.begin() + (long) inQueueHead);
        inQueueHead = 0;
    }
}

void BeadsEngine::process (const float* inL, const float* inR, float* outL, float* outR,
                           int n, const Params& p, const uint8_t* gate)
{
    if (p.softEdges != curSoft) { curSoft = p.softEdges; proc->SetSoftEdges (curSoft); }
    applyPendingBanks();

    // Changing Quality or Mono clears the buffer, so while Freeze is on the change is held back
    // (it applies once Freeze is released). Changing Source is held back the same way, so a frozen
    // sound never changes underneath you. The very first block always applies the saved settings.
    const bool mediaChanged  = p.media != curMedia || p.mono != curMono;
    const bool sourceChanged = p.source != curSource;
    if ((mediaChanged || sourceChanged) && (! p.freeze || ! paramsApplied))
    {
        curSource = p.source;
        oscLevel = p.droneOn ? 1.0f : 0.0f;
        if (mediaChanged) configure (p.media, p.mono);   // also sets up the rates for the new Source
        else              setupRates();                  // Source only: the effect's buffer is left untouched
    }
    paramsApplied = true;

    // 1. host rate -> processor rate (gate flag is carried along by nearest-sample mapping)
    tmpL.clear(); tmpR.clear();
    rsInL.process (inL, (size_t) n, tmpL);
    rsInR.process (inR, (size_t) n, tmpR);
    const size_t produced = std::min (tmpL.size(), tmpR.size());
    for (size_t i = 0; i < produced; ++i)
    {
        size_t src = produced > 0 ? std::min ((size_t) n - 1, i * (size_t) n / produced) : 0;
        inQueue.push_back ({ tmpL[i], tmpR[i], (uint8_t) (gate ? gate[src] : 0) });
    }

    // 2. run the module DSP
    runBlocks (p);

    // 3. processor rate -> host rate, queued so block-size mismatches never drop samples
    rsOutL.process (procOutL.data(), procOutL.size(), hostQL);
    rsOutR.process (procOutR.data(), procOutR.size(), hostQR);
    procOutL.clear(); procOutR.clear();

    const size_t avail = std::min (hostQL.size(), hostQR.size()) - hostQHead;
    const size_t take = std::min (avail, (size_t) n);
    for (size_t i = 0; i < take; ++i) { outL[i] = hostQL[hostQHead + i]; outR[i] = hostQR[hostQHead + i]; }
    for (size_t i = take; i < (size_t) n; ++i) { outL[i] = 0.0f; outR[i] = 0.0f; }   // underrun guard
    hostQHead += take;
    if (hostQHead > 8192)
    {
        hostQL.erase (hostQL.begin(), hostQL.begin() + (long) hostQHead);
        hostQR.erase (hostQR.begin(), hostQR.begin() + (long) hostQHead);
        hostQHead = 0;
    }
}


// ---------------------------------------------------------------------------------------------------------------
// The picture of the recording buffer. The delay line stores its frames in three layouts (16-bit, packed 12-bit, mu-law
// 8-bit; stereo, or mono with twice the frames) across three 256 KB banks. The newest frame sits just above the write
// pointer, older ones further up (wrapping). The item types are the firmware's own, so the bit layout is exact.
namespace
{
    constexpr size_t kBankBytes = 262144;

    template <beads::Resolution R, int C>
    void decodePeaks (const uint8_t* const* banks, int maxDelay, int writePtr, int recorded, int n, float* peaks)
    {
        using Item = beads::Item<R, C>;
        const size_t perBank = kBankBytes / sizeof (Item);
        auto frameAt = [&] (int index)
        {
            const size_t item = (size_t) (index / Item::bundle_size);
            const Item& it = reinterpret_cast<const Item*> (banks[item / perBank])[item % perBank];
            return it.value (index % Item::bundle_size);
        };
        for (int x = 0; x < n; ++x)
        {
            const int back = n - 1 - x;
            const int d0 = (int) ((long long) back * maxDelay / n) + 1;
            const int d1 = (int) ((long long) (back + 1) * maxDelay / n);
            if (d0 > recorded) { peaks[x] = 0.0f; continue; }
            const int step = std::max (1, (d1 - d0 + 1) / 24);
            float m = 0.0f;
            for (int d = d0; d <= std::min (d1, recorded); d += step)
            {
                const auto f = frameAt ((writePtr + d) % maxDelay);
                m = std::max (m, std::max (std::fabs (f.l), std::fabs (f.r)));
            }
            peaks[x] = std::min (1.0f, m);
        }
    }
}

void BeadsEngine::readPicture (float* peaks, PictureInfo& info) const
{
    using namespace beads;
    for (int i = 0; i < kPictureSlices; ++i) peaks[i] = 0.0f;
    info = PictureInfo();
    if (curSource != AudioIn || curMedia < 0) return;

    const int media = (int) proc->media();
    const bool mono = proc->mono();
    const int writePtr = *proc->mutable_delay_write_ptr();
    const int recorded = proc->delay_duration();
    // frames in the line for this quality (the template sizes in processor.h; mono holds twice as many)
    static const int frames[4] = { (int) (kDelayBufferSizeBits / 16), (int) (kDelayBufferSizeBits / 24),
                                   (int) (kDelayBufferSizeBits / 24), (int) (kDelayBufferSizeBits / 32) };
    const int maxDelay = frames[media] * (mono ? 2 : 1);
    if (writePtr < 0 || writePtr >= maxDelay) return;
    const double rate = (double) proc->sample_rate() / (double) proc->ratio();
    const uint8_t* banks[3] = { delayBuf1.data(), delayBuf1.data() + 256 * 1024, delayBuf2.data() };

    switch (media)
    {
        case DirtyTape:      mono ? decodePeaks<RESOLUTION_8_BIT, 1>  (banks, maxDelay, writePtr, recorded, kPictureSlices, peaks)
                                  : decodePeaks<RESOLUTION_8_BIT, 2>  (banks, maxDelay, writePtr, recorded, kPictureSlices, peaks); break;
        case CleanTape:
        case VintageDigital: mono ? decodePeaks<RESOLUTION_12_BIT, 1> (banks, maxDelay, writePtr, recorded, kPictureSlices, peaks)
                                  : decodePeaks<RESOLUTION_12_BIT, 2> (banks, maxDelay, writePtr, recorded, kPictureSlices, peaks); break;
        default:             mono ? decodePeaks<RESOLUTION_16_BIT, 1> (banks, maxDelay, writePtr, recorded, kPictureSlices, peaks)
                                  : decodePeaks<RESOLUTION_16_BIT, 2> (banks, maxDelay, writePtr, recorded, kPictureSlices, peaks); break;
    }
    info.valid = true;
    info.delayMode = proc->delay_mode();
    info.media = media;
    info.mono = mono;
    info.seconds = (double) maxDelay / rate;
    info.recordedSeconds = (double) std::min (recorded, maxDelay) / rate;
}
