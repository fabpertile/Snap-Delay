#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

// Procedural artwork shared with the AUTO AIUTO editor (same look: Pultec-style panel, bakelite knobs): a hammertone relic-paint panel,
// fluted bakelite knobs, LED bar meters and fader caps. Everything is drawn with
// juce::Graphics or written into a juce::Image, so there are no image assets.
#ifndef HT_CELL
#define HT_CELL 36.0f
#define HT_K 6.0f
#define HT_AMP 8.0f
#define HT_FINE 0.0f
#define HT_RELIEF 0.30f
#define HT_POW 22.0f
#define HT_SPEC 0.30f
#endif

namespace vintage
{
constexpr float kPi = 3.14159265358979f;

// ---------------------------------------------------------------- noise helpers

inline uint32_t hash32(uint32_t x)
{
    x ^= x >> 16; x *= 0x7feb352dU;
    x ^= x >> 15; x *= 0x846ca68bU;
    x ^= x >> 16;
    return x;
}

inline float hash01(int x, int y, uint32_t seed)
{
    const uint32_t h = hash32((uint32_t) x * 0x9E3779B1u
                              + hash32((uint32_t) y * 0x85EBCA6Bu + seed * 0xC2B2AE35u + 0x165667B1u));
    return (float) (h & 0xFFFFFFu) / 16777216.0f;
}

inline float clamp01(float x) { return std::min(std::max(x, 0.0f), 1.0f); }

inline float smoothstep(float a, float b, float x)
{
    const float t = clamp01((x - a) / (b - a));
    return t * t * (3.0f - 2.0f * t);
}

// Smooth value noise on a coarse lattice, sampled with bilinear interpolation.
struct Lattice
{
    Lattice(int width, int height, float cellPixels, uint32_t seed) : cell(cellPixels)
    {
        gw = (int) std::ceil((float) width / cell) + 2;
        gh = (int) std::ceil((float) height / cell) + 2;
        v.resize((size_t) (gw * gh));
        for (int j = 0; j < gh; ++j)
            for (int i = 0; i < gw; ++i)
                v[(size_t) (j * gw + i)] = hash01(i, j, seed);
    }

    float at(float x, float y) const
    {
        const float gx = x / cell, gy = y / cell;
        const int ix = (int) gx, iy = (int) gy;
        const float fx = smoothstep(0.0f, 1.0f, gx - (float) ix);
        const float fy = smoothstep(0.0f, 1.0f, gy - (float) iy);
        const float a = v[(size_t) (iy * gw + ix)],       b = v[(size_t) (iy * gw + ix + 1)];
        const float c = v[(size_t) ((iy + 1) * gw + ix)], d = v[(size_t) ((iy + 1) * gw + ix + 1)];
        return a + (b - a) * fx + (c - a) * fy + (a - b - c + d) * fx * fy;
    }

    float cell;
    int gw = 0, gh = 0;
    std::vector<float> v;
};

// Jittered feature points, one per cell. Looking up the nearest and second
// nearest point gives the faceted "hammer strike" structure of hammertone paint.
struct WorleyLayer
{
    WorleyLayer(int width, int height, float cellPixels, uint32_t seed) : cs(cellPixels)
    {
        gw = (int) std::ceil((float) width / cs) + 3;
        gh = (int) std::ceil((float) height / cs) + 3;
        fx.resize((size_t) (gw * gh));
        fy.resize(fx.size());
        fid.resize(fx.size());
        for (int j = 0; j < gh; ++j)
            for (int i = 0; i < gw; ++i)
            {
                const int cx = i - 1, cy = j - 1;
                const auto k = (size_t) (j * gw + i);
                fx[k] = ((float) cx + 0.15f + 0.7f * hash01(cx, cy, seed)) * cs;
                fy[k] = ((float) cy + 0.15f + 0.7f * hash01(cx, cy, seed + 101u)) * cs;
                fid[k] = hash01(cx, cy, seed + 202u);
            }
    }

    // f1 / f2: distance to the nearest / second nearest point, in cell units.
    void eval(float x, float y, float& f1, float& f2, float& id) const
    {
        const int ix = (int) (x / cs), iy = (int) (y / cs);
        float d1 = 1.0e30f, d2 = 1.0e30f, nearestId = 0.0f;
        for (int dj = 0; dj <= 2; ++dj)
            for (int di = 0; di <= 2; ++di)
            {
                const auto k = (size_t) ((iy + dj) * gw + (ix + di));
                const float dx = fx[k] - x, dy = fy[k] - y;
                const float d = dx * dx + dy * dy;
                if (d < d1) { d2 = d1; d1 = d; nearestId = fid[k]; }
                else if (d < d2) d2 = d;
            }
        f1 = std::sqrt(d1) / cs;
        f2 = std::sqrt(d2) / cs;
        id = nearestId;
    }

    float cs;
    int gw = 0, gh = 0;
    std::vector<float> fx, fy, fid;
};

// ------------------------------------------------------------------ panel

// Pultec-style front panel: satin grey-green enamel on a dark chassis, soft vertical
// sheen, a bevelled edge and a fine grain. logicalW/H are the editor size.
inline juce::Image makeHammertonePanel(int logicalW, int logicalH, float scale)   // name kept for callers
{
    const int W = juce::jmax(1, juce::roundToInt((float) logicalW * scale));
    const int H = juce::jmax(1, juce::roundToInt((float) logicalH * scale));
    const float invS = 1.0f / scale;
    juce::Image img(juce::Image::ARGB, W, H, false);
    Lattice slow(W, H, 90.0f * scale, 71u), mid(W, H, 18.0f * scale, 73u);
    Lattice wearFine(W, H, 4.0f * scale, 41u), wearMed(W, H, 20.0f * scale, 43u), wearZone(W, H, 140.0f * scale, 47u);
    Lattice steelField(W, H, 3.0f * scale, 59u), streakField(W, H, 9.0f * scale, 79u);
    WorleyLayer chips(W, H, 30.0f * scale, 61u);

    constexpr float inset = 7.0f, cornerRadius = 12.0f, bevel = 3.0f;
    juce::Image::BitmapData bits(img, juce::Image::BitmapData::writeOnly);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x)
        {
            const float px = (float) x + 0.5f, py = (float) y + 0.5f;
            const float lx = px * invS, ly = py * invS;
            const float qx = std::abs(lx - (float) logicalW * 0.5f) - ((float) logicalW * 0.5f - inset - cornerRadius);
            const float qy = std::abs(ly - (float) logicalH * 0.5f) - ((float) logicalH * 0.5f - inset - cornerRadius);
            const float sd = std::sqrt(std::max(qx, 0.0f) * std::max(qx, 0.0f) + std::max(qy, 0.0f) * std::max(qy, 0.0f))
                             + std::min(std::max(qx, qy), 0.0f) - cornerRadius;
            const float paintMix = clamp01(0.5f - sd * scale);
            const float grain = hash01(x, y, 7u) - 0.5f;
            if (paintMix <= 0.0f)
            {
                const float c = 24.0f + grain * 6.0f;
                bits.setPixelColour(x, y, juce::Colour::fromRGB((juce::uint8) c, (juce::uint8) (c + 1.0f), (juce::uint8) c));
                continue;
            }

            const float vy = ly / (float) logicalH, vx = lx / (float) logicalW;
            float shade = 1.0f + 0.14f * (0.5f - vy) - 0.10f * std::pow(std::abs(vx - 0.5f) * 2.0f, 2.0f);
            shade *= 1.0f + 0.025f * (slow.at(px, py) - 0.5f) + 0.015f * (mid.at(px, py) - 0.5f);
            float r = 88.0f * shade, g = 104.0f * shade, b = 96.0f * shade;
            r += grain * 5.0f; g += grain * 5.0f; b += grain * 5.0f;

            // Bevel: light on the upper-left lip, dark on the lower-right.
            const float lip = clamp01(1.0f + sd / bevel);
            // Which edge we are near, blended smoothly so no seam shows at the panel centre lines.
            const float wxE = std::abs(lx - (float) logicalW * 0.5f) / ((float) logicalW * 0.5f);
            const float wyE = std::abs(ly - (float) logicalH * 0.5f) / ((float) logicalH * 0.5f);
            const float sx = (lx < (float) logicalW * 0.5f ? 1.0f : -1.0f) * smoothstep(0.7f, 0.98f, wxE);
            const float sy = (ly < (float) logicalH * 0.5f ? 1.0f : -1.0f) * smoothstep(0.7f, 0.98f, wyE);
            const float dirLight = 0.5f * (sx + sy);
            const float edge = lip * lip * dirLight;
            r += edge * 38.0f; g += edge * 38.0f; b += edge * 36.0f;

            // --- Age: chalky fade, yellowed patina, grime, then chipped paint over bare steel.
            const float fade = smoothstep(0.45f, 0.85f, wearZone.at(px, py)) * 0.07f;
            r += fade * 70.0f; g += fade * 68.0f; b += fade * 56.0f;
            const float yellow = 0.025f * smoothstep(0.3f, 0.9f, slow.at(px, py));
            r *= 1.0f + yellow; b *= 1.0f - yellow * 1.5f;

            const float streak = streakField.at(px, py * 0.07f);   // long vertical drips and grime
            const float edgeProx = clamp01(1.0f + sd / 11.0f);
            const float grime = 1.0f - 0.30f * edgeProx * edgeProx - 0.16f * std::pow(vy, 2.0f)
                                - 0.025f * smoothstep(0.55f, 0.95f, streak) * (0.4f + 0.6f * vy);
            r *= grime; g *= grime; b *= grime;

            const float v = edgeProx * 0.80f + (wearFine.at(px, py) - 0.5f) * 0.60f
                            + (wearMed.at(px, py) - 0.5f) * 0.75f + (wearZone.at(px, py) - 0.5f) * 0.30f - 0.12f;
            float metal = smoothstep(0.66f, 0.72f, v);
            const float ring = smoothstep(0.56f, 0.66f, v) * (1.0f - metal);   // paint lifting at a chip
            float cf1, cf2, cid;
            chips.eval(px, py, cf1, cf2, cid);
            if (cid > 0.80f - 0.20f * edgeProx)
            {
                const float rad = (0.035f + 0.07f * (cid - 0.5f)) * (0.6f + 0.8f * wearFine.at(px, py));
                metal = std::max(metal, smoothstep(rad, rad * 0.7f, cf1));
            }
            r *= 1.0f - 0.30f * ring; g *= 1.0f - 0.30f * ring; b *= 1.0f - 0.30f * ring;
            if (metal > 0.0f)
            {
                const float rust = 0.0f;   // bare steel only, no rust
                const float sv = 0.78f + 0.30f * steelField.at(px, py);
                const float mr = (126.0f * sv) * (1.0f - rust) + 118.0f * rust;
                const float mg = (124.0f * sv) * (1.0f - rust) + 68.0f * rust;
                const float mb = (116.0f * sv) * (1.0f - rust) + 40.0f * rust;
                r = r * (1.0f - metal) + mr * metal;
                g = g * (1.0f - metal) + mg * metal;
                b = b * (1.0f - metal) + mb * metal;
            }

            r = r * paintMix + 24.0f * (1.0f - paintMix);
            g = g * paintMix + 25.0f * (1.0f - paintMix);
            b = b * paintMix + 24.0f * (1.0f - paintMix);
            bits.setPixelColour(x, y, juce::Colour::fromRGB((juce::uint8) juce::jlimit(0.0f, 255.0f, r),
                                                            (juce::uint8) juce::jlimit(0.0f, 255.0f, g),
                                                            (juce::uint8) juce::jlimit(0.0f, 255.0f, b)));
        }

    // Hairline scratchesand scuffs, in logical coordinates.
    juce::Graphics g(img);
    g.addTransform(juce::AffineTransform::scale(scale));
    juce::Random rng(0x5EED1234);
    for (int i = 0; i < 340; ++i)
    {
        const float x = 18.0f + rng.nextFloat() * ((float) logicalW - 36.0f);
        const float y = 18.0f + rng.nextFloat() * ((float) logicalH - 36.0f);
        const bool horiz = rng.nextFloat() < 0.65f;
        const float angle = horiz ? (rng.nextFloat() - 0.5f) * 0.5f : kPi * 0.5f + (rng.nextFloat() - 0.5f) * 0.7f;
        const float len = 8.0f + std::pow(rng.nextFloat(), 2.0f) * 120.0f;
        const juce::Point<float> p0(x, y), p1(x + std::cos(angle) * len, y + std::sin(angle) * len);
        g.setColour(juce::Colour(0xff10120f).withAlpha(0.20f));
        g.drawLine(p0.x + 0.7f, p0.y + 0.8f, p1.x + 0.7f, p1.y + 0.8f, 0.5f);
        g.setColour(juce::Colour(0xffd8d8c8).withAlpha(0.10f + 0.26f * rng.nextFloat()));
        g.drawLine(p0.x, p0.y, p1.x, p1.y, 0.6f);
    }
    for (int i = 0; i < 26; ++i)   // small dents / scuffs
    {
        const float x = 20.0f + rng.nextFloat() * ((float) logicalW - 40.0f);
        const float y = 20.0f + rng.nextFloat() * ((float) logicalH - 40.0f);
        const float rr = 0.8f + rng.nextFloat() * 1.8f;
        g.setColour(juce::Colour(0xff0e100c).withAlpha(0.25f));
        g.fillEllipse(x - rr, y - rr + 0.5f, rr * 2.0f, rr * 2.0f);
        g.setColour(juce::Colour(0xffc9cabb).withAlpha(0.30f));
        g.fillEllipse(x - rr, y - rr, rr * 2.0f, rr * 2.0f);
    }
    return img;
}

// ------------------------------------------------------------------- hardware

// Chrome Phillips screw head with a soft shadow halo.
inline void drawScrew(juce::Graphics& g, juce::Point<float> c, float radius, float slotAngle)
{
    juce::ColourGradient halo(juce::Colours::black.withAlpha(0.20f), c.x, c.y,
                              juce::Colours::black.withAlpha(0.0f), c.x + radius * 2.0f, c.y, true);
    g.setGradientFill(halo);
    g.fillEllipse(juce::Rectangle<float>(radius * 4.0f, radius * 4.0f).withCentre(c));

    g.setColour(juce::Colours::black.withAlpha(0.55f));
    g.fillEllipse(juce::Rectangle<float>(radius * 2.5f, radius * 2.5f).withCentre(c));
    juce::ColourGradient head(juce::Colour(0xffe6e8e8), c.x - radius * 0.5f, c.y - radius * 0.6f,
                              juce::Colour(0xff55595c), c.x + radius * 0.8f, c.y + radius * 0.9f, true);
    g.setGradientFill(head);
    g.fillEllipse(juce::Rectangle<float>(radius * 2.0f, radius * 2.0f).withCentre(c));
    g.setColour(juce::Colour(0xff2d2312));
    g.drawEllipse(juce::Rectangle<float>(radius * 2.0f, radius * 2.0f).withCentre(c), 1.0f);

    // Phillips recess: two crossed slots with a bevelled centre.
    for (int k = 0; k < 2; ++k)
    {
        const float ang = slotAngle + (float) k * kPi * 0.5f;
        const float dx = std::cos(ang) * radius * 0.66f, dy = std::sin(ang) * radius * 0.66f;
        g.setColour(juce::Colour(0xff15171a));
        g.drawLine(c.x - dx, c.y - dy, c.x + dx, c.y + dy, std::max(1.8f, radius * 0.24f));
    }
    g.setColour(juce::Colour(0xff15171a));
    g.fillEllipse(juce::Rectangle<float>(radius * 0.52f, radius * 0.52f).withCentre(c));
    g.setColour(juce::Colours::white.withAlpha(0.30f));
    g.drawEllipse(juce::Rectangle<float>(radius * 1.5f, radius * 1.5f).withCentre(c.translated(0.5f, 0.7f)), 0.7f);
}

// Grooved, silk-screened recess with a printed border.
inline void drawRecessedBay(juce::Graphics& g, juce::Rectangle<float> bay)
{
    g.setColour(juce::Colours::black.withAlpha(0.10f));
    g.fillRoundedRectangle(bay, 8.0f);
    juce::ColourGradient inner(juce::Colours::black.withAlpha(0.30f), bay.getX(), bay.getY(),
                               juce::Colours::black.withAlpha(0.0f), bay.getX(), bay.getY() + 20.0f, false);
    g.setGradientFill(inner);
    g.fillRoundedRectangle(bay, 8.0f);

    g.setColour(juce::Colours::black.withAlpha(0.60f));
    g.drawRoundedRectangle(bay.translated(-0.6f, -0.6f), 8.0f, 1.4f);
    g.setColour(juce::Colour(0xfff0ecdc).withAlpha(0.30f));
    g.drawRoundedRectangle(bay.translated(0.9f, 0.9f), 8.0f, 1.0f);
    g.setColour(juce::Colour(0xfff0ecdc).withAlpha(0.45f));
    g.drawRoundedRectangle(bay.reduced(7.0f), 5.0f, 0.9f);
}

// Back-lit push button: brass bezel, smoked lens, lamp glowing behind it. Off shows a
// dim pilot glow; lit (or pressed) blooms into the surrounding paint.
inline void drawPlate(juce::Graphics& g, juce::Rectangle<float> r, bool lit, bool hovered, bool down,
                      juce::Colour lamp = juce::Colour(0xffffa83a))
{
    using juce::Colour;
    const bool on = lit || down;

    if (on)   // light spill onto the panel
    {
        for (int i = 3; i >= 1; --i)
        {
            g.setColour(lamp.withAlpha(0.06f * (float) (4 - i)));
            g.fillRoundedRectangle(r.expanded(2.5f * (float) i), 6.0f + 2.5f * (float) i);
        }
    }

    // Bezel
    g.setColour(juce::Colours::black.withAlpha(0.6f));
    g.fillRoundedRectangle(r.translated(0.8f, 1.8f), 5.0f);
    g.setGradientFill(juce::ColourGradient(Colour(0xffd8dadb), r.getX(), r.getY(),
                                           Colour(0xff4a4d50), r.getX(), r.getBottom(), false));
    g.fillRoundedRectangle(r, 5.0f);

    // Lens
    const auto lens = r.reduced(3.0f);
    g.setColour(Colour(0xff090806));
    g.fillRoundedRectangle(lens, 3.5f);
    const float level = on ? 1.0f : (hovered ? 0.20f : 0.12f);
    juce::ColourGradient glow(lamp.interpolatedWith(Colour(0xffffffff), on ? 0.12f : 0.0f).withAlpha(0.95f * level),
                              lens.getCentreX(), lens.getCentreY(),
                              lamp.darker(0.8f).withAlpha(on ? 0.75f : 0.10f),
                              lens.getX(), lens.getY(), true);
    g.setGradientFill(glow);
    g.fillRoundedRectangle(lens, 3.5f);

    // Glass highlight and inner shadow
    g.setGradientFill(juce::ColourGradient(juce::Colours::white.withAlpha(on ? 0.22f : 0.14f), lens.getX(), lens.getY(),
                                           juce::Colours::white.withAlpha(0.0f), lens.getX(), lens.getCentreY(), false));
    { auto top = lens; g.fillRoundedRectangle(top.removeFromTop(lens.getHeight() * 0.5f).reduced(1.0f, 0.5f), 3.0f); }
    g.setColour(juce::Colours::black.withAlpha(0.65f));
    g.drawRoundedRectangle(r.reduced(3.0f), 3.5f, 1.2f);
    g.setColour(Colour(0xff1b150c));
    g.drawRoundedRectangle(r, 5.0f, 1.0f);
}

// Legend printed on the lens, lit by the lamp behind it.
inline void drawLegend(juce::Graphics& g, juce::Rectangle<int> r, const juce::String& text, bool on, juce::Colour lamp)
{
    g.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
    if (on)
    {
        g.setColour(lamp.darker(1.4f));   // dark ink on a bright lens
        g.drawText(text, r, juce::Justification::centred);
    }
    else
    {
        g.setColour(lamp.withAlpha(0.18f));
        g.drawText(text, r.translated(0, 1), juce::Justification::centred);
        g.setColour(lamp.interpolatedWith(juce::Colour(0xfff3e6c0), 0.35f).withAlpha(0.62f));
        g.drawText(text, r, juce::Justification::centred);
    }
}

// ----------------------------------------------------------------------- knob

// ------------------------------------------------------------- engraving

// Sunken, paint-filled lettering: a shadow on the upper-left lip of the cut, a catch-light
// on the lower-right lip, then the fill.
inline void drawEngraved(juce::Graphics& g, const juce::String& text, juce::Rectangle<float> area,
                         juce::Justification just, juce::Colour fill, const juce::Font& font)
{
    g.setFont(font);
    g.setColour(juce::Colours::white.withAlpha(0.30f));
    g.drawText(text, area.translated(0.7f, 0.9f), just, false);
    g.setColour(juce::Colours::black.withAlpha(0.62f));
    g.drawText(text, area.translated(-0.5f, -0.6f), just, false);
    g.setColour(fill);
    g.drawText(text, area, just, false);
}

// Recessed display window with a chrome lip.
inline void drawWindow(juce::Graphics& g, juce::Rectangle<float> r)
{
    g.setColour(juce::Colours::black.withAlpha(0.45f));
    g.fillRoundedRectangle(r.translated(0.6f, 1.2f).expanded(0.8f), 4.0f);
    g.setGradientFill(juce::ColourGradient(juce::Colour(0xff050605), r.getX(), r.getY(),
                                           juce::Colour(0xff1d201c), r.getX(), r.getBottom(), false));
    g.fillRoundedRectangle(r, 3.5f);
    g.setColour(juce::Colour(0xffc9ccca).withAlpha(0.75f));
    g.drawRoundedRectangle(r.expanded(0.6f), 4.0f, 1.2f);
    g.setColour(juce::Colours::black.withAlpha(0.7f));
    g.drawRoundedRectangle(r.reduced(0.6f), 3.2f, 1.0f);
}

// ----------------------------------------------------------------------- knob

// Pultec EQP-1A style: black bakelite knob with a knurled flange, a glossy raised top and
// a white pointer line; the panel carries engraved 0-10 numerals and tick marks around it.
// Angles follow JUCE's rotary convention: radians clockwise from 12 o'clock.
enum class KnobScale { numerals, pan };

inline void drawKnob(juce::Graphics& g, juce::Rectangle<float> area, float sliderPos,
                     float startAngle, float endAngle, uint32_t, KnobScale scale = KnobScale::numerals)
{
    using juce::Colour;
    using juce::Point;
    const auto c = area.getCentre();
    const float outer = std::min(area.getWidth(), area.getHeight()) * 0.5f - 1.0f;
    const float R = outer * 0.54f;
    auto onCircle = [&](float a, float r) { return Point<float>(c.x + std::sin(a) * r, c.y - std::cos(a) * r); };
    const Colour ink(0xfff0ecdc);

    // Engraved scale: ticks and 0-10 numerals.
    for (int i = 0; i <= 20; ++i)
    {
        const float a = startAngle + (endAngle - startAngle) * (float) i / 20.0f;
        const bool major = (i % 2 == 0);
        const bool centreTick = (scale == KnobScale::pan && i == 10);
        const auto p0 = onCircle(a, R * 1.16f), p1 = onCircle(a, R * (centreTick ? 1.40f : (major ? 1.32f : 1.26f)));
        g.setColour(juce::Colours::black.withAlpha(0.45f));
        g.drawLine(p0.x - 0.5f, p0.y - 0.6f, p1.x - 0.5f, p1.y - 0.6f, major ? 1.5f : 1.0f);
        g.setColour(juce::Colours::white.withAlpha(0.28f));
        g.drawLine(p0.x + 0.6f, p0.y + 0.8f, p1.x + 0.6f, p1.y + 0.8f, major ? 1.5f : 1.0f);
        g.setColour(ink.withAlpha(0.9f));
        g.drawLine(p0.x, p0.y, p1.x, p1.y, major ? 1.3f : 0.8f);
    }
    for (int n = 0; n <= 10; ++n)
    {
        if (scale == KnobScale::pan && n % 5 != 0) continue;            // pan: just L, C and R
        const float a = startAngle + (endAngle - startAngle) * (float) n / 10.0f;
        const auto p = onCircle(a, R * 1.56f);
        const juce::String legend = scale == KnobScale::pan ? juce::String(n == 0 ? "L" : (n == 5 ? "C" : "R")) : juce::String(n);
        drawEngraved(g, legend, juce::Rectangle<float>(16.0f, 11.0f).withCentre(p),
                     juce::Justification::centred, ink.withAlpha(0.92f), juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
    }

    // Drop shadow.
    for (int i = 0; i < 6; ++i)
    {
        const float s = (float) i;
        g.setColour(juce::Colours::black.withAlpha(0.08f));
        g.fillEllipse(juce::Rectangle<float>(2.0f * (R + s * 0.9f), 2.0f * (R + s * 0.9f))
                          .withCentre(c.translated(2.2f + s * 0.35f, 3.2f + s * 0.5f)));
    }

    // Flange (wide, low) with a knurled edge.
    const auto flangeBox = juce::Rectangle<float>(R * 2.0f, R * 2.0f).withCentre(c);
    g.setGradientFill(juce::ColourGradient(Colour(0xff373838), c.x - R * 0.7f, c.y - R * 0.8f,
                                           Colour(0xff060606), c.x + R * 0.8f, c.y + R * 0.9f, false));
    g.fillEllipse(flangeBox);
    for (int i = 0; i < 72; ++i)
    {
        const float a = (float) i * 2.0f * kPi / 72.0f;
        const auto p0 = onCircle(a, R * 0.93f), p1 = onCircle(a, R * 0.995f);
        const float facing = std::cos(a + 0.75f * kPi);
        g.setColour((facing > 0.0f ? juce::Colours::white : juce::Colours::black).withAlpha(0.10f + 0.22f * std::abs(facing)));
        g.drawLine(p0.x, p0.y, p1.x, p1.y, 0.9f);
    }
    g.setColour(juce::Colours::black);
    g.drawEllipse(flangeBox, 1.2f);
    g.setColour(juce::Colours::white.withAlpha(0.20f));
    g.drawEllipse(flangeBox.reduced(1.0f), 0.8f);

    // Raised glossy top.
    const float topR = R * 0.78f;
    const auto topBox = juce::Rectangle<float>(topR * 2.0f, topR * 2.0f).withCentre(c);
    g.setGradientFill(juce::ColourGradient(Colour(0xff515252), c.x - topR * 0.7f, c.y - topR * 0.8f,
                                           Colour(0xff090909), c.x + topR * 0.8f, c.y + topR * 0.9f, false));
    g.fillEllipse(topBox);
    g.setColour(juce::Colours::black.withAlpha(0.7f));
    g.drawEllipse(topBox, 1.2f);
    juce::Path sheen;
    sheen.addCentredArc(c.x, c.y, topR * 0.82f, topR * 0.82f, 0.0f, -0.72f * kPi, -0.14f * kPi, true);
    g.setColour(juce::Colours::white.withAlpha(0.30f));
    g.strokePath(sheen, juce::PathStrokeType(2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // Age: a few scuffs and a dulled patch where thumbs wear the gloss.
    {
        juce::Random scuff((juce::int64) 0x4B0B + (juce::int64) (c.x * 7.0f) + (juce::int64) (c.y * 13.0f));
        for (int i = 0; i < 8; ++i)
        {
            const auto p = onCircle(scuff.nextFloat() * 2.0f * kPi, topR * (0.2f + 0.8f * scuff.nextFloat()));
            g.setColour(Colour(0xffa9aa9c).withAlpha(0.12f + 0.20f * scuff.nextFloat()));
            g.fillEllipse(juce::Rectangle<float>(0.9f + scuff.nextFloat() * 1.8f, 0.7f + scuff.nextFloat() * 0.9f).withCentre(p));
        }
        g.setColour(Colour(0xff7b7a6a).withAlpha(0.09f));
        g.fillEllipse(topBox.reduced(topR * 0.30f));
    }

    // White pointer line from the centre out across the flange.
    const float a = startAngle + sliderPos * (endAngle - startAngle);
    const auto p0 = onCircle(a, R * 0.10f), p1 = onCircle(a, R * 0.96f);
    g.setColour(juce::Colours::black.withAlpha(0.45f));
    g.drawLine(p0.x + 0.6f, p0.y + 0.8f, p1.x + 0.6f, p1.y + 0.8f, std::max(2.2f, R * 0.085f));
    g.setColour(ink);
    g.drawLine(p0.x, p0.y, p1.x, p1.y, std::max(2.2f, R * 0.085f));
    g.setColour(Colour(0xff2a2b2b));
    g.fillEllipse(juce::Rectangle<float>(R * 0.20f, R * 0.20f).withCentre(c));
}

// ---------------------------------------------------------------- fader parts

inline void drawFaderSlot(juce::Graphics& g, juce::Rectangle<float> slot)
{
    g.setColour(juce::Colours::black.withAlpha(0.55f));
    g.fillRoundedRectangle(slot.expanded(1.5f).translated(0.6f, 0.9f), 5.0f);
    g.setGradientFill(juce::ColourGradient(juce::Colour(0xff0b0c09), slot.getX(), slot.getY(),
                                           juce::Colour(0xff26281f), slot.getRight(), slot.getY(), false));
    g.fillRoundedRectangle(slot, 4.5f);
    g.setColour(juce::Colour(0xffb9bcbc).withAlpha(0.8f));
    g.drawRoundedRectangle(slot.expanded(1.0f), 5.0f, 1.0f);
}

inline void drawFaderCap(juce::Graphics& g, juce::Rectangle<float> cap)
{
    for (int i = 0; i < 4; ++i)
    {
        g.setColour(juce::Colours::black.withAlpha(0.10f));
        g.fillRoundedRectangle(cap.expanded((float) i * 0.8f).translated(1.0f + (float) i * 0.3f, 2.0f + (float) i * 0.6f), 4.0f);
    }
    g.setGradientFill(juce::ColourGradient(juce::Colour(0xff4d4e4e), cap.getX(), cap.getY(),
                                           juce::Colour(0xff0b0b0b), cap.getX(), cap.getBottom(), false));
    g.fillRoundedRectangle(cap, 4.0f);
    for (int i = 0; i < 4; ++i)   // grip grooves
    {
        const float y = cap.getY() + cap.getHeight() * (0.16f + 0.14f * (float) i) + (i >= 2 ? cap.getHeight() * 0.28f : 0.0f);
        g.setColour(juce::Colours::black.withAlpha(0.7f));
        g.drawLine(cap.getX() + 4.0f, y, cap.getRight() - 4.0f, y, 1.0f);
        g.setColour(juce::Colours::white.withAlpha(0.14f));
        g.drawLine(cap.getX() + 4.0f, y + 1.1f, cap.getRight() - 4.0f, y + 1.1f, 0.8f);
    }
    g.setColour(juce::Colour(0xfff0ecdc));
    g.drawLine(cap.getX() + 2.0f, cap.getCentreY(), cap.getRight() - 2.0f, cap.getCentreY(), 1.8f);
    g.setColour(juce::Colours::white.withAlpha(0.22f));
    g.drawLine(cap.getX() + 1.2f, cap.getY() + 3.0f, cap.getX() + 1.2f, cap.getBottom() - 3.0f, 1.0f);
    g.setColour(juce::Colours::black);
    g.drawRoundedRectangle(cap, 4.0f, 1.0f);
}

// ------------------------------------------------------- horizontal fader parts

inline void drawFaderSlotH(juce::Graphics& g, juce::Rectangle<float> slot)
{
    g.setColour(juce::Colours::black.withAlpha(0.55f));
    g.fillRoundedRectangle(slot.expanded(1.5f).translated(0.6f, 0.9f), 5.0f);
    g.setGradientFill(juce::ColourGradient(juce::Colour(0xff0b0c09), slot.getX(), slot.getY(),
                                           juce::Colour(0xff26281f), slot.getX(), slot.getBottom(), false));
    g.fillRoundedRectangle(slot, 4.5f);
    g.setColour(juce::Colour(0xffb9bcbc).withAlpha(0.8f));
    g.drawRoundedRectangle(slot.expanded(1.0f), 5.0f, 1.0f);
}

inline void drawFaderCapH(juce::Graphics& g, juce::Rectangle<float> cap)
{
    for (int i = 0; i < 4; ++i)
    {
        g.setColour(juce::Colours::black.withAlpha(0.10f));
        g.fillRoundedRectangle(cap.expanded((float) i * 0.8f).translated(1.0f + (float) i * 0.3f, 2.0f + (float) i * 0.6f), 4.0f);
    }
    g.setGradientFill(juce::ColourGradient(juce::Colour(0xff4d4e4e), cap.getX(), cap.getY(),
                                           juce::Colour(0xff0b0b0b), cap.getX(), cap.getBottom(), false));
    g.fillRoundedRectangle(cap, 4.0f);
    for (int i = -1; i <= 1; i += 2)   // grip grooves either side of the pointer
        for (int k = 0; k < 2; ++k)
        {
            const float x = cap.getCentreX() + (float) i * (3.5f + 2.6f * (float) k) * (cap.getWidth() / 22.0f);
            g.setColour(juce::Colours::black.withAlpha(0.7f));
            g.drawLine(x, cap.getY() + 3.0f, x, cap.getBottom() - 3.0f, 1.0f);
            g.setColour(juce::Colours::white.withAlpha(0.14f));
            g.drawLine(x + 1.1f, cap.getY() + 3.0f, x + 1.1f, cap.getBottom() - 3.0f, 0.8f);
        }
    g.setColour(juce::Colour(0xfff0ecdc));
    g.drawLine(cap.getCentreX(), cap.getY() + 2.0f, cap.getCentreX(), cap.getBottom() - 2.0f, 1.8f);
    g.setColour(juce::Colours::white.withAlpha(0.22f));
    g.drawLine(cap.getX() + 3.0f, cap.getY() + 1.2f, cap.getRight() - 3.0f, cap.getY() + 1.2f, 1.0f);
    g.setColour(juce::Colours::black);
    g.drawRoundedRectangle(cap, 4.0f, 1.0f);
}

// Scored grip lines for the corner resizer.
inline void drawCornerGrip(juce::Graphics& g, int w, int h)
{
    for (int i = 0; i < 3; ++i)
    {
        const float o = 4.0f + 4.5f * (float) i;
        g.setColour(juce::Colours::black.withAlpha(0.55f));
        g.drawLine((float) w - o - 0.6f, (float) h - 2.0f - 0.6f, (float) w - 2.0f - 0.6f, (float) h - o - 0.6f, 1.2f);
        g.setColour(juce::Colour(0xfff0ecdc).withAlpha(0.75f));
        g.drawLine((float) w - o, (float) h - 2.0f, (float) w - 2.0f, (float) h - o, 1.1f);
    }
}

// ------------------------------------------------------------------- LED bar

// Vertical segmented meter: green, yellow, red over -60..0 dBFS in 2 dB steps,
// with a falling peak-hold segment.
inline void drawLedBar(juce::Graphics& g, juce::Rectangle<float> r, float levelDb, float peakDb)
{
    using juce::Colour;
    g.setColour(juce::Colours::black.withAlpha(0.55f));
    g.fillRoundedRectangle(r.translated(0.8f, 1.4f), 3.5f);
    g.setColour(Colour(0xff0b0c09));
    g.fillRoundedRectangle(r, 3.5f);
    g.setColour(Colour(0xffb9bcbc).withAlpha(0.7f));
    g.drawRoundedRectangle(r, 3.5f, 1.0f);

    const auto inner = r.reduced(3.5f);
    constexpr int segments = 30;
    const float pitch = inner.getHeight() / (float) segments;
    const float segH = pitch * 0.74f;
    for (int i = 0; i < segments; ++i)
    {
        const float lowDb = -60.0f + 2.0f * (float) i;
        const float y = inner.getBottom() - pitch * (float) (i + 1) + (pitch - segH) * 0.5f;
        const auto seg = juce::Rectangle<float>(inner.getX(), y, inner.getWidth(), segH);

        Colour on, off;
        if (lowDb < -24.0f)      { on = Colour(0xff4fe05a); off = Colour(0xff10250f); }
        else if (lowDb < -12.0f) { on = Colour(0xffffd23a); off = Colour(0xff2b2509); }
        else                     { on = Colour(0xffff4a30); off = Colour(0xff2c0d09); }

        const bool isPeak = peakDb > -60.0f && std::abs((lowDb + 1.0f) - peakDb) <= 1.0f;
        if (levelDb > lowDb || isPeak)
        {
            g.setColour(on.withAlpha(0.22f));
            g.fillRoundedRectangle(seg.expanded(1.6f), 2.0f);
            g.setGradientFill(juce::ColourGradient(on.brighter(0.25f), seg.getX(), seg.getY(),
                                                   on.darker(0.15f), seg.getX(), seg.getBottom(), false));
            g.fillRoundedRectangle(seg, 1.2f);
            g.setColour(juce::Colours::white.withAlpha(0.30f));
            g.drawLine(seg.getX() + 1.0f, seg.getY() + 0.7f, seg.getRight() - 1.0f, seg.getY() + 0.7f, 0.7f);
        }
        else
        {
            g.setColour(off);
            g.fillRoundedRectangle(seg, 1.2f);
        }
    }

    // Glass reflection.
    g.setGradientFill(juce::ColourGradient(juce::Colours::white.withAlpha(0.10f), r.getX(), r.getY(),
                                           juce::Colours::white.withAlpha(0.0f), r.getX() + r.getWidth() * 0.55f, r.getY(), false));
    g.fillRoundedRectangle(r.reduced(1.0f), 3.0f);
}
} // namespace vintage
