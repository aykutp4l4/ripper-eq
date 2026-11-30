#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <algorithm>
#include <cmath>

const std::vector<RipperEQAudioProcessor::PresetDef>& RipperEQAudioProcessor::getPresets()
{
    static const std::vector<PresetDef> presets = {
        { "Default", {} },
        {
            "Kick",
            {
                { 1, 34.0f,   0.0f, defaultPassQ, BandType::HighPass, false },
                { 2, 62.0f,   4.5f, 1.35f,        BandType::Peak,     false },
                { 3, 320.0f, -3.2f, 1.60f,        BandType::Peak,     false },
                { 4, 3400.0f, 2.6f, 1.15f,        BandType::Peak,     false }
            }
        },
        {
            "Snare",
            {
                { 1, 110.0f,  0.0f, defaultPassQ, BandType::HighPass,  false },
                { 2, 195.0f,  3.8f, 1.35f,        BandType::Peak,      false },
                { 3, 480.0f, -2.8f, 1.65f,        BandType::Peak,      false },
                { 4, 5500.0f, 3.6f, 1.10f,        BandType::HighShelf, false }
            }
        },
        {
            "Synth",
            {
                { 1, 50.0f,   0.0f, defaultPassQ, BandType::HighPass,  false },
                { 2, 250.0f, -2.4f, 1.40f,        BandType::Peak,      false },
                { 3, 1900.0f, 2.5f, 1.20f,        BandType::Peak,      false },
                { 4, 9000.0f, 3.0f, 0.90f,        BandType::HighShelf, false }
            }
        },
        {
            "Vocal",
            {
                { 1, 90.0f,    0.0f, defaultPassQ, BandType::HighPass,  false },
                { 2, 210.0f,  -2.6f, 1.50f,        BandType::Peak,      false },
                { 3, 3400.0f,  2.9f, 1.25f,        BandType::Peak,      false },
                { 4, 10500.0f, 3.2f, 0.85f,        BandType::HighShelf, false }
            }
        }
    };
    return presets;
}

RipperEQAudioProcessor::RipperEQAudioProcessor()
#ifndef JucePlugin_PreferredChannelConfigurations
     : AudioProcessor (BusesProperties()
                     #if ! JucePlugin_IsMidiEffect
                      #if ! JucePlugin_IsSynth
                       .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                      #endif
                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)
                     #endif
                       )
#endif
{
    spectrumBins.fill (0.0f);
}

RipperEQAudioProcessor::~RipperEQAudioProcessor() = default;

const juce::String RipperEQAudioProcessor::getName() const { return JucePlugin_Name; }
bool RipperEQAudioProcessor::acceptsMidi() const { return false; }
bool RipperEQAudioProcessor::producesMidi() const { return false; }
bool RipperEQAudioProcessor::isMidiEffect() const { return false; }
double RipperEQAudioProcessor::getTailLengthSeconds() const { return 0.0; }

int RipperEQAudioProcessor::getNumPrograms() { return (int) getPresets().size(); }
int RipperEQAudioProcessor::getCurrentProgram()
{
    const juce::ScopedLock sl (stateLock);
    return currentPresetIndex;
}
void RipperEQAudioProcessor::setCurrentProgram (int index)
{
    const auto& presets = getPresets();
    if (index >= 0 && index < (int) presets.size())
    {
        setBandsFromUI (presets[(size_t) index].bands, index);
    }
}
const juce::String RipperEQAudioProcessor::getProgramName (int index)
{
    const auto& presets = getPresets();
    if (index >= 0 && index < (int) presets.size())
        return presets[(size_t) index].name;
    return {};
}
void RipperEQAudioProcessor::changeProgramName (int, const juce::String&) {}

void RipperEQAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    currentSampleRate = std::max (8000.0, sampleRate);
    currentBlockSize = std::max (1, samplesPerBlock);

    const int numCh = std::max (1, getTotalNumOutputChannels());
    channelChains.resize ((size_t) numCh);

    const juce::ScopedLock sl (stateLock);
    filtersDirty = true;
    rebuildFilters();
}

void RipperEQAudioProcessor::releaseResources() {}

#ifndef JucePlugin_PreferredChannelConfigurations
bool RipperEQAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    if (layouts.getMainOutputChannelSet() != juce::AudioChannelSet::mono()
     && layouts.getMainOutputChannelSet() != juce::AudioChannelSet::stereo())
        return false;

    if (layouts.getMainOutputChannelSet() != layouts.getMainInputChannelSet())
        return false;

    return true;
}
#endif

void RipperEQAudioProcessor::rebuildFilters()
{
    juce::dsp::ProcessSpec spec;
    spec.sampleRate = currentSampleRate;
    spec.maximumBlockSize = (juce::uint32) currentBlockSize;
    spec.numChannels = 1;

    for (auto& ch : channelChains)
    {
        ch.filters.clear();
        for (const auto& b : activeBands)
        {
            const float clampedFreq = juce::jlimit (minFreqHz, (float) (currentSampleRate * 0.45), b.freq);
            const float clampedQ = juce::jlimit (minQ, maxQ, b.q);
            const float gainLin = juce::Decibels::decibelsToGain (juce::jlimit (minGainDb, maxGainDb, b.gainDb));

            auto addFilter = [&] (const FilterCoeffs::Ptr& newCoeffs)
            {
                FilterBand fb;
                fb.prepare (spec);

                if (newCoeffs != nullptr)
                    *fb.coefficients = *newCoeffs;

                ch.filters.push_back (std::move (fb));
            };

            // Brickwall: art arda dizilmiş filtrelerden oluşan Butterworth kesim.
            // Her filtrenin Q değeri farklıdır; birlikte, kesim noktasında ses
            // yükseltmeden dik bir kesim yaparlar.
            if (b.type == BandType::Brickwall && ! b.disabled)
            {
                const bool isLowCut = (clampedFreq <= 500.0f);

                for (int stage = 0; stage < brickwallStages; ++stage)
                {
                    const float angle = juce::MathConstants<float>::pi * (float) (2 * stage + 1)
                                      / (float) (4 * brickwallStages);
                    const float stageQ = 1.0f / (2.0f * std::cos (angle));

                    addFilter (isLowCut ? FilterCoeffs::makeHighPass (currentSampleRate, clampedFreq, stageQ)
                                        : FilterCoeffs::makeLowPass  (currentSampleRate, clampedFreq, stageQ));
                }

                continue;
            }

            FilterCoeffs::Ptr coeffs;
            if (b.disabled)
            {
                coeffs = FilterCoeffs::makePeakFilter (currentSampleRate, clampedFreq, clampedQ, 1.0f);
            }
            else if (b.type == BandType::Peak)
            {
                coeffs = FilterCoeffs::makePeakFilter (currentSampleRate, clampedFreq, clampedQ, gainLin);
            }
            else if (b.type == BandType::LowShelf)
            {
                coeffs = FilterCoeffs::makeLowShelf (currentSampleRate, clampedFreq, clampedQ, gainLin);
            }
            else if (b.type == BandType::HighShelf)
            {
                coeffs = FilterCoeffs::makeHighShelf (currentSampleRate, clampedFreq, clampedQ, gainLin);
            }
            else if (b.type == BandType::LowPass)
            {
                coeffs = FilterCoeffs::makeLowPass (currentSampleRate, clampedFreq, clampedQ);
            }
            else if (b.type == BandType::HighPass)
            {
                coeffs = FilterCoeffs::makeHighPass (currentSampleRate, clampedFreq, clampedQ);
            }

            addFilter (coeffs);
        }
    }

    filtersDirty = false;
}

void RipperEQAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    {
        const juce::ScopedLock sl (stateLock);
        if (filtersDirty || channelChains.size() != (size_t) buffer.getNumChannels())
            rebuildFilters();

        for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
        {
            auto* data = buffer.getWritePointer (ch);
            auto& chain = channelChains[(size_t) ch];

            for (int i = 0; i < buffer.getNumSamples(); ++i)
            {
                double sample = (double) data[i];

                for (auto& fb : chain.filters)
                    sample = fb.processSample (sample);

                data[i] = (float) sample;
            }

            for (auto& fb : chain.filters)
                fb.snapToZero();
        }
    }

    const int numSamples = buffer.getNumSamples();
    const int numChannels = buffer.getNumChannels();
    for (int i = 0; i < numSamples; ++i)
    {
        float monoSample = 0.0f;
        for (int ch = 0; ch < numChannels; ++ch)
            monoSample += buffer.getSample (ch, i);
        monoSample /= (float) std::max (1, numChannels);
        pushSampleToSpectrum (monoSample);
    }
}

void RipperEQAudioProcessor::pushSampleToSpectrum (float sample)
{
    fifo[(size_t) fifoIndex++] = sample;
    if (fifoIndex == fftSize)
    {
        fifoIndex = 0;
        computeSpectrumBins();
    }
}

void RipperEQAudioProcessor::computeSpectrumBins()
{
    std::fill (fftData.begin(), fftData.end(), 0.0f);
    std::copy (fifo.begin(), fifo.end(), fftData.begin());
    window.multiplyWithWindowingTable (fftData.data(), fftSize);
    forwardFFT.performFrequencyOnlyForwardTransform (fftData.data());

    const float nyquist = (float) (currentSampleRate * 0.5);
    const juce::ScopedLock sl (stateLock);

    for (int i = 0; i < numSpectrumBins; ++i)
    {
        const float u = (float) i / (float) (numSpectrumBins - 1);
        const float hz = minFreqHz * std::pow (maxFreqHz / minFreqHz, u);
        const int binIdx = juce::jlimit (1, fftSize / 2 - 1, (int) ((hz / nyquist) * (fftSize * 0.5f)));
        const float mag = fftData[(size_t) binIdx] / (float) (fftSize * 0.25f);
        const float norm = juce::jlimit (0.0f, 1.0f, std::pow (mag, 0.45f));

        const float smooth = norm > spectrumBins[(size_t) i] ? 0.35f : 0.14f;
        spectrumBins[(size_t) i] += (norm - spectrumBins[(size_t) i]) * smooth;
    }
}

std::vector<RipperEQAudioProcessor::EQBand> RipperEQAudioProcessor::getBandsSnapshot() const
{
    const juce::ScopedLock sl (stateLock);
    return activeBands;
}

void RipperEQAudioProcessor::setBandsFromUI (const std::vector<EQBand>& newBands, int presetIndex)
{
    const juce::ScopedLock sl (stateLock);
    activeBands = newBands;
    currentPresetIndex = presetIndex;
    filtersDirty = true;
}

int RipperEQAudioProcessor::getCurrentPresetIndex() const
{
    const juce::ScopedLock sl (stateLock);
    return currentPresetIndex;
}

void RipperEQAudioProcessor::copySpectrumBins (std::array<float, numSpectrumBins>& dest) const
{
    const juce::ScopedLock sl (stateLock);
    dest = spectrumBins;
}

bool RipperEQAudioProcessor::hasEditor() const { return true; }

juce::AudioProcessorEditor* RipperEQAudioProcessor::createEditor()
{
    return new RipperEQAudioProcessorEditor (*this);
}

void RipperEQAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    const juce::ScopedLock sl (stateLock);
    juce::ValueTree state ("RipperEQState");
    state.setProperty ("presetIndex", currentPresetIndex, nullptr);
    state.setProperty ("editorWidth", editorWidth.load(), nullptr);
    state.setProperty ("editorHeight", editorHeight.load(), nullptr);

    juce::ValueTree bandsNode ("Bands");
    for (const auto& b : activeBands)
    {
        juce::ValueTree item ("Band");
        item.setProperty ("id", b.id, nullptr);
        item.setProperty ("freq", b.freq, nullptr);
        item.setProperty ("gainDb", b.gainDb, nullptr);
        item.setProperty ("q", b.q, nullptr);
        item.setProperty ("type", (int) b.type, nullptr);
        item.setProperty ("disabled", b.disabled, nullptr);
        bandsNode.appendChild (item, nullptr);
    }
    state.appendChild (bandsNode, nullptr);

    std::unique_ptr<juce::XmlElement> xml (state.createXml());
    copyXmlToBinary (*xml, destData);
}

void RipperEQAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xml (getXmlFromBinary (data, sizeInBytes));
    if (xml == nullptr) return;

    juce::ValueTree state = juce::ValueTree::fromXml (*xml);
    if (!state.isValid()) return;

    std::vector<EQBand> loaded;
    auto bandsNode = state.getChildWithName ("Bands");
    for (int i = 0; i < bandsNode.getNumChildren(); ++i)
    {
        auto item = bandsNode.getChild (i);
        EQBand b;
        b.id = item.getProperty ("id", i + 1);
        b.freq = (float) item.getProperty ("freq", 1000.0);
        b.gainDb = (float) item.getProperty ("gainDb", 0.0);
        b.q = (float) item.getProperty ("q", 1.0);
        b.type = (BandType) (int) item.getProperty ("type", 0);
        b.disabled = (bool) item.getProperty ("disabled", false);
        loaded.push_back (b);
    }

    editorWidth = (int) state.getProperty ("editorWidth", editorWidth.load());
    editorHeight = (int) state.getProperty ("editorHeight", editorHeight.load());

    const int pIdx = (int) state.getProperty ("presetIndex", 0);
    setBandsFromUI (loaded, pIdx);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new RipperEQAudioProcessor();
}
