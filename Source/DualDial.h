// DualDial.h - a concentric dual pot, like the stacked controls on old studio gear.
// The big bakelite knob (outer ring) sets HIGH, the small knob stacked on top of it sets LOW. Both share the
// same 0 - 300 ms scale printed round the dial. An amber arc on the scale shows the span between the two.
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "Displays.h"

namespace sdui
{
// A slider that draws nothing and only answers the mouse inside (or outside) a circle, so two of them can sit
// on top of each other and be told apart by where you click.
class RingSlider : public juce::Slider
{
public:
    enum class Zone { inner, outer };
    explicit RingSlider (Zone z) : zone (z) {}
    void paint (juce::Graphics&) override {}
    bool hitTest (int x, int y) override
    {
        const float d = std::hypot ((float) x - (float) getWidth() * 0.5f, (float) y - (float) getHeight() * 0.5f);
        return zone == Zone::inner ? d <= innerRadius : (d > innerRadius && d <= outerRadius);
    }
    float innerRadius = 30.f, outerRadius = 100.f;
private:
    Zone zone;
};

class DualDial : public juce::Component
{
public:
    static constexpr int kDial = 200, kHeight = 246;

    DualDial() : outer (RingSlider::Zone::outer), inner (RingSlider::Zone::inner)
    {
        for (auto* s : { &outer, &inner })
        {
            s->setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
            s->setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
            s->onValueChange = [this] { refresh(); };
            addAndMakeVisible (*s);                     // inner is added last, so it is asked about the mouse first
        }
        for (auto* b : { &lowBox, &highBox })
        {
            b->getProperties().set ("window", true);    // drawn as a recessed window by the look and feel
            b->setJustificationType (juce::Justification::centred);
            b->setEditable (true);
            addAndMakeVisible (*b);
        }
        lowBox.setColour (juce::Label::textColourId, amberLed());
        highBox.setColour (juce::Label::textColourId, cream());
        lowBox.onTextChange  = [this] { inner.setValue (lowBox.getText().getDoubleValue(), juce::sendNotificationSync); refresh(); };
        highBox.onTextChange = [this] { outer.setValue (highBox.getText().getDoubleValue(), juce::sendNotificationSync); refresh(); };
    }

    RingSlider outer, inner;    // outer = HIGH, inner = LOW

    void resized() override
    {
        const auto dial = juce::Rectangle<int> (0, 0, kDial, kDial);
        outer.setBounds (dial);
        inner.setBounds (dial);
        const float r = knobRadius() * 0.52f + 2.f;
        outer.innerRadius = inner.innerRadius = r;
        outer.outerRadius = inner.outerRadius = (float) kDial * 0.5f;
        lowBox.setBounds (0, 220, 96, 24);
        highBox.setBounds (104, 220, 96, 24);
        refresh();
    }

    void refresh()
    {
        lowBox.setText (juce::String (inner.getValue(), 1) + " ms", juce::dontSendNotification);
        highBox.setText (juce::String (outer.getValue(), 1) + " ms", juce::dontSendNotification);
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        using juce::Colour;
        using juce::Point;
        const auto area = juce::Rectangle<float> (0.f, 0.f, (float) kDial, (float) kDial);
        const auto c = area.getCentre();
        const auto rp = outer.getRotaryParameters();
        const float start = rp.startAngleRadians, end = rp.endAngleRadians;
        const float posHi = (float) outer.valueToProportionOfLength (outer.getValue());
        const float posLo = (float) inner.valueToProportionOfLength (inner.getValue());
        const float aHi = start + posHi * (end - start), aLo = start + posLo * (end - start);
        const float R = knobRadius();
        auto onCircle = [&] (float a, float r) { return Point<float> (c.x + std::sin (a) * r, c.y - std::cos (a) * r); };

        // the big knob with its engraved scale and pointer (HIGH)
        vintage::drawKnob (g, area, posHi, start, end, 0u, vintage::KnobScale::numerals);

        // span between LOW and HIGH on the scale, with a lamp at each end
        {
            juce::Path arc;
            arc.addCentredArc (c.x, c.y, R * 1.08f, R * 1.08f, 0.f, std::min (aLo, aHi), std::max (aLo, aHi), true);
            g.setColour (amberLed().withAlpha (0.25f));
            g.strokePath (arc, juce::PathStrokeType (6.f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            g.setColour (amberLed().withAlpha (0.85f));
            g.strokePath (arc, juce::PathStrokeType (2.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            for (const auto& lamp : { std::make_pair (aHi, cream()), std::make_pair (aLo, amberLed()) })
            {
                const auto p = onCircle (lamp.first, R * 1.08f);
                g.setColour (lamp.second.withAlpha (0.35f)); g.fillEllipse (p.x - 5.f, p.y - 5.f, 10.f, 10.f);
                g.setColour (lamp.second);                    g.fillEllipse (p.x - 3.f, p.y - 3.f, 6.f, 6.f);
                g.setColour (juce::Colours::black.withAlpha (0.7f)); g.drawEllipse (p.x - 3.f, p.y - 3.f, 6.f, 6.f, 0.8f);
            }
        }

        // the small knob stacked on top (LOW)
        const float r = R * 0.52f;
        for (int i = 0; i < 4; ++i)
        {
            const float s = (float) i;
            g.setColour (juce::Colours::black.withAlpha (0.10f));
            g.fillEllipse (juce::Rectangle<float> (2.f * (r + s * 0.7f), 2.f * (r + s * 0.7f)).withCentre (c.translated (1.6f + s * 0.3f, 2.4f + s * 0.4f)));
        }
        const auto flange = juce::Rectangle<float> (r * 2.f, r * 2.f).withCentre (c);
        g.setGradientFill (juce::ColourGradient (Colour (0xff373838), c.x - r * 0.7f, c.y - r * 0.8f,
                                                 Colour (0xff060606), c.x + r * 0.8f, c.y + r * 0.9f, false));
        g.fillEllipse (flange);
        for (int i = 0; i < 48; ++i)   // knurled edge
        {
            const float a = (float) i * 2.f * vintage::kPi / 48.f;
            const auto p0 = onCircle (a, r * 0.90f), p1 = onCircle (a, r * 0.995f);
            const float facing = std::cos (a + 0.75f * vintage::kPi);
            g.setColour ((facing > 0.f ? juce::Colours::white : juce::Colours::black).withAlpha (0.10f + 0.22f * std::abs (facing)));
            g.drawLine (p0.x, p0.y, p1.x, p1.y, 0.9f);
        }
        g.setColour (juce::Colours::black);
        g.drawEllipse (flange, 1.2f);
        g.setColour (juce::Colours::white.withAlpha (0.20f));
        g.drawEllipse (flange.reduced (1.f), 0.8f);

        const float topR = r * 0.76f;
        const auto top = juce::Rectangle<float> (topR * 2.f, topR * 2.f).withCentre (c);
        g.setGradientFill (juce::ColourGradient (Colour (0xff515252), c.x - topR * 0.7f, c.y - topR * 0.8f,
                                                 Colour (0xff090909), c.x + topR * 0.8f, c.y + topR * 0.9f, false));
        g.fillEllipse (top);
        g.setColour (juce::Colours::black.withAlpha (0.7f));
        g.drawEllipse (top, 1.1f);
        juce::Path sheen;
        sheen.addCentredArc (c.x, c.y, topR * 0.80f, topR * 0.80f, 0.f, -0.72f * vintage::kPi, -0.14f * vintage::kPi, true);
        g.setColour (juce::Colours::white.withAlpha (0.28f));
        g.strokePath (sheen, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        // amber pointer, so LOW is told apart from the cream HIGH pointer
        const auto p0 = onCircle (aLo, r * 0.10f), p1 = onCircle (aLo, r * 0.94f);
        const float lw = std::max (2.2f, r * 0.12f);
        g.setColour (juce::Colours::black.withAlpha (0.45f));
        g.drawLine (p0.x + 0.6f, p0.y + 0.8f, p1.x + 0.6f, p1.y + 0.8f, lw);
        g.setColour (amberLed());
        g.drawLine (p0.x, p0.y, p1.x, p1.y, lw);
        g.setColour (Colour (0xff2a2b2b));
        g.fillEllipse (juce::Rectangle<float> (r * 0.22f, r * 0.22f).withCentre (c));

        // captions over the two readouts
        vintage::drawEngraved (g, "LOW (INNER KNOB)", juce::Rectangle<float> (0.f, 204.f, 100.f, 13.f), juce::Justification::centred,
                               amberLed().withAlpha (0.9f), boldFont (8.5f).withExtraKerningFactor (0.03f));
        vintage::drawEngraved (g, "HIGH (OUTER RING)", juce::Rectangle<float> (100.f, 204.f, 100.f, 13.f), juce::Justification::centred,
                               cream().withAlpha (0.92f), boldFont (8.5f).withExtraKerningFactor (0.03f));
    }

private:
    // same radius the big knob is drawn with (see vintage::drawKnob)
    static float knobRadius() { return ((float) kDial * 0.5f - 1.f) * 0.54f; }

    juce::Label lowBox, highBox;
};
} // namespace sdui
