// Displays.h - the custom display components (delay range bar, snap history, level meters),
// dressed in the same Pultec-style look as AUTO AIUTO and Phase Width 4: recessed windows, lamp-coloured readouts.
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "Dsp.h"
#include "VintageArt.h"

namespace sdui
{
using juce::Colour;
using juce::Graphics;

inline Colour cream()      { return Colour (0xfff0ecdc); }
inline Colour mutedCream() { return Colour (0xffc4c6bc); }
inline Colour amberLed()   { return Colour (0xffffad35); }
inline Colour greenLed()   { return Colour (0xff4fe05a); }
inline Colour redLed()     { return Colour (0xffff4a30); }
inline Colour greyLed()    { return Colour (0xff8d9088); }

inline juce::Font boldFont (float size) { return juce::Font (juce::FontOptions (size, juce::Font::bold)); }

// a lit bar segment: soft glow, gradient body, glass catch-light
inline void drawLitBar (Graphics& g, juce::Rectangle<float> r, Colour c)
{
    if (r.getWidth() <= 0.f || r.getHeight() <= 0.f) return;
    g.setColour (c.withAlpha (0.20f));
    g.fillRoundedRectangle (r.expanded (1.5f), 2.0f);
    g.setGradientFill (juce::ColourGradient (c.brighter (0.25f), r.getX(), r.getY(), c.darker (0.2f), r.getX(), r.getBottom(), false));
    g.fillRoundedRectangle (r, 1.2f);
    g.setColour (juce::Colours::white.withAlpha (0.28f));
    g.drawLine (r.getX() + 1.f, r.getY() + 0.8f, r.getRight() - 1.f, r.getY() + 0.8f, 0.7f);
}

// ---------------------------------------------------------------------------------------------
// Delay time right now on a 0 .. 300 ms scale. The two white markers are LO and HI, the lit bar jumps between them.
class DelayBar : public juce::Component
{
public:
    void setValues (float nowMs, float loMs, float hiMs)
    {
        if (std::abs (nowMs - now) < 0.02f && std::abs (loMs - lo) < 0.02f && std::abs (hiMs - hi) < 0.02f) return;
        now = nowMs; lo = loMs; hi = hiMs;
        repaint();
    }

    void paint (Graphics& g) override
    {
        const float w = (float) getWidth(), barH = 18.f;
        const float maxMs = sd::kMaxDelayMs;

        // bar
        const auto win = juce::Rectangle<float> (0.f, 0.f, w, barH).reduced (1.5f, 1.f);
        vintage::drawWindow (g, win);
        const auto inner = win.reduced (3.f, 3.f);
        drawLitBar (g, juce::Rectangle<float> (inner.getX(), inner.getY(), inner.getWidth() * now / maxMs, inner.getHeight()),
                    now < 0.05f ? greyLed() : amberLed());
        g.setColour (cream().withAlpha (0.22f));
        for (int i = 1; i < 4; ++i)
        {
            const float x = inner.getX() + inner.getWidth() * (float) i / 4.f;
            g.drawLine (x, inner.getY(), x, inner.getBottom());
        }
        g.setColour (cream().withAlpha (0.9f));
        for (float ms : { lo, hi })       // LO and HI markers
        {
            const float x = inner.getX() + inner.getWidth() * sd::clampf (ms, 0.f, maxMs) / maxMs;
            g.drawLine (x, win.getY() + 1.f, x, win.getBottom() - 1.f, 1.6f);
        }

        // scale
        static const char* marks[5] = { "0", "75", "150", "225", "300 MS" };
        g.setFont (boldFont (9.f));
        g.setColour (mutedCream());
        for (int i = 0; i < 5; ++i)
        {
            const float x = inner.getX() + inner.getWidth() * (float) i / 4.f;
            const auto just = i == 0 ? juce::Justification::centredLeft
                                     : (i == 4 ? juce::Justification::centredRight : juce::Justification::centred);
            const float bx = i == 0 ? x - 3.f : (i == 4 ? x + 3.f - 56.f : x - 28.f);
            g.drawText (marks[i], juce::Rectangle<float> (bx, barH + 1.f, 56.f, 13.f), just, false);
        }

        // big readout
        const auto readout = juce::Rectangle<float> (0.f, 40.f, w, 30.f).reduced (1.5f, 1.f);
        vintage::drawWindow (g, readout);
        g.setFont (boldFont (20.f));
        g.setColour (now < 0.05f ? greyLed() : amberLed());
        g.drawText (juce::String (now, 1) + " MS", readout.toNearestInt(), juce::Justification::centred, false);

        g.setFont (boldFont (9.5f));
        g.setColour (cream());
        g.drawText ("LO  " + juce::String (lo, 1) + " MS      HI  " + juce::String (hi, 1) + " MS",
                    0, 76, getWidth(), 14, juce::Justification::centred, false);
    }

private:
    float now = 50.f, lo = 50.f, hi = 150.f;
};

// ---------------------------------------------------------------------------------------------
// The last three seconds of delay time, drawn from the snaps the engine really made (so it shows exactly what you hear):
// LO and HI as dotted guide lines, the delay time as stepped amber trace, a lamp at "now".
class SnapScope : public juce::Component
{
public:
    explicit SnapScope (sd::Engine& e) : engine (e) {}

    void setValues (float loMs, float hiMs, float rateHz, bool isRandom, int soloMode)
    {
        lo = loMs; hi = hiMs; rate = rateHz; random = isRandom; solo = soloMode;
        repaint();
    }

    void paint (Graphics& g) override
    {
        const float maxMs = sd::kMaxDelayMs;
        const double span = 3.0;
        const auto win = getLocalBounds().toFloat().reduced (1.5f);
        vintage::drawWindow (g, win);
        g.saveState();
        g.reduceClipRegion (win.reduced (1.f).toNearestInt());
        g.setGradientFill (juce::ColourGradient (Colour (0xff1a1208), win.getCentreX(), win.getCentreY(),
                                                 Colour (0xff060402), win.getX(), win.getY(), true));
        g.fillRect (win);

        const auto plot = win.reduced (30.f, 12.f);
        auto yFor = [&] (float ms) { return plot.getBottom() - plot.getHeight() * sd::clampf (ms, 0.f, maxMs) / maxMs; };

        // grid and scale
        g.setFont (boldFont (8.5f));
        for (int i = 0; i <= 2; ++i)
        {
            const float ms = maxMs * (float) i / 2.f, y = yFor (ms);
            g.setColour (cream().withAlpha (0.16f));
            g.drawLine (plot.getX(), y, plot.getRight(), y, 1.f);
            g.setColour (mutedCream());
            g.drawText (juce::String ((int) ms), juce::Rectangle<float> (win.getX() + 2.f, y - 6.f, 24.f, 12.f),
                        juce::Justification::centredRight, false);
        }
        // LO and HI guides, dotted
        for (float ms : { lo, hi })
        {
            const float y = yFor (ms);
            g.setColour (cream().withAlpha (0.55f));
            for (float x = plot.getX(); x < plot.getRight(); x += 6.f)
                g.drawLine (x, y, std::min (x + 2.5f, plot.getRight()), y, 1.f);
        }

        // gather the snaps that fall inside the window
        struct Ev { double sec; float ms; };
        std::array<Ev, sd::kEventRing> ev;
        int count = 0;
        const double now = engine.nowSec.load();
        const double t0 = now - span;
        const float nowMs = engine.delayNowMs.load();
        float startMs = nowMs;
        bool haveStart = false;
        {
            const long long total = engine.evCount.load();
            const int wp = engine.evPos.load (std::memory_order_acquire);
            const int n = (int) std::min<long long> (total, sd::kEventRing);
            for (int k = 0; k < n; ++k)
            {
                const int idx = (wp - n + k + sd::kEventRing) % sd::kEventRing;
                const double t = engine.evSec[(size_t) idx].load();
                const float ms = engine.evMs[(size_t) idx].load();
                if (t < t0) { startMs = ms; haveStart = true; continue; }          // the value in force when the window opens
                if (t > now) continue;
                ev[(size_t) count++] = { t, ms };
            }
        }
        if (! haveStart && count > 0) startMs = ev[0].ms;

        auto xFor = [&] (double t) { return plot.getX() + (float) ((t - t0) / span) * plot.getWidth(); };
        juce::Path path;
        float cur = startMs;
        path.startNewSubPath (plot.getX(), yFor (cur));
        for (int i = 0; i < count; ++i)
        {
            const float x = xFor (ev[(size_t) i].sec);
            path.lineTo (x, yFor (cur));          // hold the old time until the snap ...
            cur = ev[(size_t) i].ms;
            path.lineTo (x, yFor (cur));          // ... then jump
        }
        path.lineTo (plot.getRight(), yFor (cur));

        g.setColour (amberLed().withAlpha (0.22f));
        g.strokePath (path, juce::PathStrokeType (5.f, juce::PathStrokeType::mitered, juce::PathStrokeType::butt));
        g.setColour (amberLed());
        g.strokePath (path, juce::PathStrokeType (1.8f, juce::PathStrokeType::mitered, juce::PathStrokeType::butt));

        // the lamp: the delay time right now
        const float cx = plot.getRight(), cy = yFor (nowMs);
        g.setColour (amberLed().withAlpha (0.30f)); g.fillEllipse (cx - 8.f, cy - 8.f, 16.f, 16.f);
        g.setColour (amberLed());                   g.fillEllipse (cx - 5.f, cy - 5.f, 10.f, 10.f);
        g.setColour (juce::Colours::white.withAlpha (0.55f)); g.fillEllipse (cx - 2.8f, cy - 3.6f, 3.6f, 2.6f);
        g.setColour (juce::Colours::black.withAlpha (0.7f));  g.drawEllipse (cx - 5.f, cy - 5.f, 10.f, 10.f, 1.f);

        g.setFont (boldFont (9.5f));
        g.setColour (cream());
        const juce::String label = solo == 1 ? "SOLO LO: HELD AT " + juce::String (lo, 1) + " MS"
                                 : solo == 2 ? "SOLO HI: HELD AT " + juce::String (hi, 1) + " MS"
                                             : juce::String (random ? "RANDOM" : "ALTERNATE") + "   " + juce::String (rate * 2.f, 2) + " SNAPS / S";
        g.setColour (solo != 0 ? Colour (0xffffe27a) : cream());
        g.drawText (label,
                    juce::Rectangle<float> (plot.getX(), win.getY() + 1.f, plot.getWidth() - 10.f, 12.f), juce::Justification::centredRight, false);
        g.restoreState();
    }

private:
    sd::Engine& engine;
    float lo = 50.f, hi = 150.f, rate = 1.f;
    bool random = false;
    int solo = 0;
};

// ---------------------------------------------------------------------------------------------
inline juce::String panText (float v)
{
    if (std::abs (v) < 0.005f) return "C";
    return juce::String (v < 0.f ? "L " : "R ") + juce::String (juce::roundToInt (std::abs (v) * 100.f)) + " %";
}

// Where the clean signal and the delayed signal sit between the speakers: one track each, a lamp on each.
// With a mono output there is nothing to pan, so the lamps go dark and say so.
class PanField : public juce::Component
{
public:
    void setValues (float dry, float delay, bool stereoOut)
    {
        if (std::abs (dry - panDry) < 0.001f && std::abs (delay - panDelay) < 0.001f && stereoOut == stereo) return;
        panDry = dry; panDelay = delay; stereo = stereoOut;
        repaint();
    }

    void paint (Graphics& g) override
    {
        const auto win = getLocalBounds().toFloat().reduced (1.5f);
        vintage::drawWindow (g, win);
        const float x0 = win.getX() + 22.f, x1 = win.getRight() - 22.f, w = x1 - x0;

        auto row = [&] (const juce::String& name, float pan, float yLabel, float yTrack, Colour lit)
        {
            const Colour c = stereo ? lit : greyLed();
            g.setFont (boldFont (9.5f));
            g.setColour (cream());
            g.drawText (name, juce::Rectangle<float> (x0, yLabel, 100.f, 13.f), juce::Justification::centredLeft, false);
            g.setColour (c);
            g.drawText (panText (pan), juce::Rectangle<float> (x1 - 100.f, yLabel, 100.f, 13.f), juce::Justification::centredRight, false);

            g.setColour (cream().withAlpha (0.25f));
            g.drawLine (x0, yTrack, x1, yTrack, 2.f);
            for (float t : { 0.f, 0.5f, 1.f })
                g.drawLine (x0 + w * t, yTrack - 5.f, x0 + w * t, yTrack + 5.f, 1.f);

            const float cx = x0 + w * (sd::clampf (pan, -1.f, 1.f) + 1.f) * 0.5f;
            g.setColour (c.withAlpha (0.30f)); g.fillEllipse (cx - 9.f, yTrack - 9.f, 18.f, 18.f);
            g.setColour (c);                   g.fillEllipse (cx - 6.f, yTrack - 6.f, 12.f, 12.f);
            g.setColour (juce::Colours::white.withAlpha (0.55f)); g.fillEllipse (cx - 3.2f, yTrack - 4.2f, 4.2f, 3.f);
            g.setColour (juce::Colours::black.withAlpha (0.7f));  g.drawEllipse (cx - 6.f, yTrack - 6.f, 12.f, 12.f, 1.f);
        };
        row ("DRY", panDry, win.getY() + 4.f, win.getY() + 28.f, Colour (0xfff4f0e0));
        row ("DELAY", panDelay, win.getY() + 42.f, win.getY() + 66.f, amberLed());

        g.setFont (boldFont (9.f));
        g.setColour (mutedCream());
        g.drawText ("L", juce::Rectangle<float> (x0 - 8.f, win.getBottom() - 15.f, 16.f, 12.f), juce::Justification::centred, false);
        g.drawText ("C", juce::Rectangle<float> (x0 + w * 0.5f - 8.f, win.getBottom() - 15.f, 16.f, 12.f), juce::Justification::centred, false);
        g.drawText ("R", juce::Rectangle<float> (x1 - 8.f, win.getBottom() - 15.f, 16.f, 12.f), juce::Justification::centred, false);

        if (! stereo)
        {
            g.setColour (Colour (0xff060402).withAlpha (0.55f));
            g.fillRect (win.reduced (1.f));
            g.setColour (cream());
            g.setFont (boldFont (10.5f));
            g.drawText ("MONO OUTPUT: PAN OFF", win.toNearestInt(), juce::Justification::centred, false);
        }
    }

private:
    float panDry = 0.f, panDelay = 0.f;
    bool stereo = true;
};

// ---------------------------------------------------------------------------------------------
// Vertical peak meter as an LED ladder, -60 .. 0 dB (the segments above -12 dB are red)
class LevelMeter : public juce::Component
{
public:
    void setLevel (float lin)
    {
        const float d = lin > 1e-6f ? 20.f * std::log10 (lin) : -90.f;
        const int oldSeg = segmentFor (db), newSeg = segmentFor (d);
        db = d;
        if (oldSeg != newSeg) repaint();
    }
    float getDb() const { return db; }
    void paint (Graphics& g) override
    {
        vintage::drawLedBar (g, getLocalBounds().toFloat().reduced (1.f), juce::jlimit (-60.f, 0.f, db), -100.f);
    }
private:
    static int segmentFor (float d) { return (int) std::floor ((juce::jlimit (-60.f, 0.f, d) + 60.f) / 2.f); }
    float db = -90.f;
};
} // namespace sdui
