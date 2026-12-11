#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "Dsp.h"

class SnapDelayProcessor : public juce::AudioProcessor
{
public:
    SnapDelayProcessor();
    ~SnapDelayProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Snap Delay"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return (double) sd::kMaxDelayMs * 0.001; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;
    sd::Engine engine;

    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

private:
    sd::Params readParams() const;
    std::atomic<float>* lo;
    std::atomic<float>* hi;
    std::atomic<float>* depth;
    std::atomic<float>* rate;
    std::atomic<float>* snap;
    std::atomic<float>* repeats;
    std::atomic<float>* soloLo;
    std::atomic<float>* soloHi;
    std::atomic<float>* panDry;
    std::atomic<float>* panDelay;
    std::atomic<float>* random;
    std::atomic<float>* bypass;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SnapDelayProcessor)
};
