// Stand-alone tests of the DSP engine (no JUCE needed):  g++ -O2 -std=c++17 -I../Source test_dsp.cpp -o test_dsp && ./test_dsp
#include "Dsp.h"
#include <cstdio>
#include <random>
#include <vector>

static int fails = 0;
#define CHECK(cond, ...) do { if (!(cond)) { ++fails; std::printf("FAIL: "); std::printf(__VA_ARGS__); std::printf("\n"); } else { std::printf("ok:   "); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

static void run (sd::Engine& e, std::vector<float>& L, std::vector<float>& R, const sd::Params& p, int block = 256)
{
    for (size_t i = 0; i < L.size(); i += (size_t) block)
    {
        float* ch[2] = { L.data() + i, R.data() + i };
        e.process (ch, 2, (int) std::min<size_t> ((size_t) block, L.size() - i), p);
    }
}

// the snaps remembered by the engine, oldest first
struct Ev { double sec; float ms; };
static std::vector<Ev> events (const sd::Engine& e)
{
    std::vector<Ev> v;
    const long long total = e.evCount.load();
    const int n = (int) std::min<long long> (total, sd::kEventRing), wp = e.evPos.load();
    for (int k = 0; k < n; ++k)
    {
        const int idx = (wp - n + k + sd::kEventRing) % sd::kEventRing;
        v.push_back ({ e.evSec[(size_t) idx].load(), e.evMs[(size_t) idx].load() });
    }
    return v;
}

// position of the largest sample in [from, to)
static int peakIn (const std::vector<float>& v, size_t from, size_t to)
{
    size_t best = from;
    for (size_t i = from; i < to; ++i) if (std::abs (v[i]) > std::abs (v[best])) best = i;
    return (int) best;
}

int main()
{
    const double fs = 48000.0;
    const double PI = 3.14159265358979323846;
    const int N = (int) (fs * 1);

    // 1. depth 0: output equals input
    {
        sd::Engine e; e.prepare (fs); sd::Params p; p.depth = 0.f;
        std::mt19937 rng (1); std::normal_distribution<float> nd (0.f, 0.2f);
        std::vector<float> L (N), R (N), L0, R0;
        for (int i = 0; i < N; ++i) { L[i] = nd (rng); R[i] = nd (rng); }
        L0 = L; R0 = R; run (e, L, R, p);
        double err = 0; for (int i = 0; i < N; ++i) err += std::abs (L[i] - L0[i]) + std::abs (R[i] - R0[i]);
        CHECK (err == 0.0, "depth 0 = input untouched (error %g)", err);
    }

    // 2. alternate mode, 1 Hz: first half second is LO (10 ms), second half second is HI (50 ms)
    //    an impulse at 0.1 s echoes 10 ms later, an impulse at 0.7 s echoes 50 ms later, both exactly on the sample
    {
        sd::Engine e; e.prepare (fs); sd::Params p; p.loMs = 10.f; p.hiMs = 50.f; p.depth = 1.f; p.rateHz = 1.f; p.snapMs = 5.f;
        std::vector<float> L (N, 0.f), R (N, 0.f);
        L[4800] = R[4800] = 1.f;      // 0.10 s, LO state
        L[33600] = R[33600] = 1.f;    // 0.70 s, HI state
        run (e, L, R, p);
        const int e1 = peakIn (L, 4801, 10000), e2 = peakIn (L, 33601, 40000);
        CHECK (e1 == 4800 + 480 && std::abs (L[e1] - 1.f) < 1e-4f, "LO state: echo at +%d samples (want 480), level %.4f", e1 - 4800, L[e1]);
        CHECK (e2 == 33600 + 2400 && std::abs (L[e2] - 1.f) < 1e-4f && std::abs (R[e2] - 1.f) < 1e-4f,
               "HI state: echo at +%d samples (want 2400), level %.4f, both channels", e2 - 33600, L[e2]);
    }

    // 3. alternate mode snaps exactly twice per LFO cycle and strictly alternates HI, LO, HI ...
    {
        sd::Engine e; e.prepare (fs); sd::Params p; p.loMs = 20.f; p.hiMs = 200.f; p.rateHz = 2.f; p.depth = 1.f;
        std::vector<float> L (N * 4, 0.f), R (N * 4, 0.f);
        run (e, L, R, p);
        const auto ev = events (e);
        bool alt = ev.size() == 16, timing = true;
        for (size_t i = 0; i < ev.size(); ++i)
        {
            alt = alt && std::abs (ev[i].ms - (i % 2 == 0 ? 200.f : 20.f)) < 0.01f;
            timing = timing && std::abs (ev[i].sec - 0.25 * (double) (i + 1)) < 2.0 / fs;
        }
        CHECK (alt, "alternate: %d snaps in 4 s at 2 Hz (want 16), HI, LO, HI, LO ...", (int) ev.size());
        CHECK (timing, "alternate: snaps land every 250 ms to the sample");
    }

    // 4. random mode: every value is between LO and HI, they spread over the whole range, and they are not all the same
    {
        sd::Engine e; e.prepare (fs); sd::Params p; p.loMs = 40.f; p.hiMs = 240.f; p.rateHz = 10.f; p.random = true; p.depth = 1.f;
        std::vector<float> L (N * 20, 0.f), R (N * 20, 0.f);    // 20 s at 10 Hz = 400 snaps, more than the ring holds
        run (e, L, R, p);
        const auto ev = events (e);
        float mn = 1e9f, mx = -1e9f; int same = 0;
        for (size_t i = 0; i < ev.size(); ++i)
        {
            mn = std::min (mn, ev[i].ms); mx = std::max (mx, ev[i].ms);
            if (i > 0 && ev[i].ms == ev[i - 1].ms) ++same;
        }
        CHECK (ev.size() == sd::kEventRing, "random: ring holds the last %d snaps", (int) ev.size());
        CHECK (mn >= 40.f && mx <= 240.f && mn < 70.f && mx > 210.f && same == 0,
               "random: %d snaps spread %.1f .. %.1f ms inside 40 .. 240, no repeats (%d)", (int) ev.size(), mn, mx, same);
    }

    // 5. random mode with LO above HI still stays between the two
    {
        sd::Engine e; e.prepare (fs); sd::Params p; p.loMs = 200.f; p.hiMs = 100.f; p.rateHz = 8.f; p.random = true;
        std::vector<float> L (N * 4, 0.f), R (N * 4, 0.f);
        run (e, L, R, p);
        float mn = 1e9f, mx = -1e9f;
        for (auto& v : events (e)) { mn = std::min (mn, v.ms); mx = std::max (mx, v.ms); }
        CHECK (mn >= 100.f && mx <= 200.f && mx - mn > 50.f, "random, LO 200 > HI 100: values %.1f .. %.1f", mn, mx);
    }

    // 6. depth scales the echo
    {
        sd::Engine e; e.prepare (fs); sd::Params p; p.loMs = 50.f; p.hiMs = 50.f; p.depth = 0.25f;
        std::vector<float> L (N, 0.f), R (N, 0.f); L[0] = 1.f;
        run (e, L, R, p);
        const int echo = peakIn (L, 10, 10000);
        CHECK (echo == 2400 && std::abs (L[echo] - 0.25f) < 1e-4f, "depth 0.25 -> echo %.4f at %d", L[echo], echo);
    }

    // 7. zero delay: output = input * (1 + depth)
    {
        sd::Engine e; e.prepare (fs); sd::Params p; p.loMs = 0.f; p.hiMs = 0.f; p.depth = 0.5f; p.rateHz = 7.f;
        std::mt19937 rng (2); std::normal_distribution<float> nd (0.f, 0.2f);
        std::vector<float> L (N), R (N), L0;
        for (int i = 0; i < N; ++i) { L[i] = nd (rng); R[i] = nd (rng); }
        L0 = L; run (e, L, R, p);
        double err = 0; for (int i = 0; i < N; ++i) err = std::max (err, (double) std::abs (L[i] - 1.5f * L0[i]));
        CHECK (err < 1e-6, "0 ms delay = input x 1.5 (max error %g)", err);
    }

    // 8. fractional delay quality: 1 kHz sine, 0.51 ms = 24.48 samples
    {
        sd::Engine e; e.prepare (fs); sd::Params p; p.loMs = 0.51f; p.hiMs = 0.51f; p.depth = 1.f;
        std::vector<float> L (N), R (N), L0;
        for (int i = 0; i < N; ++i) L[i] = R[i] = (float) std::sin (2 * PI * 1000.0 * i / fs);
        L0 = L; run (e, L, R, p);
        double err = 0;
        for (int i = 2000; i < N; ++i)
            err = std::max (err, std::abs (L[i] - (L0[i] + std::sin (2 * PI * 1000.0 * (i / fs - 0.00051)))));
        CHECK (err < 2e-3, "fractional delay of a 1 kHz sine, max error %g", err);
    }

    // 9. 300 ms is reachable at every common sample rate
    for (double rate : { 44100.0, 48000.0, 96000.0, 192000.0 })
    {
        sd::Engine e; e.prepare (rate); sd::Params p; p.loMs = 300.f; p.hiMs = 300.f; p.depth = 1.f;
        const int n = (int) (rate * 0.8);
        std::vector<float> L (n, 0.f), R (n, 0.f); L[0] = 1.f;
        run (e, L, R, p);
        const int want = (int) std::lround (0.3 * rate), echo = peakIn (L, 10, (size_t) n);
        CHECK (echo == want, "%.0f Hz: 300 ms echo at %d (want %d)", rate, echo, want);
    }

    // 10. SNAP time: a 200 Hz sine, LO 10 ms, HI 202.5 ms (exactly half a cycle apart, the worst case).
    //     With 5 ms of crossfade the delayed signal stays smooth; with 0 ms it jumps.
    {
        auto maxStep = [&] (float snapMs)
        {
            sd::Engine e; e.prepare (fs); sd::Params p; p.loMs = 10.f; p.hiMs = 202.5f; p.depth = 1.f; p.rateHz = 5.3f; p.snapMs = snapMs;   // 5.3 Hz: snaps do not all land on zero crossings
            std::vector<float> L (N), R (N), x;
            for (int i = 0; i < N; ++i) L[i] = R[i] = 0.5f * (float) std::sin (2 * PI * 200.0 * i / fs);
            x = L; run (e, L, R, p);
            float m = 0.f, prev = 0.f;
            for (int i = 12000; i < N; ++i) { const float y = L[i] - x[i]; if (i > 12000) m = std::max (m, std::abs (y - prev)); prev = y; }
            return m;
        };
        const float soft = maxStep (5.f), hard = maxStep (0.f);
        CHECK (soft < 0.05f, "SNAP 5 ms: largest step of the delayed signal %.4f (smooth)", soft);
        CHECK (hard > 0.8f, "SNAP 0 ms: largest step %.4f (a hard cut, as asked)", hard);
    }

    // 11. moving the LO knob while it is the active time glides, it does not click
    {
        sd::Engine e; e.prepare (fs); sd::Params p; p.loMs = 20.f; p.hiMs = 250.f; p.depth = 1.f; p.rateHz = 0.05f;
        std::vector<float> L (N), R (N);
        for (int i = 0; i < N; ++i) L[i] = R[i] = 0.5f * (float) std::sin (2 * PI * 200.0 * i / fs);
        std::vector<float> a (L.begin(), L.begin() + N / 2), b (R.begin(), R.begin() + N / 2);
        run (e, a, b, p);
        p.loMs = 250.f;
        std::vector<float> c (L.begin() + N / 2, L.end()), d (R.begin() + N / 2, R.end());
        run (e, c, d, p);
        float maxStep = 0.f;
        for (size_t i = 1; i < c.size(); ++i) maxStep = std::max (maxStep, std::abs (c[i] - c[i - 1]));
        CHECK (maxStep < 0.2f, "LO knob 20 -> 250 ms is smoothed (largest sample step %.3f)", maxStep);
    }

    // 12. bypass leaves the input untouched, and fades the delayed signal out when switched on
    {
        sd::Engine e; e.prepare (fs); sd::Params p; p.depth = 1.f; p.bypass = true;
        std::mt19937 rng (3); std::normal_distribution<float> nd (0.f, 0.2f);
        std::vector<float> L (N), R (N), L0;
        for (int i = 0; i < N; ++i) { L[i] = nd (rng); R[i] = nd (rng); }
        L0 = L; run (e, L, R, p);
        double err = 0; for (int i = 0; i < N; ++i) err += std::abs (L[i] - L0[i]);
        CHECK (err == 0.0, "bypass = input untouched (error %g)", err);

        sd::Engine e2; e2.prepare (fs); p.bypass = false; std::vector<float> A (N, 0.1f), B (N, 0.1f);
        run (e2, A, B, p); p.bypass = true; std::vector<float> C (N, 0.1f), D (N, 0.1f); run (e2, C, D, p);
        CHECK (std::abs (C[N - 1] - 0.1f) < 1e-4f, "bypass switched on: delayed signal fades out (%.6f)", C[N - 1]);
    }

    // 13. mono works, and extreme settings never produce NaN or out-of-range times
    for (int rnd = 0; rnd < 2; ++rnd)
    {
        sd::Engine e; e.prepare (fs); sd::Params p; p.loMs = -50.f; p.hiMs = 900.f; p.depth = 3.f; p.rateHz = 500.f; p.snapMs = 500.f; p.random = rnd == 1;
        std::mt19937 rng (4); std::normal_distribution<float> nd (0.f, 0.3f);
        std::vector<float> M (4096);
        bool ok = true; float tmin = 1e9f, tmax = -1e9f;
        for (int b = 0; b < 200; ++b)
        {
            for (auto& v : M) v = nd (rng);
            float* ch[1] = { M.data() };
            e.process (ch, 1, 4096, p);
            for (float v : M) ok = ok && std::isfinite (v);
            tmin = std::min (tmin, e.delayNowMs.load()); tmax = std::max (tmax, e.delayNowMs.load());
        }
        CHECK (ok && tmin >= 0.f && tmax <= 300.f, "mono, extreme settings, %s: finite output, time %.1f .. %.1f ms", rnd ? "random" : "alternate", tmin, tmax);
    }

    // 14. the result does not depend on how the host cuts the audio into blocks
    {
        std::mt19937 rng (5); std::normal_distribution<float> nd (0.f, 0.2f);
        std::vector<float> in (N);
        for (auto& v : in) v = nd (rng);
        sd::Params p; p.loMs = 17.f; p.hiMs = 121.f; p.rateHz = 6.f; p.random = true; p.depth = 0.8f;
        std::vector<float> o[2];
        int k = 0;
        for (int block : { 64, 1000 })
        {
            sd::Engine e; e.prepare (fs); o[k] = in; std::vector<float> R = in; run (e, o[k], R, p, block); ++k;
        }
        double err = 0; for (int i = 0; i < N; ++i) err = std::max (err, (double) std::abs (o[0][i] - o[1][i]));
        CHECK (err == 0.0, "block size 64 vs 1000 give identical audio (max difference %g)", err);
    }

    std::printf (fails == 0 ? "\nall tests passed\n" : "\n%d test(s) FAILED\n", fails);
    return fails == 0 ? 0 : 1;
}
