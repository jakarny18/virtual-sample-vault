#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
    constexpr float silenceDb = -60.0f;

    juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
    {
        juce::AudioProcessorValueTreeState::ParameterLayout layout;

        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { "previewVolume", 1 }, utf8 ("Volume pré-écoute"),
            juce::NormalisableRange<float> (silenceDb, 6.0f, 0.1f, 2.0f), -6.0f,
            juce::AudioParameterFloatAttributes().withLabel ("dB")));

        layout.add (std::make_unique<juce::AudioParameterBool> (
            juce::ParameterID { "previewLoop", 1 }, "Loop", false));

        layout.add (std::make_unique<juce::AudioParameterBool> (
            juce::ParameterID { "previewSync", 1 }, "Tempo projet", false));

        return layout;
    }
}

VaultProcessor::VaultProcessor()
    : juce::AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      parameters (*this, nullptr, "VirtualSampleVault", createLayout()),
      volumeDb (parameters.getRawParameterValue ("previewVolume")),
      loop (parameters.getRawParameterValue ("previewLoop")),
      sync (parameters.getRawParameterValue ("previewSync"))
{
}

void VaultProcessor::prepareToPlay (double sampleRate, int)
{
    preview.prepare (sampleRate);
}

bool VaultProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
}

void VaultProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    const juce::ScopedNoDenormals noDenormals;
    midi.clear();
    buffer.clear();

    PreviewEngine::HostState host;
    host.sync = sync->load() > 0.5f;

    if (auto* hostPlayHead = getPlayHead())
    {
        if (const auto position = hostPlayHead->getPosition())
        {
            host.bpm = position->getBpm().orFallback (0.0);
            host.ppq = position->getPpqPosition().orFallback (0.0);
            host.playing = position->getIsPlaying() && position->getPpqPosition().hasValue();
        }
    }

    hostBpm = host.bpm;
    preview.render (buffer, juce::Decibels::decibelsToGain (volumeDb->load(), silenceDb), loop->load() > 0.5f, host);
}

void VaultProcessor::getStateInformation (juce::MemoryBlock& data)
{
    if (const auto xml = parameters.copyState().createXml())
        copyXmlToBinary (*xml, data);
}

void VaultProcessor::setStateInformation (const void* data, int size)
{
    if (const auto xml = getXmlFromBinary (data, size))
        if (xml->hasTagName (parameters.state.getType()))
            parameters.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessorEditor* VaultProcessor::createEditor()
{
    return new VaultEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new VaultProcessor();
}
