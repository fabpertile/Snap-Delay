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

// largest absolute value in [from, to)
static float mx2 (const std::vector<float>& v, size_t from, size_t to)
{
    float m = 0.f; for (size_t i = from; i < to; ++i) m = std::max (m, std::abs (v[i])); return m;
}

int main()
{
    const double fs = 48000.0;
    const double PI = 3.14159265358979323846;
    const int N = (int) (fs * 1);

    // 1. mix 0: output equals input
    {
        sd::Engine e; e.prepare (fs); sd::Params p; p.mix = 0.f;
        std::mt19937 rng (1); std::normal_distribution<float> nd (0.f, 0.2f);
        std::vector<float> L (N), R (N), L0, R0;
        for (int i = 0; i < N; ++i) { L[i] = nd (rng); R[i] = nd (rng); }
        L0 = L; R0 = R; run (e, L, R, p);
        double err = 0; for (int i = 0; i < N; ++i) err += std::abs (L[i] - L0[i]) + std::abs (R[i] - R0[i]);
        CHECK (err == 0.0, "mix 0 = input untouched (error %g)", err);
    }

    // 2. alternate mode, 1 Hz: first half second is LO (10 ms), second half second is HI (50 ms)
    //    an impulse at 0.1 s echoes 10 ms later, an impulse at 0.7 s echoes 50 ms later, both exactly on the sample
    {
        sd::Engine e; e.prepare (fs); sd::Params p; p.loMs = 10.f; p.hiMs = 50.f; p.mix = 1.f; p.rateHz = 1.f; p.snapMs = 5.f;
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
        sd::Engine e; e.prepare (fs); sd::Params p; p.loMs = 20.f; p.hiMs = 200.f; p.rateHz = 2.f; p.mix = 1.f;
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
        sd::Engine e; e.prepare (fs); sd::Params p; p.loMs = 40.f; p.hiMs = 240.f; p.rateHz = 10.f; p.random = true; p.mix = 1.f;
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

    // 6. mix 0.25: equal-power law, wet = sin(22.5 deg)
    {
        sd::Engine e; e.prepare (fs); sd::Params p; p.loMs = 50.f; p.hiMs = 50.f; p.mix = 0.5f;
        std::vector<float> L (N, 0.f), R (N, 0.f); L[0] = 1.f;
        run (e, L, R, p);
        const int echo = peakIn (L, 10, 10000);
        CHECK (echo == 2400 && std::abs (L[echo] - 0.70711f) < 1e-4f, "mix 0.5 -> echo %.4f at %d", L[echo], echo);
    }

    // 7. zero delay at mix 0.5: dry + wet = input * (cos45 + sin45) = input * 1.4142
    {
        sd::Engine e; e.prepare (fs); sd::Params p; p.loMs = 0.f; p.hiMs = 0.f; p.mix = 0.5f; p.rateHz = 7.f;
        std::mt19937 rng (2); std::normal_distribution<float> nd (0.f, 0.2f);
        std::vector<float> L (N), R (N), L0;
        for (int i = 0; i < N; ++i) { L[i] = nd (rng); R[i] = nd (rng); }
        L0 = L; run (e, L, R, p);
        double err = 0; for (int i = 0; i < N; ++i) err = std::max (err, (double) std::abs (L[i] - 1.41421356f * L0[i]));
        CHECK (err < 1e-6, "0 ms delay at mix 50 pct = input x 1.4142 (max error %g)", err);
    }

    // 8. fractional delay quality: 1 kHz sine, 0.51 ms = 24.48 samples
    {
        sd::Engine e; e.prepare (fs); sd::Params p; p.loMs = 0.51f; p.hiMs = 0.51f; p.mix = 1.f;
        std::vector<float> L (N), R (N), L0;
        for (int i = 0; i < N; ++i) L[i] = R[i] = (float) std::sin (2 * PI * 1000.0 * i / fs);
        L0 = L; run (e, L, R, p);
        double err = 0;
        for (int i = 2000; i < N; ++i)
            err = std::max (err, std::abs (L[i] - (std::sin (2 * PI * 1000.0 * (i / fs - 0.00051)))));
        CHECK (err < 2e-3, "fractional delay of a 1 kHz sine, max error %g", err);
    }

    // 9. 300 ms is reachable at every common sample rate
    for (double rate : { 44100.0, 48000.0, 96000.0, 192000.0 })
    {
        sd::Engine e; e.prepare (rate); sd::Params p; p.loMs = 300.f; p.hiMs = 300.f; p.mix = 1.f;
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
            sd::Engine e; e.prepare (fs); sd::Params p; p.loMs = 10.f; p.hiMs = 202.5f; p.mix = 1.f; p.rateHz = 5.3f; p.snapMs = snapMs;   // 5.3 Hz: snaps do not all land on zero crossings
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
        sd::Engine e; e.prepare (fs); sd::Params p; p.loMs = 20.f; p.hiMs = 250.f; p.mix = 1.f; p.rateHz = 0.05f;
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
        sd::Engine e; e.prepare (fs); sd::Params p; p.mix = 1.f; p.bypass = true;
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
        sd::Engine e; e.prepare (fs); sd::Params p; p.loMs = -50.f; p.hiMs = 900.f; p.mix = 3.f; p.rateHz = 500.f; p.snapMs = 500.f; p.random = rnd == 1;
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
        sd::Params p; p.loMs = 17.f; p.hiMs = 121.f; p.rateHz = 6.f; p.random = true; p.mix = 0.8f;
        std::vector<float> o[2];
        int k = 0;
        for (int block : { 64, 1000 })
        {
            sd::Engine e; e.prepare (fs); o[k] = in; std::vector<float> R = in; run (e, o[k], R, p, block); ++k;
        }
        double err = 0; for (int i = 0; i < N; ++i) err = std::max (err, (double) std::abs (o[0][i] - o[1][i]));
        CHECK (err == 0.0, "block size 64 vs 1000 give identical audio (max difference %g)", err);
    }

    // 15. routing: every mix of mono / stereo in and out
    {
        std::mt19937 rng (6); std::normal_distribution<float> nd (0.f, 0.2f);
        std::vector<float> a (N), b (N);
        for (int i = 0; i < N; ++i) { a[i] = nd (rng); b[i] = nd (rng); }
        sd::Params p; p.loMs = 23.f; p.hiMs = 140.f; p.rateHz = 3.f; p.random = true; p.mix = 0.7f;

        auto routed = [&] (int inCh, int outCh, std::vector<float>& x, std::vector<float>& y)
        {
            sd::Engine e; e.prepare (fs);
            for (size_t i = 0; i < x.size(); i += 300)
            {
                const int n = (int) std::min<size_t> (300, x.size() - i);
                float* ch[2] = { x.data() + i, y.data() + i };
                e.processRouted (ch, inCh, outCh, n, p);
            }
        };
        auto reference = [&] (std::vector<float> in)      // one channel through the plain engine
        {
            sd::Engine e; e.prepare (fs);
            for (size_t i = 0; i < in.size(); i += 300)
            {
                float* ch[1] = { in.data() + i };
                e.process (ch, 1, (int) std::min<size_t> (300, in.size() - i), p);
            }
            return in;
        };
        auto maxDiff = [&] (const std::vector<float>& u, const std::vector<float>& v)
        {
            double m = 0; for (size_t i = 0; i < u.size(); ++i) m = std::max (m, (double) std::abs (u[i] - v[i])); return m;
        };

        // mono -> mono
        { auto x = a; auto y = b; routed (1, 1, x, y); CHECK (maxDiff (x, reference (a)) == 0.0, "mono -> mono = plain engine"); }

        // mono -> stereo: both outputs carry the same processed signal
        {
            auto x = a; std::vector<float> y (N, 9.f);          // 9.f = junk the host left in the unused channel
            routed (1, 2, x, y);
            const auto ref = reference (a);
            CHECK (maxDiff (x, ref) == 0.0 && maxDiff (y, ref) == 0.0, "mono -> stereo: left and right both equal the mono result");
        }

        // stereo -> mono: the engine sees (L + R) / 2
        {
            auto x = a; auto y = b; routed (2, 1, x, y);
            std::vector<float> mid (N); for (int i = 0; i < N; ++i) mid[i] = 0.5f * (a[i] + b[i]);
            CHECK (maxDiff (x, reference (mid)) == 0.0, "stereo -> mono = engine fed with (L+R)/2");
        }

        // stereo -> mono keeps a mono-compatible source (L = R) at unity level
        {
            sd::Params q = p; q.mix = 0.f;
            sd::Engine e; e.prepare (fs);
            auto x = a, y = a; float* ch[2] = { x.data(), y.data() };
            e.processRouted (ch, 2, 1, N, q);
            CHECK (maxDiff (x, a) < 1e-7, "stereo -> mono with L = R, no delay: level unchanged");
        }

        // stereo -> stereo: each channel through the engine, same as before
        {
            auto x = a; auto y = b; routed (2, 2, x, y);
            sd::Engine e; e.prepare (fs); auto x2 = a, y2 = b;
            for (size_t i = 0; i < x2.size(); i += 300)
            {
                const int n = (int) std::min<size_t> (300, x2.size() - i);
                float* ch[2] = { x2.data() + i, y2.data() + i };
                e.process (ch, 2, n, p);
            }
            CHECK (maxDiff (x, x2) == 0.0 && maxDiff (y, y2) == 0.0, "stereo -> stereo = plain engine, both channels");
        }

        // meters: input is measured before any summing, a mono output shows on both bars, a mono input on both bars
        {
            sd::Params q; q.mix = 0.f;
            sd::Engine e; e.prepare (fs);
            std::vector<float> L (480, 0.f), R (480, 0.f); L[10] = 0.5f; R[20] = -0.25f;
            float* ch[2] = { L.data(), R.data() };
            e.processRouted (ch, 2, 1, 480, q);
            CHECK (std::abs (e.peakIn[0].load() - 0.5f) < 1e-6f && std::abs (e.peakIn[1].load() - 0.25f) < 1e-6f,
                   "stereo in: input meters show L %.3f and R %.3f (want 0.5, 0.25)", e.peakIn[0].load(), e.peakIn[1].load());
            CHECK (e.peakOut[0].load() == e.peakOut[1].load() && e.peakOut[0].load() > 0.1f,
                   "mono out: both output bars show the same level (%.3f)", e.peakOut[0].load());

            sd::Engine e2; e2.prepare (fs);
            std::vector<float> M (480, 0.f), J (480, 0.f); M[5] = 0.4f;
            float* ch2[2] = { M.data(), J.data() };
            e2.processRouted (ch2, 1, 2, 480, q);
            CHECK (std::abs (e2.peakIn[0].load() - 0.4f) < 1e-6f && e2.peakIn[0].load() == e2.peakIn[1].load(),
                   "mono in: both input bars show %.3f", e2.peakIn[0].load());
        }
    }

    // 16. pan knobs: the clean signal and the delayed signal are placed independently
    {
        auto runPan = [&] (int inCh, int outCh, const sd::Params& p, std::vector<float>& L, std::vector<float>& R)
        {
            sd::Engine e; e.prepare (fs);
            for (size_t i = 0; i < L.size(); i += 256)
            {
                const int n = (int) std::min<size_t> (256, L.size() - i);
                float* ch[2] = { L.data() + i, R.data() + i };
                e.processRouted (ch, inCh, outCh, n, p);
            }
        };
        auto mx = [] (const std::vector<float>& v, size_t from, size_t to)
        {
            float m = 0.f; for (size_t i = from; i < to; ++i) m = std::max (m, std::abs (v[i])); return m;
        };
        auto impulse = [&] { std::vector<float> v (N, 0.f); v[0] = 1.f; return v; };
        const size_t echo = 2400;     // 50 ms

        sd::Params p; p.loMs = 50.f; p.hiMs = 50.f; p.mix = 0.5f;   // equal-power: both paths at k
        const float k = 0.70710678f;

        // dry hard left, delay hard right, mono in: the dry impulse only on L, the echo only on R
        {
            sd::Params q = p; q.panDry = -1.f; q.panDelay = 1.f;
            auto L = impulse(), R = std::vector<float> (N, 0.f);
            runPan (1, 2, q, L, R);
            CHECK (std::abs (L[0] - k) < 1e-5f && std::abs (R[0]) < 1e-6f && mx (L, 100, N) < 1e-6f && std::abs (R[echo] - k) < 1e-4f,
                   "dry left + delay right: dry only on L (%.3f), echo only on R (%.3f)", L[0], R[echo]);
        }

        // delay hard right, dry centre: dry on both sides, echo only on the right
        {
            sd::Params q = p; q.panDelay = 1.f;
            auto L = impulse(), R = std::vector<float> (N, 0.f);
            runPan (1, 2, q, L, R);
            CHECK (std::abs (L[0] - k) < 1e-5f && std::abs (R[0] - k) < 1e-5f && mx (L, 100, N) < 1e-6f && std::abs (R[echo] - k) < 1e-4f,
                   "delay right, dry centre: dry on both sides, echo only on R");
        }

        // half way: the far side drops to cos (45 deg) = 0.7071, the near side stays at unity
        {
            sd::Params q = p; q.panDry = 0.5f; q.panDelay = -0.5f;
            auto L = impulse(), R = std::vector<float> (N, 0.f);
            runPan (1, 2, q, L, R);
            // dry panned half right: L drops to 0.7071, R stays 1. Delay panned half left: R drops to 0.7071, L stays 1.
            CHECK (std::abs (L[0] - 0.5f) < 1e-4f && std::abs (R[0] - k) < 1e-5f &&
                   std::abs (L[echo] - k) < 1e-4f && std::abs (R[echo] - 0.5f) < 1e-4f,
                   "half pan: far side %.4f (want 0.5 = k*0.7071), near side k", L[0]);
        }

        // centre / default: nothing changes
        {
            auto L = impulse(), R = std::vector<float> (N, 0.f);
            runPan (1, 2, p, L, R);
            CHECK (std::abs (L[0] - k) < 1e-5f && std::abs (R[0] - k) < 1e-5f && std::abs (L[echo] - k) < 1e-4f && std::abs (R[echo] - k) < 1e-4f,
                   "pans at centre: both sides identical, as before");
        }

        // mono output: the pan knobs have no effect
        {
            sd::Params q = p; q.panDry = -1.f; q.panDelay = 1.f;
            auto L1 = impulse(), R1 = std::vector<float> (N, 0.f), L2 = impulse(), R2 = std::vector<float> (N, 0.f);
            runPan (1, 1, q, L1, R1); runPan (1, 1, p, L2, R2);
            double d = 0; for (int i = 0; i < N; ++i) d = std::max (d, (double) std::abs (L1[i] - L2[i]));
            CHECK (d == 0.0, "mono output: pan knobs ignored (difference %g)", d);
        }

        // real stereo source: the pan is a balance, the far side fades out while the near side is untouched
        {
            sd::Params q = p; q.mix = 0.f; q.panDry = 1.f;
            std::vector<float> L (N, 0.3f), R (N, 0.2f);
            runPan (2, 2, q, L, R);
            CHECK (std::abs (L[N - 1]) < 1e-6f && std::abs (R[N - 1] - 0.2f) < 1e-6f, "stereo source, dry hard right: L removed (%.5f), R untouched (%.4f)", L[N - 1], R[N - 1]);
        }

        // bypass ignores the pans completely
        {
            sd::Params q = p; q.panDry = -1.f; q.panDelay = 1.f; q.bypass = true;
            std::mt19937 rng (8); std::normal_distribution<float> nd (0.f, 0.2f);
            std::vector<float> L (N), R (N), x (N);
            for (auto& v : L) v = nd (rng);
            x = L;
            runPan (1, 2, q, L, R);
            double d = 0; for (int i = 0; i < N; ++i) d = std::max (d, (double) std::max (std::abs (L[i] - x[i]), std::abs (R[i] - x[i])));
            CHECK (d == 0.0, "bypass: pans neutral, both sides equal the input (difference %g)", d);
        }

        // swinging the pan knob from hard left to hard right does not click
        {
            sd::Engine e; e.prepare (fs); sd::Params q = p; q.mix = 0.f; q.panDry = -1.f;
            std::vector<float> L (N), R (N);
            for (int i = 0; i < N; ++i) L[i] = 0.5f * (float) std::sin (2 * PI * 200.0 * i / fs);
            float maxStep = 0.f, prevL = 0.f, prevR = 0.f;
            for (size_t i = 0; i < L.size(); i += 256)
            {
                if (i == (size_t) (N / 2 / 256 * 256)) q.panDry = 1.f;
                const int n = (int) std::min<size_t> (256, L.size() - i);
                float* ch[2] = { L.data() + i, R.data() + i };
                e.processRouted (ch, 1, 2, n, q);
                for (int k = 0; k < n; ++k)
                {
                    if (i > 0 || k > 0) maxStep = std::max (maxStep, std::max (std::abs (ch[0][k] - prevL), std::abs (ch[1][k] - prevR)));
                    prevL = ch[0][k]; prevR = ch[1][k];
                }
            }
            CHECK (maxStep < 0.05f, "pan swing L -> R: largest sample step %.4f (smooth)", maxStep);
        }
    }

    // 17. repeats: each repeat is the previous one times the repeats amount
    {
        sd::Engine e; e.prepare (fs); sd::Params p; p.loMs = 50.f; p.hiMs = 50.f; p.mix = 1.f; p.repeats = 0.5f;
        std::vector<float> L (N, 0.f), R (N, 0.f); L[0] = R[0] = 1.f;
        run (e, L, R, p);
        bool ok = true; float lv[5];
        for (int k = 1; k <= 5; ++k) { lv[k - 1] = L[(size_t) (2400 * k)]; ok = ok && std::abs (lv[k - 1] - std::pow (0.5f, (float) (k - 1))) < 1e-3f; }
        CHECK (ok, "repeats 50%%: echoes %.3f %.3f %.3f %.3f %.3f (want 1, .5, .25, .125, .0625)", lv[0], lv[1], lv[2], lv[3], lv[4]);
        double between = 0; for (int i = 10; i < 2300; ++i) between = std::max (between, (double) std::abs (L[i]));
        CHECK (between < 1e-6, "repeats: silence between the echoes (%g)", between);
    }

    // 17b. repeats off: exactly one echo, as before
    {
        sd::Engine e; e.prepare (fs); sd::Params p; p.loMs = 50.f; p.hiMs = 50.f; p.mix = 1.f; p.repeats = 0.f;
        std::vector<float> L (N, 0.f), R (N, 0.f); L[0] = R[0] = 1.f;
        run (e, L, R, p);
        CHECK (std::abs (L[2400] - 1.f) < 1e-4f && mx2 (L, 2401, N) < 1e-6f, "repeats 0%%: a single echo");
    }

    // 17c. repeats at the maximum are limited, decay, and stay finite even at 0 ms delay and with the delay snapping
    {
        bool ok = true; float peak = 0.f;
        for (float lo : { 0.f, 0.02f, 1.f, 50.f })
        {
            sd::Engine e; e.prepare (fs); sd::Params p; p.loMs = lo; p.hiMs = 120.f; p.mix = 1.f; p.repeats = 5.f; p.rateHz = 9.f; p.snapMs = 3.f;
            std::mt19937 rng (9); std::normal_distribution<float> nd (0.f, 0.1f);
            std::vector<float> M (4096);
            for (int b = 0; b < 300; ++b)
            {
                for (auto& v : M) v = b < 20 ? nd (rng) : 0.f;       // noise for a moment, then silence: the tail must decay
                float* ch[1] = { M.data() };
                e.process (ch, 1, 4096, p);
                for (float v : M) { ok = ok && std::isfinite (v); if (b < 20) peak = std::max (peak, std::abs (v)); }
            }
            float tail = 0.f; for (float v : M) tail = std::max (tail, std::abs (v));
            ok = ok && tail < 0.01f;
        }
        CHECK (ok && peak < 5.f, "repeats at the limit: finite, bounded (peak %.2f) and the tail dies away", peak);
    }

    // 18. solo: LO / HI is held, the LFO is ignored, no snaps happen
    {
        sd::Params p; p.loMs = 10.f; p.hiMs = 50.f; p.mix = 1.f; p.rateHz = 1.f;
        for (int which = 1; which <= 2; ++which)
        {
            sd::Engine e; e.prepare (fs); p.solo = which;
            std::vector<float> L (N, 0.f), R (N, 0.f);
            L[4800] = R[4800] = 1.f;       // 0.1 s: normally LO
            L[33600] = R[33600] = 1.f;     // 0.7 s: normally HI
            run (e, L, R, p);
            const int want = which == 1 ? 480 : 2400;
            const int e1 = peakIn (L, 4801, 10000), e2 = peakIn (L, 33601, 40000);
            CHECK (e1 == 4800 + want && e2 == 33600 + want && e.evCount.load() == 0,
                   "solo %s: both echoes %d samples late (want %d), %d snaps", which == 1 ? "LO" : "HI", e1 - 4800, want, (int) e.evCount.load());
        }
        // random mode ignores the random pick while soloed
        sd::Engine e; e.prepare (fs); p.solo = 1; p.random = true;
        std::vector<float> L (N, 0.f), R (N, 0.f); run (e, L, R, p);
        CHECK (e.delayNowMs.load() == 10.f && e.evCount.load() == 0, "solo LO in random mode: held at %.1f ms", e.delayNowMs.load());
    }

    // 19. switching solo on and off, and switching the mode, never clicks (the snap crossfade covers it)
    {
        auto worstStep = [&] (int what)      // what: 0 solo on/off, 1 mode alternate <-> random
        {
            sd::Engine e; e.prepare (fs); sd::Params p; p.loMs = 10.f; p.hiMs = 202.5f; p.mix = 1.f; p.rateHz = 0.1f; p.snapMs = 5.f;
            std::vector<float> L (N * 2), R (N * 2), x;
            for (size_t i = 0; i < L.size(); ++i) L[i] = R[i] = 0.5f * (float) std::sin (2 * PI * 200.0 * (double) i / fs);
            x = L;
            float m = 0.f, prev = 0.f;
            for (size_t i = 0; i < L.size(); i += 256)
            {
                const size_t seg = i / 256;
                if (what == 0) p.solo = (seg / 40) % 3 == 1 ? 2 : ((seg / 40) % 3 == 2 ? 1 : 0);
                else           p.random = (seg / 40) % 2 == 1;
                const int n = (int) std::min<size_t> (256, L.size() - i);
                float* ch[2] = { L.data() + i, R.data() + i };
                e.process (ch, 2, n, p);
                for (int k = 0; k < n; ++k)
                {
                    const float y = ch[0][k] - x[i + (size_t) k];
                    if (i > 12000) m = std::max (m, std::abs (y - prev));
                    prev = y;
                }
            }
            return m;
        };
        const float s = worstStep (0), md = worstStep (1);
        CHECK (s < 0.05f, "solo on / off: largest step of the delayed signal %.4f (smooth)", s);
        CHECK (md < 0.05f, "mode switch alternate / random: largest step %.4f (smooth)", md);
    }

    std::printf (fails == 0 ? "\nall tests passed\n" : "\n%d test(s) FAILED\n", fails);
    return fails == 0 ? 0 : 1;
}
