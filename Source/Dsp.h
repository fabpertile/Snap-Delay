// Dsp.h - the whole audio engine, with no JUCE dependency (so it can be tested on its own).
// Input -> clean path, untouched
//       -> delay line (0 - 300 ms) whose time SNAPS between a LO and a HI value, then Depth gain, summed onto the clean path.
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
    float depth   = 0.5f;    // 0 .. 1, level of the delayed signal
    float rateHz  = 1.f;     // snap LFO rate; it snaps twice per cycle
    float snapMs  = 5.f;     // 0 .. 50 ms, length of the crossfade at each snap (0 = hard cut)
    bool  random  = false;   // false = alternate LO / HI, true = random time between LO and HI
    bool  bypass  = false;
};

// ------------------------------------------------------------------------------------------------
class Engine
{
public:
    // readings for the user interface (written by the audio thread, read by the UI thread)
    std::atomic<float> peakIn[2], peakOut[2];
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
        sDepth.setTime (0.015f, fs);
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
        const float gT  = p.bypass ? 0.f : clampf (p.depth, 0.f, 1.f);
        const float rate = clampf (p.rateHz, 0.01f, 50.f);
        const double inc = (double) rate / fs;               // LFO cycles per sample
        // the crossfade is kept shorter than half a snap period so one snap has finished before the next starts
        const float snapMs = std::min (clampf (p.snapMs, 0.f, kMaxSnapMs), 0.45f * 500.f / rate);
        const float fadeInc = 1.f / std::max (1.f, snapMs * 0.001f * (float) fs);
        const float msToSamples = 0.001f * (float) fs;

        if (firstBlock)
        {
            sLo.snap (loT); sHi.snap (hiT); sDepth.snap (gT);
            r = rand01();
            curD = prevD = pick (loT, hiT, 0, p.random);
            fade = 1.f;
            firstBlock = false;
        }

        float pkIn[2] = { 0.f, 0.f }, pkOut[2] = { 0.f, 0.f };

        for (int i = 0; i < n; ++i)
        {
            const float lo = sLo.process (loT);
            const float hi = sHi.process (hiT);
            const float g  = sDepth.process (gT);

            phase += inc;
            if (phase >= 1.0) phase -= 1.0;
            const int half = phase >= 0.5 ? 1 : 0;
            const bool snapNow = half != lastHalf;
            if (snapNow)
            {
                lastHalf = half;
                prevD = curD;            // the old tap stays where it was and fades out
                fade = 0.f;
                r = rand01();            // used in random mode
            }
            curD = clampf (pick (lo, hi, half, p.random), 0.f, kMaxDelayMs);   // follows knob moves smoothly
            if (snapNow) recordEvent (curD, (double) (samplesDone + i) / fs);

            float gc = 1.f, gp = 0.f;                         // crossfade, old tap -> new tap (gains always sum to 1)
            if (fade < 1.f)
            {
                gc = fade * fade * (3.f - 2.f * fade);        // smoothstep: no kink at either end
                gp = 1.f - gc;
                fade = std::min (1.f, fade + fadeInc);
            }
            const float dC = curD * msToSamples, dP = prevD * msToSamples;

            for (int c = 0; c < numCh; ++c)
            {
                const float x = ch[c][i];
                line[c].write (x);
                float y = gc * line[c].read (dC);
                if (gp > 0.f) y += gp * line[c].read (dP);
                const float o = x + g * y;                    // clean signal + delayed signal
                ch[c][i] = o;
                pkIn[c]  = std::max (pkIn[c],  std::abs (x));
                pkOut[c] = std::max (pkOut[c], std::abs (o));
                line[c].advance();
            }
        }
        samplesDone += n;

        nowSec.store ((double) samplesDone / fs);
        delayNowMs.store (curD);
        for (int c = 0; c < 2; ++c)
        {
            peakIn[c].store  (std::max (peakIn[c].load(),  pkIn[c]));      // the UI reads and resets these
            peakOut[c].store (std::max (peakOut[c].load(), pkOut[c]));
        }
    }

private:
    // the delay time the current snap state asks for
    float pick (float lo, float hi, int half, bool random) const
    {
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
    int lastHalf = 0;
    uint32_t rng = 0x1234567u;
    float r = 0.5f;
    float curD = 50.f, prevD = 50.f, fade = 1.f;
    DelayLine line[kMaxChannels];
    Smooth sLo, sHi, sDepth;
    bool firstBlock = true;
};
} // namespace sd
