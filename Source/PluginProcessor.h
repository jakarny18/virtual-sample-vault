#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include "Library.h"
#include "PreviewEngine.h"

class VaultProcessor : public juce::AudioProcessor
{
public:
    VaultProcessor();

    void prepareToPlay (double sampleRate, int) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    using juce::AudioProcessor::processBlock;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override                             { return true; }

    const juce::String getName() const override                 { return "VirtualSampleVault"; }
    bool acceptsMidi() const override                           { return true; }
    bool producesMidi() const override                          { return false; }
    double getTailLengthSeconds() const override                { return 0.0; }
    int getNumPrograms() override                               { return 1; }
    int getCurrentProgram() override                            { return 0; }
    void setCurrentProgram (int) override                       {}
    const juce::String getProgramName (int) override            { return {}; }
    void changeProgramName (int, const juce::String&) override  {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    double getHostBpm() const                                   { return hostBpm.load(); }   // 0 : inconnu

    juce::AudioProcessorValueTreeState parameters;
    PreviewEngine preview;
    juce::SharedResourcePointer<Library> library;

private:
    std::atomic<double> hostBpm { 0.0 };
    std::atomic<float>* volumeDb;
    std::atomic<float>* loop;
    std::atomic<float>* sync;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VaultProcessor)
};
