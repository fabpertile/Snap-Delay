#include "PluginEditor.h"

using juce::String;
using sdui::cream;
using sdui::mutedCream;
using sdui::amberLed;

namespace
{
// layout, in base coordinates
constexpr int kBayTop = 100, kBayH = 470, kBayW = 320, kBayPitch = 330, kBayLeft = 24, kPad = 12, kInner = 296;
constexpr int kRightBayX = kBayLeft + 4 * kBayPitch;                 // 1344
constexpr int kRightBayW = sdskin::kBaseW - 24 - kRightBayX;         // 292
constexpr int kDialW = 140, kDialH = 160, kDialGap = 16;

juce::Colour lampFor (const String& text)
{
    if (text.containsIgnoreCase ("BYPASS")) return juce::Colour (0xffff4a30);   // red
    if (text.containsIgnoreCase ("RANDOM")) return juce::Colour (0xff55e060);   // green
    if (text.containsIgnoreCase ("SOLO"))   return juce::Colour (0xffffe27a);   // pale yellow
    return juce::Colour (0xffffa83a);                                           // amber
}
}

// ================================================================================================ look and feel

SnapDelayLookAndFeel::SnapDelayLookAndFeel()
{
    setColour (juce::Slider::textBoxTextColourId, cream());
    setColour (juce::Slider::textBoxBackgroundColourId, juce::Colour (0xff292a22));
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colour (0xffb9bcbc).withAlpha (0.8f));
    setColour (juce::Label::textColourId, cream());
    setColour (juce::TextButton::textColourOffId, cream());
    setColour (juce::TextButton::textColourOnId, juce::Colour (0xff201d15));
    setColour (juce::TextEditor::backgroundColourId, juce::Colour (0xff10120f));
    setColour (juce::TextEditor::textColourId, cream());
    setColour (juce::TextEditor::highlightColourId, amberLed().withAlpha (0.4f));
    setColour (juce::TextEditor::outlineColourId, juce::Colour (0xffb9bcbc));
    setColour (juce::TextEditor::focusedOutlineColourId, amberLed());
    setColour (juce::CaretComponent::caretColourId, amberLed());
}

void SnapDelayLookAndFeel::drawLabel (juce::Graphics& g, juce::Label& label)
{
    const auto bounds = label.getLocalBounds().toFloat();
    const bool inSliderBox = dynamic_cast<juce::Slider*> (label.getParentComponent()) != nullptr;
    if (inSliderBox || label.getProperties().contains ("window"))
    {
        vintage::drawWindow (g, bounds.reduced (1.5f, 1.5f));
        if (! label.isBeingEdited())
        {
            g.setColour (label.findColour (juce::Label::textColourId));
            g.setFont (sdui::boldFont (inSliderBox ? 13.0f : 11.5f));
            g.drawText (label.getText(), label.getLocalBounds(), juce::Justification::centred, false);
        }
        return;
    }
    vintage::drawEngraved (g, label.getText(), bounds, label.getJustificationType(),
                           label.findColour (juce::Label::textColourId), label.getFont());
}

void SnapDelayLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height,
                                             float sliderPos, float startAngle, float endAngle, juce::Slider& s)
{
    // the pan knobs carry the L - C - R scale, all the others the 0 - 10 numerals
    vintage::drawKnob (g, juce::Rectangle<float> ((float) x, (float) y, (float) width, (float) height),
                       sliderPos, startAngle, endAngle, 0u,
                       s.getProperties().contains ("pan") ? vintage::KnobScale::pan : vintage::KnobScale::numerals);
}

void SnapDelayLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& button, const juce::Colour&, bool hovered, bool down)
{
    vintage::drawPlate (g, button.getLocalBounds().toFloat().reduced (2.5f), button.getToggleState(), hovered, down,
                        lampFor (button.getButtonText()));
}

void SnapDelayLookAndFeel::drawButtonText (juce::Graphics& g, juce::TextButton& button, bool, bool down)
{
    vintage::drawLegend (g, button.getLocalBounds(), button.getButtonText(), button.getToggleState() || down,
                         lampFor (button.getButtonText()));
}

void SnapDelayLookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& button, bool highlighted, bool down)
{
    // drawn directly; the stock tick-box path is avoided (it was implicated in the Nuendo editor-construction crash in AUTO AIUTO)
    const auto lamp = lampFor (button.getButtonText());
    vintage::drawPlate (g, button.getLocalBounds().toFloat().reduced (2.5f), button.getToggleState(), highlighted, down, lamp);
    vintage::drawLegend (g, button.getLocalBounds(), button.getButtonText(), button.getToggleState() || down, lamp);
}

void SnapDelayLookAndFeel::drawCornerResizer (juce::Graphics& g, int w, int h, bool, bool)
{
    vintage::drawCornerGrip (g, w, h);
}

// ================================================================================================ content

void SnapDelayContent::resetParam (const String& id)
{
    if (auto* p = proc.apvts.getParameter (id))
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost (p->getDefaultValue());
        p->endChangeGesture();
    }
}

void SnapDelayContent::resetAll()
{
    for (auto* id : { "lo", "hi", "mix", "repeats", "rate", "snap", "pandry", "pandelay", "random", "sololo", "solohi" }) resetParam (id);
}

void SnapDelayContent::setSolo (int which)
{
    const bool wasLo = soloLoRaw->load() > 0.5f, wasHi = soloHiRaw->load() > 0.5f;
    const bool newLo = which == 1 && ! wasLo, newHi = which == 2 && ! wasHi;     // pressing the lit one again turns solo off
    for (auto [id, on] : { std::pair<const char*, bool> { "sololo", newLo }, std::pair<const char*, bool> { "solohi", newHi } })
        if (auto* p = proc.apvts.getParameter (id))
        {
            p->beginChangeGesture();
            p->setValueNotifyingHost (on ? 1.f : 0.f);
            p->endChangeGesture();
        }
    soloLoBtn.setToggleState (newLo, juce::dontSendNotification);
    soloHiBtn.setToggleState (newHi, juce::dontSendNotification);
}

void SnapDelayContent::setRandom (bool on)
{
    if (auto* p = proc.apvts.getParameter ("random"))
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost (on ? 1.f : 0.f);
        p->endChangeGesture();
    }
    modeAlt.setToggleState (! on, juce::dontSendNotification);
    modeRnd.setToggleState (on, juce::dontSendNotification);
}

void SnapDelayContent::setupDial (juce::Slider& s, std::unique_ptr<SliderAtt>& att, const String& id, double defaultValue,
                                  std::function<String (double)> toText, std::function<double (const String&)> fromText)
{
    s.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    s.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 84, 22);
    s.setTextBoxIsEditable (true);
    addAndMakeVisible (s);
    att = std::make_unique<SliderAtt> (proc.apvts, id, s);
    s.setDoubleClickReturnValue (true, defaultValue);
    // set after the attachment: it installs its own text functions
    s.textFromValueFunction = std::move (toText);
    s.valueFromTextFunction = std::move (fromText);
    s.updateText();
}

SnapDelayContent::SnapDelayContent (SnapDelayProcessor& p) : proc (p), scope (p.engine)
{
    loRaw     = proc.apvts.getRawParameterValue ("lo");
    hiRaw     = proc.apvts.getRawParameterValue ("hi");
    rateRaw   = proc.apvts.getRawParameterValue ("rate");
    randomRaw = proc.apvts.getRawParameterValue ("random");
    panDryRaw   = proc.apvts.getRawParameterValue ("pandry");
    panDelayRaw = proc.apvts.getRawParameterValue ("pandelay");
    soloLoRaw   = proc.apvts.getRawParameterValue ("sololo");
    soloHiRaw   = proc.apvts.getRawParameterValue ("solohi");

    auto ms  = [] (double v) { return String (v, 1) + " ms"; };
    auto num = [] (const String& t) { return t.getDoubleValue(); };
    auto panTo = [] (double v) { return sdui::panText ((float) v); };
    auto panFrom = [] (const String& t)
    {
        const auto s = t.trim().toUpperCase();
        if (s.startsWithChar ('C')) return 0.0;
        const double v = s.retainCharacters ("0123456789.").getDoubleValue() / 100.0;
        if (s.startsWithChar ('L')) return -v;
        if (s.startsWithChar ('R')) return v;
        return s.getDoubleValue() / 100.0;
    };

    panDry.getProperties().set ("pan", true);       // draws the L - C - R scale
    panDelay.getProperties().set ("pan", true);

    setupDial (lo, aLo, "lo", 50.0, ms, num);
    setupDial (hi, aHi, "hi", 150.0, ms, num);
    setupDial (mix, aMix, "mix", 0.5,
               [] (double v) { const int pc = juce::roundToInt (v * 100.0); return pc <= 0 ? String ("DRY") : (pc >= 100 ? String ("WET") : String (pc) + " %"); },
               [] (const String& t) { const auto s = t.trim().toUpperCase(); return s.startsWithChar ('D') ? 0.0 : (s.startsWithChar ('W') ? 1.0 : s.getDoubleValue() / 100.0); });
    setupDial (rate, aRate, "rate", 1.0,
               [] (double v) { return String (v, 2) + " Hz"; }, num);
    setupDial (snap, aSnap, "snap", 5.0, ms, num);
    setupDial (repeats, aRepeats, "repeats", 0.0,
               [] (double v) { return String (juce::roundToInt (v * 100.0)) + " %"; },
               [] (const String& t) { return t.getDoubleValue() / 100.0; });
    addAndMakeVisible (resetRepeats); resetRepeats.onClick = [this] { resetParam ("repeats"); };

    // solo plates under LO and HI: hold the delay at that time, to tune it to the beat
    addAndMakeVisible (soloLoBtn); soloLoBtn.onClick = [this] { setSolo (1); };
    addAndMakeVisible (soloHiBtn); soloHiBtn.onClick = [this] { setSolo (2); };
    soloLoBtn.setToggleState (soloLoRaw->load() > 0.5f, juce::dontSendNotification);
    soloHiBtn.setToggleState (soloHiRaw->load() > 0.5f, juce::dontSendNotification);

    setupDial (panDry, aPanDry, "pandry", 0.0, panTo, panFrom);
    setupDial (panDelay, aPanDelay, "pandelay", 0.0, panTo, panFrom);

    addAndMakeVisible (resetPanDry);   resetPanDry.onClick   = [this] { resetParam ("pandry"); };
    addAndMakeVisible (resetPanDelay); resetPanDelay.onClick = [this] { resetParam ("pandelay"); };

    addAndMakeVisible (resetLo);    resetLo.onClick    = [this] { resetParam ("lo"); };
    addAndMakeVisible (resetHi);    resetHi.onClick    = [this] { resetParam ("hi"); };
    addAndMakeVisible (resetMix);   resetMix.onClick   = [this] { resetParam ("mix"); };
    addAndMakeVisible (resetRate);  resetRate.onClick  = [this] { resetParam ("rate"); };
    addAndMakeVisible (resetSnap);  resetSnap.onClick  = [this] { resetParam ("snap"); };

    // the two mode plates act as a pair: exactly one is lit
    addAndMakeVisible (modeAlt); modeAlt.onClick = [this] { setRandom (false); };
    addAndMakeVisible (modeRnd); modeRnd.onClick = [this] { setRandom (true); };
    const bool rnd = randomRaw->load() > 0.5f;
    modeAlt.setToggleState (! rnd, juce::dontSendNotification);
    modeRnd.setToggleState (rnd, juce::dontSendNotification);

    addAndMakeVisible (delayBar);
    addAndMakeVisible (scope);
    addAndMakeVisible (panField);

    // right-hand panel
    for (int c = 0; c < 2; ++c) { addAndMakeVisible (inMeter[c]); addAndMakeVisible (outMeter[c]); }
    for (auto* l : { &inDb, &outDb })
    {
        l->getProperties().set ("window", true);
        l->setJustificationType (juce::Justification::centred);
        l->setColour (juce::Label::textColourId, cream());
        l->setText ("-inf", juce::dontSendNotification);
        addAndMakeVisible (*l);
    }

    addAndMakeVisible (bypass);
    aBypass = std::make_unique<ButtonAtt> (proc.apvts, "bypass", bypass);
    addAndMakeVisible (masterReset);
    masterReset.onClick = [this] { resetAll(); };

    setSize (sdskin::kBaseW, sdskin::kBaseH);   // only now: setSize() calls resized(), which needs every control to exist
    startTimerHz (30);
}

SnapDelayContent::~SnapDelayContent() { stopTimer(); }

void SnapDelayContent::paint (juce::Graphics& g)
{
    // Hammertone relic paint is generated once and cached. While the window is being dragged the cached
    // image is simply drawn scaled; a sharp one is made at the new size shortly after the dragging stops.
    const float phys = juce::jlimit (1.0f, 3.0f, (float) g.getInternalContext().getPhysicalPixelScaleFactor());
    const float want = std::round (phys * 2.0f) / 2.0f;
    if (! panelTexture.isValid())
    {
        panelTexture = vintage::makeHammertonePanel (sdskin::kBaseW, sdskin::kBaseH, want);
        panelScale = pendingScale = want;
    }
    else if (want != panelScale)
    {
        pendingScale = want;
        settleTicks = 8;
    }
    g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
    g.drawImage (panelTexture, getLocalBounds().toFloat());

    const float W = (float) sdskin::kBaseW, H = (float) sdskin::kBaseH;
    for (auto point : { juce::Point<float> (31, 31), juce::Point<float> (W - 31, 31),
                        juce::Point<float> (31, H - 31), juce::Point<float> (W - 31, H - 31) })
        vintage::drawScrew (g, point, 8.5f, point.x * 0.037f + point.y * 0.011f);

    // engraved, paint-filled lettering
    const juce::Font big = sdui::boldFont (30.0f).withExtraKerningFactor (0.07f);
    vintage::drawEngraved (g, "SNAP DELAY", juce::Rectangle<float> (58, 20, 380, 42), juce::Justification::left, cream().withAlpha (0.95f), big);
    vintage::drawEngraved (g, "FABIO PERTILE", juce::Rectangle<float> (W - 438, 20, 380, 42), juce::Justification::right, cream().withAlpha (0.95f), big);
    vintage::drawEngraved (g, "CLEAN SIGNAL + A DELAYED SIGNAL THAT SNAPS BETWEEN LO AND HI, 0 - 300 MS",
                           juce::Rectangle<float> (60, 61, 640, 20), juce::Justification::left, mutedCream(),
                           sdui::boldFont (11.0f).withExtraKerningFactor (0.08f));
    vintage::drawEngraved (g, "BUILD " __DATE__ " " __TIME__ " UTC", juce::Rectangle<float> (60, H - 30, 400, 14), juce::Justification::left,
                           mutedCream().withAlpha (0.6f), sdui::boldFont (8.5f).withExtraKerningFactor (0.05f));

    for (int b = 0; b < 4; ++b)
        vintage::drawRecessedBay (g, juce::Rectangle<float> ((float) (kBayLeft + b * kBayPitch), (float) kBayTop, (float) kBayW, (float) kBayH));
    vintage::drawRecessedBay (g, juce::Rectangle<float> ((float) kRightBayX, (float) kBayTop, (float) kRightBayW, (float) kBayH));

    for (const auto& c : captions)
        vintage::drawEngraved (g, c.text, c.area, c.just, c.muted ? mutedCream() : cream(),
                               sdui::boldFont (c.size).withExtraKerningFactor (0.04f));
}

void SnapDelayContent::resized()
{
    captions.clear();
    using J = juce::Justification;
    auto cap = [this] (const String& text, int x, int y, int w, int h, J just, float size, bool muted = false)
    {
        captions.push_back ({ text, juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h), just, size, muted });
    };

    const int dialY = kBayTop + 70, resetY = dialY + kDialH + 6;   // shared by all three bays
    const int plateY = kBayTop + 276, displayCapY = kBayTop + 322, displayY = kBayTop + 338;

    // ---- bay 1: the two delay times
    {
        const int x = kBayLeft + kPad;
        cap ("DELAY RANGE", x, kBayTop + 10, 200, 20, J::left, 15.f);
        cap ("THE DELAYED SIGNAL SNAPS BETWEEN LO AND HI", x, kBayTop + 30, kInner, 14, J::left, 9.f, true);
        cap ("LO", x, dialY - 16, kDialW, 14, J::centred, 10.5f);
        cap ("HI", x + kDialW + kDialGap, dialY - 16, kDialW, 14, J::centred, 10.5f);
        lo.setBounds (x, dialY, kDialW, kDialH);
        hi.setBounds (x + kDialW + kDialGap, dialY, kDialW, kDialH);
        resetLo.setBounds (x + (kDialW - 76) / 2, resetY, 76, 28);
        resetHi.setBounds (x + kDialW + kDialGap + (kDialW - 76) / 2, resetY, 76, 28);
        soloLoBtn.setBounds (x, plateY, kDialW, 40);
        soloHiBtn.setBounds (x + kDialW + kDialGap, plateY, kDialW, 40);
        cap ("DELAY TIME NOW, WHITE MARKS = LO AND HI", x, displayCapY, kInner, 14, J::left, 9.5f);
        delayBar.setBounds (x, displayY, kInner, 96);
    }

    // ---- bay 2: the snap LFO
    {
        const int x = kBayLeft + kBayPitch + kPad;
        cap ("SNAP LFO", x, kBayTop + 10, 200, 20, J::left, 15.f);
        cap ("TWO SNAPS PER LFO CYCLE", x, kBayTop + 30, kInner, 14, J::left, 9.f, true);
        cap ("RATE", x, dialY - 16, kDialW, 14, J::centred, 10.5f);
        cap ("SNAP TIME", x + kDialW + kDialGap, dialY - 16, kDialW, 14, J::centred, 10.5f);
        rate.setBounds (x, dialY, kDialW, kDialH);
        snap.setBounds (x + kDialW + kDialGap, dialY, kDialW, kDialH);
        resetRate.setBounds (x + (kDialW - 76) / 2, resetY, 76, 28);
        resetSnap.setBounds (x + kDialW + kDialGap + (kDialW - 76) / 2, resetY, 76, 28);
        modeAlt.setBounds (x, plateY, kDialW, 40);
        modeRnd.setBounds (x + kDialW + kDialGap, plateY, kDialW, 40);
        cap ("DELAY TIME, LAST 3 SECONDS", x, displayCapY, kInner, 14, J::left, 9.5f);
        scope.setBounds (x, displayY, kInner, 96);
    }

    // ---- bay 4: mix (next to the meters)
    {
        const int x = kBayLeft + 3 * kBayPitch + kPad;
        cap ("REPEATS & MIX", x, kBayTop + 10, 200, 20, J::left, 15.f);
        cap ("HOW LONG IT RINGS, AND DRY / WET BALANCE", x, kBayTop + 30, kInner, 14, J::left, 9.f, true);
        cap ("REPEATS", x, dialY - 16, kDialW, 14, J::centred, 10.5f);
        cap ("MIX", x + kDialW + kDialGap, dialY - 16, kDialW, 14, J::centred, 10.5f);
        repeats.setBounds (x, dialY, kDialW, kDialH);
        mix.setBounds (x + kDialW + kDialGap, dialY, kDialW, kDialH);
        resetRepeats.setBounds (x + (kDialW - 76) / 2, resetY, 76, 28);
        resetMix.setBounds (x + kDialW + kDialGap + (kDialW - 76) / 2, resetY, 76, 28);
        const int bx = x + (kInner - 204) / 2;
        bypass.setBounds (bx, kBayTop + 330, 204, 46);
        masterReset.setBounds (bx, kBayTop + 386, 204, 40);
    }

    // ---- bay 3: pan
    {
        const int x = kBayLeft + 2 * kBayPitch + kPad;
        cap ("STEREO PAN", x, kBayTop + 10, 200, 20, J::left, 15.f);
        cap ("PLACES THE CLEAN AND THE DELAYED SIGNAL L - R", x, kBayTop + 30, kInner, 14, J::left, 9.f, true);
        cap ("DRY", x, dialY - 16, kDialW, 14, J::centred, 10.5f);
        cap ("DELAY", x + kDialW + kDialGap, dialY - 16, kDialW, 14, J::centred, 10.5f);
        panDry.setBounds (x, dialY, kDialW, kDialH);
        panDelay.setBounds (x + kDialW + kDialGap, dialY, kDialW, kDialH);
        resetPanDry.setBounds (x + (kDialW - 76) / 2, resetY, 76, 28);
        resetPanDelay.setBounds (x + kDialW + kDialGap + (kDialW - 76) / 2, resetY, 76, 28);
        cap ("STEREO FIELD, STEREO OUTPUT ONLY", x, displayCapY, kInner, 14, J::left, 9.5f);
        panField.setBounds (x, displayY, kInner, 96);
    }

    // ---- right-hand panel: meters
    const int rx = kRightBayX, rw = kRightBayW;
    const int inCx = rx + rw / 4, outCx = rx + rw * 3 / 4;
    cap ("INPUT", inCx - 50, kBayTop + 12, 100, 16, J::centred, 11.f);
    cap ("OUTPUT", outCx - 50, kBayTop + 12, 100, 16, J::centred, 11.f);
    const int mTop = kBayTop + 36, mH = 320;
    for (int c = 0; c < 2; ++c)
    {
        inMeter[c].setBounds (inCx - 33 + c * 36, mTop, 30, mH);
        outMeter[c].setBounds (outCx - 33 + c * 36, mTop, 30, mH);
        cap (c == 0 ? "L" : "R", inCx - 33 + c * 36, mTop + mH + 2, 30, 14, J::centred, 10.f);
        cap (c == 0 ? "L" : "R", outCx - 33 + c * 36, mTop + mH + 2, 30, 14, J::centred, 10.f);
    }
    cap ("PEAK DB", inCx - 50, mTop + mH + 18, 100, 14, J::centred, 9.f, true);
    cap ("PEAK DB", outCx - 50, mTop + mH + 18, 100, 14, J::centred, 9.f, true);
    inDb.setBounds (inCx - 54, mTop + mH + 34, 108, 24);
    outDb.setBounds (outCx - 54, mTop + mH + 34, 108, 24);
}

void SnapDelayContent::timerCallback()
{
    if (settleTicks > 0 && --settleTicks == 0 && pendingScale != panelScale)
    {
        panelTexture = vintage::makeHammertonePanel (sdskin::kBaseW, sdskin::kBaseH, pendingScale);
        panelScale = pendingScale;
        repaint();
    }

    const float dt = 1.f / 30.f;
    auto& e = proc.engine;

    const float loMs = loRaw->load(), hiMs = hiRaw->load();
    const bool rnd = randomRaw->load() > 0.5f;
    if (modeRnd.getToggleState() != rnd)       // the host (automation, preset) changed the mode
    {
        modeAlt.setToggleState (! rnd, juce::dontSendNotification);
        modeRnd.setToggleState (rnd, juce::dontSendNotification);
    }
    delayBar.setValues (e.delayNowMs.load(), loMs, hiMs);
    const bool sLo = soloLoRaw->load() > 0.5f, sHi = soloHiRaw->load() > 0.5f && ! sLo;    // the engine gives LO priority
    if (soloLoBtn.getToggleState() != sLo || soloHiBtn.getToggleState() != sHi)           // the host changed solo
    {
        soloLoBtn.setToggleState (sLo, juce::dontSendNotification);
        soloHiBtn.setToggleState (sHi, juce::dontSendNotification);
    }
    scope.setValues (loMs, hiMs, rateRaw->load(), rnd, sLo ? 1 : (sHi ? 2 : 0));
    panField.setValues (panDryRaw->load(), panDelayRaw->load(), e.outChannels.load() >= 2);

    for (int c = 0; c < 2; ++c)
    {
        const float pi = e.peakIn[c].exchange (0.f), po = e.peakOut[c].exchange (0.f);
        inHold[c] = std::max (pi, inHold[c] * std::pow (10.f, -20.f * dt / 20.f));      // fall at 20 dB per second
        outHold[c] = std::max (po, outHold[c] * std::pow (10.f, -20.f * dt / 20.f));
        inMeter[c].setLevel (inHold[c]);  outMeter[c].setLevel (outHold[c]);
    }
    auto fmt = [] (float a, float b)
    {
        auto one = [] (float v) { return v > 1e-5f ? String (20.f * std::log10 (v), 1) : String ("-inf"); };
        return one (a) + "   " + one (b);
    };
    inDb.setText (fmt (inHold[0], inHold[1]), juce::dontSendNotification);
    outDb.setText (fmt (outHold[0], outHold[1]), juce::dontSendNotification);
}

// ================================================================================================ editor window

namespace
{
float lastScale = 0.f;   // kept for the next time the window is opened in this session

float defaultScale()
{
    if (lastScale > 0.f) return lastScale;
    float s = 1.f;
    if (auto* d = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
        s = juce::jmin ((float) (d->userArea.getHeight() - 90) / (float) sdskin::kBaseH,
                        (float) (d->userArea.getWidth() - 40) / (float) sdskin::kBaseW);
    return juce::jlimit (0.5f, 1.0f, s);
}
}

SnapDelayEditor::SnapDelayEditor (SnapDelayProcessor& p) : AudioProcessorEditor (&p), content (p)
{
    const float s = defaultScale();        // before anything below can resize the editor and overwrite lastScale
    setLookAndFeel (&look);
    addAndMakeVisible (content);
    content.setBounds (0, 0, sdskin::kBaseW, sdskin::kBaseH);

    setResizable (true, true);
    setResizeLimits (sdskin::kBaseW / 2, sdskin::kBaseH / 2, sdskin::kBaseW * 2, sdskin::kBaseH * 2);
    if (auto* c = getConstrainer())
        c->setFixedAspectRatio ((double) sdskin::kBaseW / (double) sdskin::kBaseH);

    setSize (juce::roundToInt ((float) sdskin::kBaseW * s), juce::roundToInt ((float) sdskin::kBaseH * s));
}

SnapDelayEditor::~SnapDelayEditor() { setLookAndFeel (nullptr); }

void SnapDelayEditor::resized()
{
    const float s = (float) getWidth() / (float) sdskin::kBaseW;
    content.setTransform (juce::AffineTransform::scale (s));
    lastScale = s;
}
