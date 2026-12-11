#pragma once
#include "PluginProcessor.h"
#include "Displays.h"
#include "VintageArt.h"

namespace sdskin
{
// The whole interface is laid out on this fixed canvas and scaled to the window.
constexpr int kBaseW = 1660, kBaseH = 610;
}

// Same look as AUTO AIUTO and Phase Width 4: hammertone panel, bakelite knobs, lamp-lit plates, engraved lettering.
class SnapDelayLookAndFeel : public juce::LookAndFeel_V4
{
public:
    SnapDelayLookAndFeel();
    void drawRotarySlider (juce::Graphics&, int, int, int, int, float, float, float, juce::Slider&) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool, bool) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&, bool, bool) override;
    void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool, bool) override;
    void drawLabel (juce::Graphics&, juce::Label&) override;
    void drawCornerResizer (juce::Graphics&, int, int, bool, bool) override;
};

// All controls and displays, laid out in base coordinates (sdskin::kBaseW x kBaseH).
class SnapDelayContent : public juce::Component, private juce::Timer
{
public:
    explicit SnapDelayContent (SnapDelayProcessor&);
    ~SnapDelayContent() override;
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    using SliderAtt = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ButtonAtt = juce::AudioProcessorValueTreeState::ButtonAttachment;

    // engraved captions are painted, not separate Label components
    struct Caption { juce::String text; juce::Rectangle<float> area; juce::Justification just; float size; bool muted; };

    void timerCallback() override;
    void resetParam (const juce::String& id);
    void resetAll();
    void setRandom (bool);
    void setSolo (int which);      // 1 = LO, 2 = HI; pressing the lit one again turns solo off
    void setupDial (juce::Slider&, std::unique_ptr<SliderAtt>&, const juce::String& id, double defaultValue,
                    std::function<juce::String (double)> toText, std::function<double (const juce::String&)> fromText);

    SnapDelayProcessor& proc;
    std::atomic<float>* loRaw = nullptr;
    std::atomic<float>* hiRaw = nullptr;
    std::atomic<float>* rateRaw = nullptr;
    std::atomic<float>* randomRaw = nullptr;
    std::atomic<float>* panDryRaw = nullptr;
    std::atomic<float>* panDelayRaw = nullptr;
    std::atomic<float>* soloLoRaw = nullptr;
    std::atomic<float>* soloHiRaw = nullptr;

    juce::Slider lo, hi, depth, repeats, rate, snap, panDry, panDelay;
    juce::TextButton resetLo { "RESET" }, resetHi { "RESET" }, resetDepth { "RESET" }, resetRepeats { "RESET" }, resetRate { "RESET" },
                     resetSnap { "RESET" }, resetPanDry { "RESET" }, resetPanDelay { "RESET" };
    juce::TextButton soloLoBtn { "SOLO" }, soloHiBtn { "SOLO" };
    std::unique_ptr<SliderAtt> aLo, aHi, aDepth, aRepeats, aRate, aSnap, aPanDry, aPanDelay;
    sdui::PanField panField;
    juce::TextButton modeAlt { "ALTERNATE" }, modeRnd { "RANDOM" };
    sdui::DelayBar delayBar;
    sdui::SnapScope scope;
    std::vector<Caption> captions;

    juce::Label inDb, outDb;
    sdui::LevelMeter inMeter[2], outMeter[2];
    float inHold[2] = { 0, 0 }, outHold[2] = { 0, 0 };
    juce::ToggleButton bypass { "BYPASS" };
    juce::TextButton masterReset { "MASTER RESET ALL" };
    std::unique_ptr<ButtonAtt> aBypass;

    // hammertone panel: made once, redrawn scaled while the window is being dragged, re-made sharp afterwards
    juce::Image panelTexture;
    float panelScale = 0.f, pendingScale = 0.f;
    int settleTicks = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SnapDelayContent)
};

// The plugin window: a scaled copy of the content, resizable from the bottom-right corner or by the host.
class SnapDelayEditor : public juce::AudioProcessorEditor
{
public:
    explicit SnapDelayEditor (SnapDelayProcessor&);
    ~SnapDelayEditor() override;
    void resized() override;

private:
    SnapDelayLookAndFeel look;
    SnapDelayContent content;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SnapDelayEditor)
};
