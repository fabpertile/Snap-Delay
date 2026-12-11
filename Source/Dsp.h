// Dsp.h - the whole audio engine, with no JUCE dependency (so it can be tested on its own).
// Input -> clean path, untouched
//       -> delay line (0 - 300 ms) whose time SNAPS between a LO and a HI value, then MIXED with the clean path (equal-power: 0 = clean only, 50 % = equal, 100 % = delayed only).
//
// The snap LFO is a square LFO: every half cycle it fires one snap.
//   ALTERNATE: the time goes LO, HI, LO, HI ...
//   RANDOM:    each snap picks a new random time anywhere between LO and HI.
// A snap is a short crossfade between the old and the new delay tap (the SNAP time), so it jumps to the new
// time without a click and without the pitch bend a gliding delay would give. The two gains always sum to 1,
// so if the old and new times are equal the level does not change at all.
#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <vector>

namespace sd
{
constexpr float kMaxDelayMs = 300.f;   // longest delay time
constexpr float kMaxSnapMs  = 50.f;    // longest crossfade between two delay times
constexpr int   kMaxChannels = 2;
constexpr int   kEventRing = 256;      // snaps remembered for the display

inline float clampf (float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

// One-pole smoother, used so knob moves never zipper.
struct Smooth
{
    float y = 0.f, a = 1.f;
    void setTime (float seconds, double fs) { a = seconds > 0.f ? 1.f - std::exp (-1.f / (seconds * (float) fs)) : 1.f; }
    void snap (float v) { y = v; }
    inline float process (float x) { y += a * (x - y); return y; }
};

// Circular buffer with a 4-point cubic Hermite read, so fractional delays stay clean.
// write() puts the newest sample at the write position; read (d) returns the signal d samples ago
// (d = 0 is the sample just written, so a zero delay is exactly the input).
struct DelayLine
{
    std::vector<float> buf;
    int mask = 0, pos = 0;

    void prepare (double fs, float maxMs)
    {
        const int need = (int) std::ceil ((double) maxMs * 0.001 * fs) + 8;
        int size = 16;
        while (size < need) size <<= 1;
        buf.assign ((size_t) size, 0.f);
        mask = size - 1;
        pos = 0;
    }
    inline void write (float x) { buf[(size_t) pos] = x; }
    inline void advance() { pos = (pos + 1) & mask; }

    inline float read (float d) const
    {
        const int i0 = (int) d;
        const float f = d - (float) i0;
        auto at = [this] (int k) { return buf[(size_t) ((pos - k) & mask)]; };
        const float xm1 = at (std::max (i0 - 1, 0)), x0 = at (i0), x1 = at (i0 + 1), x2 = at (i0 + 2);
        const float c1 = 0.5f * (x1 - xm1);
        const float c2 = xm1 - 2.5f * x0 + 2.f * x1 - 0.5f * x2;
        const float c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
        return ((c3 * f + c2) * f + c1) * f + x0;
    }
};

struct Params
{
    float loMs    = 50.f;    // 0 .. 300 ms, the short time
    float hiMs    = 150.f;   // 0 .. 300 ms, the long time
    float mix     = 0.5f;    // 0 = clean only, 0.5 = clean and delayed equal, 1 = delayed only
    float rateHz  = 1.f;     // snap LFO rate; it snaps twice per cycle
    float snapMs  = 5.f;     // 0 .. 50 ms, length of the crossfade at each snap (0 = hard cut)
    bool  random  = false;   // false = alternate LO / HI, true = random time between LO and HI
    bool  bypass  = false;
    float panDry   = 0.f;    // -1 = hard left .. 0 = centre .. +1 = hard right; the clean signal
    float panDelay = 0.f;    // same, for the delayed signal. Pan only acts when there are two output channels.
    float repeats  = 0.f;    // 0 .. 0.9, how much of the delayed signal is fed back into the delay (0 = a single echo)
    int   solo     = 0;      // 0 = off, 1 = hold the delay at LO, 2 = hold it at HI (for tuning to a beat)
};

constexpr float kMaxRepeats = 0.9f;   // feedback limit: every repeat is at least 0.9 dB quieter, so it always dies away

// Balance-style pan: 0 dB at the centre, moving to one side fades the other side out (quarter-cosine, so it
// is smooth). Works the same for a mono source copied to both sides and for a real stereo source.
inline void balanceGains (float pan, float& gl, float& gr)
{
    constexpr float k = 1.57079632679f;
    gl = pan > 0.f ? std::cos (pan * k) : 1.f;
    gr = pan < 0.f ? std::cos (-pan * k) : 1.f;
}

// ------------------------------------------------------------------------------------------------
class Engine
{
public:
    // readings for the user interface (written by the audio thread, read by the UI thread)
    std::atomic<float> peakIn[2], peakOut[2];
    std::atomic<int> outChannels { 2 };            // 1 = mono output (pan has no effect), 2 = stereo output
    std::atomic<float> delayNowMs { 50.f };        // delay time right now
    std::atomic<double> nowSec { 0.0 };            // audio time since prepare()
    std::atomic<long long> evCount { 0 };          // snaps so far
    std::atomic<int> evPos { 0 };                  // next slot of the ring below
    std::array<std::atomic<float>, kEventRing> evMs;      // delay time each snap went to
    std::array<std::atomic<double>, kEventRing> evSec;    // audio time of each snap

    Engine()
    {
        for (int c = 0; c < 2; ++c) { peakIn[c] = 0.f; peakOut[c] = 0.f; }
        for (auto& v : evMs)  v = 0.f;
        for (auto& v : evSec) v = 0.0;
    }

    void prepare (double sampleRate)
    {
        fs = sampleRate;
        for (auto& d : line) d.prepare (fs, kMaxDelayMs);
        sLo.setTime (0.030f, fs);
        sHi.setTime (0.030f, fs);
        sMix.setTime (0.015f, fs);
        sPanDry.setTime (0.015f, fs);
        sPanWet.setTime (0.015f, fs);
        sFb.setTime (0.015f, fs);
        phase = 0.0;
        lastHalf = 0;
        samplesDone = 0;
        rng = 0x1234567u;
        r = 0.5f;
        fade = 1.f;
        firstBlock = true;
        evCount = 0; evPos = 0; nowSec = 0.0;
    }

    // in place; numCh = 1 (mono) or 2 (stereo)
    void process (float* const* ch, int numCh, int n, const Params& p)
    {
        if (n <= 0) return;
        numCh = std::min (numCh, kMaxChannels);

        const float loT = clampf (p.loMs, 0.f, kMaxDelayMs);
        const float hiT = clampf (p.hiMs, 0.f, kMaxDelayMs);
        const float gT  = p.bypass ? 0.f : clampf (p.mix, 0.f, 1.f);   // bypass = fully dry
        const float pdT = p.bypass ? 0.f : clampf (p.panDry,   -1.f, 1.f);     // bypass is neutral: centre, no delay
        const float pwT = p.bypass ? 0.f : clampf (p.panDelay, -1.f, 1.f);
        const float fbT = clampf (p.repeats, 0.f, kMaxRepeats);
        const int solo = p.solo == 1 ? 1 : (p.solo == 2 ? 2 : 0);
        const float rate = clampf (p.rateHz, 0.01f, 50.f);
        const double inc = (double) rate / fs;               // LFO cycles per sample
        // the crossfade is kept shorter than half a snap period so one snap has finished before the next starts
        const float snapMs = std::min (clampf (p.snapMs, 0.f, kMaxSnapMs), 0.45f * 500.f / rate);
        const float fadeInc = 1.f / std::max (1.f, snapMs * 0.001f * (float) fs);
        const double msToSamples = 0.001 * fs;               // double, so whole-sample delays come out exactly whole

        if (firstBlock)
        {
            sLo.snap (loT); sHi.snap (hiT); sMix.snap (gT); sPanDry.snap (pdT); sPanWet.snap (pwT); sFb.snap (fbT);
            r = rand01();
            lastSolo = solo; lastRandom = p.random;
            lastHalf = solo == 2 ? 1 : 0;
            curD = prevD = pick (loT, hiT, lastHalf, p.random, solo);
            fade = 1.f;
            firstBlock = false;
        }

        float pkOut[2] = { 0.f, 0.f };

        for (int i = 0; i < n; ++i)
        {
            const float lo = sLo.process (loT);
            const float hi = sHi.process (hiT);
            const float mx = sMix.process (gT);
            const float dryG = std::cos (mx * 1.57079633f), wetG = std::sin (mx * 1.57079633f);   // equal-power
            const float fb = sFb.process (fbT);

            float dg[2] = { 1.f, 1.f }, wg[2] = { 1.f, 1.f };      // per-channel gains of the clean and the delayed signal
            const float pd = sPanDry.process (pdT), pw = sPanWet.process (pwT);
            if (numCh == 2) { balanceGains (pd, dg[0], dg[1]); balanceGains (pw, wg[0], wg[1]); }

            phase += inc;
            if (phase >= 1.0) phase -= 1.0;
            int half = phase >= 0.5 ? 1 : 0;
            if (solo != 0) half = solo == 2 ? 1 : 0;            // solo holds the time at LO or HI, the LFO is ignored
            // a snap happens on every LFO half cycle, and also when solo or the mode is switched (so those never click)
            const bool snapNow = half != lastHalf || solo != lastSolo || p.random != lastRandom;
            if (snapNow)
            {
                lastHalf = half; lastSolo = solo; lastRandom = p.random;
                prevD = curD;            // the old tap stays where it was and fades out
                fade = 0.f;
                r = rand01();            // used in random mode
            }
            curD = clampf (pick (lo, hi, half, p.random, solo), 0.f, kMaxDelayMs);   // follows knob moves smoothly
            if (snapNow) recordEvent (curD, (double) (samplesDone + i) / fs);

            float gc = 1.f, gp = 0.f;                         // crossfade, old tap -> new tap (gains always sum to 1)
            if (fade < 1.f)
            {
                gc = fade * fade * (3.f - 2.f * fade);        // smoothstep: no kink at either end
                gp = 1.f - gc;
                fade = std::min (1.f, fade + fadeInc);
            }
            const float dC = (float) ((double) curD * msToSamples), dP = (float) ((double) prevD * msToSamples);

            for (int c = 0; c < numCh; ++c)
            {
                const float x = ch[c][i];
                float w = x;                                  // what goes into the delay line
                if (fb > 1e-6f)                               // repeats: feed the delayed signal back in
                {
                    // read before writing, at least 2 samples back, so the loop never depends on the sample being written
                    float yf = gc * line[c].read (std::max (dC, 2.f));
                    if (gp > 0.f) yf += gp * line[c].read (std::max (dP, 2.f));
                    w += fb * yf;
                }
                line[c].write (w);
                float y = gc * line[c].read (dC);
                if (gp > 0.f) y += gp * line[c].read (dP);
                const float o = dryG * dg[c] * x + wetG * wg[c] * y;    // clean signal + delayed signal, each panned
                ch[c][i] = o;
                pkOut[c] = std::max (pkOut[c], std::abs (o));
                line[c].advance();
            }
        }
        samplesDone += n;

        nowSec.store ((double) samplesDone / fs);
        delayNowMs.store (curD);
        for (int c = 0; c < 2; ++c)
            peakOut[c].store (std::max (peakOut[c].load(), pkOut[c]));     // the UI reads and resets these
    }

    // The entry point for the plugin: any mix of mono / stereo input and mono / stereo output.
    //   mono   -> mono    straight through
    //   stereo -> stereo  straight through, both channels share one delay time
    //   mono   -> stereo  the mono signal is copied to both sides (dual mono)
    //   stereo -> mono    L and R are averaged first, (L + R) / 2, so a mono-compatible source keeps its level
    // ch must hold max (inCh, outCh) channel pointers. The input meters see the real input, before any summing.
    void processRouted (float* const* ch, int inCh, int outCh, int n, const Params& p)
    {
        if (n <= 0) return;
        inCh  = std::max (1, std::min (inCh,  kMaxChannels));
        outCh = std::max (1, std::min (outCh, kMaxChannels));

        measureInput (ch, inCh, n);
        outChannels.store (outCh);

        if (inCh == 2 && outCh == 1)
        {
            for (int i = 0; i < n; ++i) ch[0][i] = 0.5f * (ch[0][i] + ch[1][i]);
            std::fill (ch[1], ch[1] + n, 0.f);                       // not an output, but leave it clean
        }
        else if (inCh == 1 && outCh == 2)
        {
            std::copy (ch[0], ch[0] + n, ch[1]);
        }

        process (ch, outCh, n, p);

        if (outCh == 1)      // one output channel: show it on both meter bars
            peakOut[1].store (std::max (peakOut[1].load(), peakOut[0].load()));
    }

private:
    // peak of what the host sent us; a mono input is shown on both meter bars
    void measureInput (float* const* ch, int inCh, int n)
    {
        float pk[2] = { 0.f, 0.f };
        for (int c = 0; c < inCh; ++c)
            for (int i = 0; i < n; ++i)
                pk[c] = std::max (pk[c], std::abs (ch[c][i]));
        if (inCh == 1) pk[1] = pk[0];
        for (int c = 0; c < 2; ++c)
            peakIn[c].store (std::max (peakIn[c].load(), pk[c]));
    }

    // the delay time the current snap state asks for
    float pick (float lo, float hi, int half, bool random, int solo) const
    {
        if (solo == 1) return lo;
        if (solo == 2) return hi;
        if (random) { const float a = std::min (lo, hi), b = std::max (lo, hi); return a + r * (b - a); }
        return half ? hi : lo;
    }

    float rand01()    // xorshift32, deterministic so the tests are repeatable
    {
        rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
        return (float) (rng >> 8) * (1.f / 16777216.f);
    }

    void recordEvent (float ms, double sec)
    {
        const int pos = evPos.load (std::memory_order_relaxed);
        evMs[(size_t) pos].store (ms);
        evSec[(size_t) pos].store (sec);
        evCount.fetch_add (1);
        evPos.store ((pos + 1) % kEventRing, std::memory_order_release);
    }

    double fs = 44100.0;
    double phase = 0.0;
    long long samplesDone = 0;
    int lastHalf = 0, lastSolo = 0;
    bool lastRandom = false;
    uint32_t rng = 0x1234567u;
    float r = 0.5f;
    float curD = 50.f, prevD = 50.f, fade = 1.f;
    DelayLine line[kMaxChannels];
    Smooth sLo, sHi, sMix, sPanDry, sPanWet, sFb;
    bool firstBlock = true;
};
} // namespace sd
