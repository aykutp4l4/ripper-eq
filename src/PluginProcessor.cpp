#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <cmath>

RipperEQProcessor::RipperEQProcessor()
    : AudioProcessor(BusesProperties()
        .withInput("Input", juce::AudioChannelSet::stereo(), true)
        .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "Parameters", createParameterLayout())
{
}

juce::AudioProcessorValueTreeState::ParameterLayout RipperEQProcessor::createParameterLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;

    const float defaultFreqs[4]  = { 95.0f, 420.0f, 3400.0f, 11500.0f };
    const float defaultGains[4]  = { 2.4f, -2.8f, 1.8f, 2.2f };
    const float defaultQs[4]     = { 1.4f, 2.2f, 1.6f, 0.9f };
    const bool  defaultDyn[4]    = { true, true, false, false };

    for (int i = 0; i < 4; ++i)
    {
        auto idx = juce::String(i + 1);

        params.push_back(std::make_unique<juce::AudioParameterFloat>(
            "freq" + idx, "Freq " + idx,
            juce::NormalisableRange<float>(20.0f, 20000.0f, 1.0f, 0.25f),
            defaultFreqs[i]));

        params.push_back(std::make_unique<juce::AudioParameterFloat>(
            "gain" + idx, "Gain " + idx,
            juce::NormalisableRange<float>(-18.0f, 18.0f, 0.1f),
            defaultGains[i]));

        params.push_back(std::make_unique<juce::AudioParameterFloat>(
            "q" + idx, "Q " + idx,
            juce::NormalisableRange<float>(0.2f, 12.0f, 0.01f, 0.5f),
            defaultQs[i]));

        params.push_back(std::make_unique<juce::AudioParameterBool>(
            "dyn" + idx, "Dyn " + idx, defaultDyn[i]));
    }

    return { params.begin(), params.end() };
}

void RipperEQProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    currentSampleRate = sampleRate > 0.0 ? sampleRate : 44100.0;
    juce::dsp::ProcessSpec spec;
    spec.sampleRate = currentSampleRate;
    spec.maximumBlockSize = static_cast<juce::uint32>(juce::jmax(1, samplesPerBlock));
    spec.numChannels = 1;

    leftChain.prepare(spec);
    rightChain.prepare(spec);
    updateFilters();
}

void RipperEQProcessor::releaseResources()
{
}

bool RipperEQProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    if (layouts.getMainOutputChannelSet() != juce::AudioChannelSet::stereo())
        return false;
    if (layouts.getMainInputChannelSet() != juce::AudioChannelSet::stereo())
        return false;
    return true;
}

void RipperEQProcessor::updateFilters()
{
    using Coeffs = juce::dsp::IIR::Coefficients<float>;

    for (int i = 0; i < 4; ++i)
    {
        auto idx = juce::String(i + 1);
        float freq = apvts.getRawParameterValue("freq" + idx)->load();
        float gain = apvts.getRawParameterValue("gain" + idx)->load();
        float q    = apvts.getRawParameterValue("q" + idx)->load();
        bool  dyn  = apvts.getRawParameterValue("dyn" + idx)->load() > 0.5f;

        float effectiveGain = gain;
        if (dyn)
        {
            float dynOffset = (envFollowers[i] - 0.15f) * 12.0f;
            dynOffset = juce::jlimit(-9.0f, 9.0f, dynOffset);
            effectiveGain = juce::jlimit(-18.0f, 18.0f, gain + dynOffset);
        }

        float gainLinear = juce::Decibels::decibelsToGain(effectiveGain);
        auto coeffs = Coeffs::makePeakFilter(currentSampleRate, freq, q, gainLinear);

        if (i == 0)
        {
            *leftChain.get<1>().coefficients = *coeffs;
            *rightChain.get<1>().coefficients = *coeffs;
        }
        else if (i == 1)
        {
            *leftChain.get<2>().coefficients = *coeffs;
            *rightChain.get<2>().coefficients = *coeffs;
        }
        else if (i == 2)
        {
            *leftChain.get<3>().coefficients = *coeffs;
            *rightChain.get<3>().coefficients = *coeffs;
        }
        else if (i == 3)
        {
            auto shelfCoeffs = Coeffs::makeHighShelf(currentSampleRate, freq, q, gainLinear);
            *leftChain.get<4>().coefficients = *shelfCoeffs;
            *rightChain.get<4>().coefficients = *shelfCoeffs;
        }
    }
}

void RipperEQProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    auto totalNumInputChannels  = getTotalNumInputChannels();
    auto totalNumOutputChannels = getTotalNumOutputChannels();

    for (auto i = totalNumInputChannels; i < totalNumOutputChannels; ++i)
        buffer.clear(i, 0, buffer.getNumSamples());

    if (buffer.getNumSamples() > 0 && totalNumInputChannels > 0)
    {
        float rms = buffer.getRMSLevel(0, 0, buffer.getNumSamples());
        for (int b = 0; b < 4; ++b)
        {
            float coeff = rms > envFollowers[b] ? 0.25f : 0.04f;
            envFollowers[b] += coeff * (rms - envFollowers[b]);
        }
    }

    updateFilters();

    auto block = juce::dsp::AudioBlock<float>(buffer);
    if (block.getNumChannels() >= 2)
    {
        auto leftBlock  = block.getSingleChannelBlock(0);
        auto rightBlock = block.getSingleChannelBlock(1);

        juce::dsp::ProcessContextReplacing<float> leftCtx(leftBlock);
        juce::dsp::ProcessContextReplacing<float> rightCtx(rightBlock);

        leftChain.process(leftCtx);
        rightChain.process(rightCtx);
    }
}

juce::AudioProcessorEditor* RipperEQProcessor::createEditor()
{
    return new RipperEQEditor(*this);
}

void RipperEQProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    std::unique_ptr<juce::XmlElement> xml(state.createXml());
    copyXmlToBinary(*xml, destData);
}

void RipperEQProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xmlState(getXmlFromBinary(data, sizeInBytes));
    if (xmlState != nullptr && xmlState->hasTagName(apvts.state.getType()))
        apvts.replaceState(juce::ValueTree::fromXml(*xmlState));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new RipperEQProcessor();
}
