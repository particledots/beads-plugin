// Headless test of the waveform strip's buffer picture (BeadsEngine::readPicture), for all four qualities, mono and stereo.
// A known tone is played in, then silence; the picture must show the tone where it was, nothing elsewhere, and reading
// the picture must not change the sound by a single bit.
#include "BeadsEngine.h"
#include <cmath>
#include <cstdio>
#include <vector>

static int checks = 0, failures = 0;
#define CHECK(cond, ...) do { ++checks; if (! (cond)) { std::printf ("FAIL line %d: %s   ", __LINE__, #cond); std::printf (__VA_ARGS__); std::printf ("\n"); ++failures; } } while (0)

static const char* kMedia[4] = { "Dirty tape", "Clean tape", "Vintage digital", "Digital" };

// plays toneSec of 0.5-amplitude sine then silenceSec; returns the output; optionally reads the picture every block
static std::vector<float> play (BeadsEngine& e, int media, bool mono, double toneSec, double silenceSec, bool readEveryBlock, float amp = 0.5f)
{
    BeadsEngine::Params p;
    p.media = media; p.mono = mono; p.feedback = 0.0f; p.dryWet = 0.5f; p.reverb = 0.0f; p.density = 0.2f;
    const double sr = 48000.0;
    const long total = (long) ((toneSec + silenceSec) * sr);
    std::vector<float> out;
    std::vector<float> inL (512), inR (512), oL (512), oR (512), peaks (BeadsEngine::kPictureSlices);
    BeadsEngine::PictureInfo info;
    for (long done = 0; done < total; done += 512)
    {
        for (int i = 0; i < 512; ++i)
        {
            const double t = (double) (done + i) / sr;
            inL[(size_t) i] = inR[(size_t) i] = t < toneSec ? amp * (float) std::sin (2.0 * 3.14159265358979 * 440.0 * t) : 0.0f;
        }
        e.process (inL.data(), inR.data(), oL.data(), oR.data(), 512, p, nullptr);
        out.insert (out.end(), oL.begin(), oL.end());
        if (readEveryBlock) e.readPicture (peaks.data(), info);
    }
    return out;
}

int main()
{
    const double toneSec = 1.0, silenceSec = 0.5;
    for (int media = 0; media < 4; ++media)
        for (int mono = 0; mono < 2; ++mono)
        {
            BeadsEngine e;
            e.prepare (48000.0);
            play (e, media, mono != 0, toneSec, silenceSec, false);
            std::vector<float> pk (BeadsEngine::kPictureSlices);
            BeadsEngine::PictureInfo info;
            e.readPicture (pk.data(), info);
            const int n = BeadsEngine::kPictureSlices;
            CHECK (info.valid && info.media == media && info.mono == (mono != 0), "%s %s: picture is valid", kMedia[media], mono ? "mono" : "stereo");
            const double perSlice = info.seconds / n;
            // the tone is the stretch from 0.5 s to 1.5 s back
            const int toneStart = n - 1 - (int) std::ceil ((silenceSec + toneSec) / perSlice);   // oldest slice of the tone (index)
            const int toneEnd = n - 1 - (int) std::floor (silenceSec / perSlice);               // newest slice of the tone
            double sum = 0; int cnt = 0, loud = 0, quiet = 0, oldLoud = 0;
            for (int x = toneStart + 3; x <= toneEnd - 3; ++x) { sum += pk[(size_t) x]; ++cnt; loud += pk[(size_t) x] > 0.3f; }
            for (int x = toneEnd + 4; x < n; ++x) quiet += pk[(size_t) x] < 0.05f;
            for (int x = 0; x < toneStart - 3; ++x) oldLoud += pk[(size_t) x] > 0.05f;
            const double mean = cnt ? sum / cnt : 0.0;
            std::printf ("%-16s %-6s buffer %.2f s, %d slices of %.0f ms: tone slices mean %.3f (%d of %d above 0.3), silent after %d of %d, old part loud %d\n",
                         kMedia[media], mono ? "mono" : "stereo", info.seconds, n, perSlice * 1000.0, mean, loud, cnt, quiet, n - 1 - (toneEnd + 4) + 1, oldLoud);
            CHECK (cnt > 8, "%s %s: the tone covers enough slices (%d)", kMedia[media], mono ? "mono" : "stereo", cnt);
            CHECK (mean > 0.35 && mean < 0.62, "%s %s: tone level %.3f (input peak 0.5)", kMedia[media], mono ? "mono" : "stereo", mean);
            CHECK (loud >= cnt * 9 / 10, "%s %s: tone shows throughout (%d of %d)", kMedia[media], mono ? "mono" : "stereo", loud, cnt);
            CHECK (quiet >= (n - 1 - (toneEnd + 4) + 1) - 1, "%s %s: silence after the tone is silent (%d)", kMedia[media], mono ? "mono" : "stereo", quiet);
            CHECK (oldLoud == 0, "%s %s: nothing before the tone (%d loud slices)", kMedia[media], mono ? "mono" : "stereo", oldLoud);
            CHECK (info.recordedSeconds > 1.4 && info.recordedSeconds < info.seconds + 0.01, "%s %s: recorded %.2f s", kMedia[media], mono ? "mono" : "stereo", info.recordedSeconds);
            // edges: the first and last loud slice are where the tone began and ended (within 3 slices)
            int first = -1, last = -1;
            for (int x = 0; x < n; ++x) if (pk[(size_t) x] > 0.3f) { if (first < 0) first = x; last = x; }
            CHECK (first >= 0 && std::abs (first - toneStart) <= 3 && std::abs (last - toneEnd) <= 3, "%s %s: tone edges at %d..%d, expected %d..%d",
                   kMedia[media], mono ? "mono" : "stereo", first, last, toneStart, toneEnd);
        }

    // reading the picture does not change the sound
    for (int media : { 0, 3 })
    {
        BeadsEngine a, b; a.prepare (48000.0); b.prepare (48000.0);
        const auto oa = play (a, media, false, 0.6, 0.2, false), ob = play (b, media, false, 0.6, 0.2, true);
        CHECK (oa == ob, "%s: sound identical with the picture read every block", kMedia[media]);
    }
    // an empty buffer is an empty picture; the synth source gives no picture
    {
        BeadsEngine e; e.prepare (48000.0);
        std::vector<float> pk (BeadsEngine::kPictureSlices); BeadsEngine::PictureInfo info;
        e.readPicture (pk.data(), info);
        float m = 0; for (float v : pk) m = std::max (m, v);
        CHECK (m == 0.0f, "an empty buffer draws nothing");
    }
    std::printf ("picture tests: %d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
