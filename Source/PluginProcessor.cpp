#include "PluginProcessor.h"
#include "PluginEditor.h"

using juce::String;

juce::AudioProcessorValueTreeState::ParameterLayout SnapDelayProcessor::createLayout()
{
    using FP = juce::AudioParameterFloat;
    using BP = juce::AudioParameterBool;
    using PID = juce::ParameterID;
    using Attr = juce::AudioParameterFloatAttributes;
    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    auto msAttr = [] { return Attr().withLabel ("ms")
                                    .withStringFromValueFunction ([] (float v, int) { return String (v, 1) + " ms"; })
                                    .withValueFromStringFunction ([] (const String& t) { return t.getFloatValue(); }); };

    // The two delay times the signal snaps between: 0 - 300 ms, linear, so the ten numerals on the knob are 30 ms apart
    layout.add (std::make_unique<FP> (PID { "lo", 1 }, "Delay Lo", juce::NormalisableRange<float> (0.f, sd::kMaxDelayMs, 0.1f), 50.f, msAttr()));
    layout.add (std::make_unique<FP> (PID { "hi", 1 }, "Delay Hi", juce::NormalisableRange<float> (0.f, sd::kMaxDelayMs, 0.1f), 150.f, msAttr()));

    // Mix: 0 = clean signal only, 50 % = clean and delayed equal, 100 % = delayed signal only
    layout.add (std::make_unique<FP> (PID { "mix", 1 }, "Mix", juce::NormalisableRange<float> (0.f, 1.f, 0.001f), 0.5f,
                                      Attr().withLabel ("%")
                                            .withStringFromValueFunction ([] (float v, int) { const int pc = juce::roundToInt (v * 100.f); return pc <= 0 ? String ("DRY") : (pc >= 100 ? String ("WET") : String (pc) + " %"); })
                                            .withValueFromStringFunction ([] (const String& t) { const auto s = t.trim().toUpperCase(); return s.startsWithChar ('D') ? 0.f : (s.startsWithChar ('W') ? 1.f : s.getFloatValue() / 100.f); })));

    // Snap LFO rate (two snaps per cycle), skewed so the slow end has room
    layout.add (std::make_unique<FP> (PID { "rate", 1 }, "LFO Rate", juce::NormalisableRange<float> (0.05f, 20.f, 0.01f, 0.4f), 1.f,
                                      Attr().withLabel ("Hz")
                                            .withStringFromValueFunction ([] (float v, int) { return String (v, 2) + " Hz"; })
                                            .withValueFromStringFunction ([] (const String& t) { return t.getFloatValue(); })));

    // Snap time: length of the crossfade at each snap (0 = hard cut)
    layout.add (std::make_unique<FP> (PID { "snap", 1 }, "Snap Time", juce::NormalisableRange<float> (0.f, sd::kMaxSnapMs, 0.1f), 5.f, msAttr()));

    // Pan of the clean signal and of the delayed signal: -100 % = hard left, 0 = centre, +100 % = hard right.
    // Only acts when the plugin has a stereo output.
    auto panAttr = [] { return Attr().withStringFromValueFunction ([] (float v, int)
                                     {
                                         if (std::abs (v) < 0.005f) return String ("C");
                                         return String (v < 0.f ? "L " : "R ") + String (juce::roundToInt (std::abs (v) * 100.f)) + " %";
                                     })
                                     .withValueFromStringFunction ([] (const String& t)
                                     {
                                         const auto s = t.trim().toUpperCase();
                                         if (s.startsWithChar ('C')) return 0.f;
                                         const float v = s.retainCharacters ("0123456789.").getFloatValue() / 100.f;
                                         if (s.startsWithChar ('L')) return -v;
                                         if (s.startsWithChar ('R')) return v;
                                         return s.getFloatValue() / 100.f;
                                     }); };
    layout.add (std::make_unique<FP> (PID { "pandry", 1 }, "Dry Pan", juce::NormalisableRange<float> (-1.f, 1.f, 0.01f), 0.f, panAttr()));
    layout.add (std::make_unique<FP> (PID { "pandelay", 1 }, "Delay Pan", juce::NormalisableRange<float> (-1.f, 1.f, 0.01f), 0.f, panAttr()));

    // Repeats: how much of the delayed signal is fed back into the delay (0 = one echo). Limited to 90 % so it always dies away.
    layout.add (std::make_unique<FP> (PID { "repeats", 1 }, "Repeats", juce::NormalisableRange<float> (0.f, sd::kMaxRepeats, 0.001f), 0.f,
                                      Attr().withLabel ("%")
                                            .withStringFromValueFunction ([] (float v, int) { return String (juce::roundToInt (v * 100.f)) + " %"; })
                                            .withValueFromStringFunction ([] (const String& t) { return t.getFloatValue() / 100.f; })));

    // Solo: hold the delay at LO or at HI (the LFO is ignored) so each time can be tuned to the beat on its own
    layout.add (std::make_unique<BP> (PID { "sololo", 1 }, "Solo Lo", false));
    layout.add (std::make_unique<BP> (PID { "solohi", 1 }, "Solo Hi", false));

    layout.add (std::make_unique<BP> (PID { "random", 1 }, "Random", false));
    layout.add (std::make_unique<BP> (PID { "bypass", 1 }, "Bypass", false));
    return layout;
}

SnapDelayProcessor::SnapDelayProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "STATE", createLayout())
{
    lo     = apvts.getRawParameterValue ("lo");
    hi     = apvts.getRawParameterValue ("hi");
    mix    = apvts.getRawParameterValue ("mix");
    rate   = apvts.getRawParameterValue ("rate");
    snap   = apvts.getRawParameterValue ("snap");
    repeats  = apvts.getRawParameterValue ("repeats");
    soloLo   = apvts.getRawParameterValue ("sololo");
    soloHi   = apvts.getRawParameterValue ("solohi");
    panDry   = apvts.getRawParameterValue ("pandry");
    panDelay = apvts.getRawParameterValue ("pandelay");
    random = apvts.getRawParameterValue ("random");
    bypass = apvts.getRawParameterValue ("bypass");
}

bool SnapDelayProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    // mono or stereo in, mono or stereo out, in any combination
    auto ok = [] (const juce::AudioChannelSet& s) { return s == juce::AudioChannelSet::mono() || s == juce::AudioChannelSet::stereo(); };
    return ok (layouts.getMainInputChannelSet()) && ok (layouts.getMainOutputChannelSet());
}

void SnapDelayProcessor::prepareToPlay (double sampleRate, int)
{
    engine.prepare (sampleRate);
}

sd::Params SnapDelayProcessor::readParams() const
{
    sd::Params p;
    p.loMs   = lo->load();
    p.hiMs   = hi->load();
    p.mix    = mix->load();
    p.rateHz = rate->load();
    p.snapMs = snap->load();
    p.repeats  = repeats->load();
    p.solo     = soloLo->load() > 0.5f ? 1 : (soloHi->load() > 0.5f ? 2 : 0);    // if both are on, LO wins
    p.panDry   = panDry->load();
    p.panDelay = panDelay->load();
    p.random = random->load() > 0.5f;
    p.bypass = bypass->load() > 0.5f;
    return p;
}

void SnapDelayProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int inCh = getTotalNumInputChannels(), outCh = getTotalNumOutputChannels();
    if (inCh < 1 || outCh < 1 || buffer.getNumChannels() < std::max (inCh, outCh)) return;
    engine.processRouted (buffer.getArrayOfWritePointers(), inCh, outCh, buffer.getNumSamples(), readParams());
}

juce::AudioProcessorEditor* SnapDelayProcessor::createEditor() { return new SnapDelayEditor (*this); }

void SnapDelayProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml()) copyXmlToBinary (*xml, destData);
}

void SnapDelayProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType())) apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new SnapDelayProcessor(); }
