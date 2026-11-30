#include "PluginProcessor.h"
#include "PluginEditor.h"

RipperEQAudioProcessor::RipperEQAudioProcessor()
    : AudioProcessor(BusesProperties()
                     .withInput("Input", juce::AudioChannelSet::stereo(), true)
                     .withOutput("Output", juce::AudioChannelSet::stereo(), true))
{
    buildPresets();
    applyPreset(0);
}

void RipperEQAudioProcessor::buildPresets()
{
    presets.clear();

    // 0: Default (Tamamen flat, hiç knob yok)
    {
        EqPreset p;
        p.name = "Default";
        presets.push_back(p);
    }

    // 1: Kick
    {
        EqPreset p;
        p.name = "Kick";
        p.bands.push_back({ 0, 32.0f, 0.0f, 0.75f, EqBandType::HighPass, false, generateDistinctDarkColour(0) });
        p.bands.push_back({ 0, 58.0f, 4.5f, 1.30f, EqBandType::Peak, false, generateDistinctDarkColour(1) });
        p.bands.push_back({ 0, 340.0f, -3.5f, 1.60f, EqBandType::Peak, false, generateDistinctDarkColour(2) });
        p.bands.push_back({ 0, 3600.0f, 2.5f, 1.10f, EqBandType::Peak, false, generateDistinctDarkColour(3) });
        presets.push_back(p);
    }

    // 2: Snare
    {
        EqPreset p;
        p.name = "Snare";
        p.bands.push_back({ 0, 95.0f, 0.0f, 0.75f, EqBandType::HighPass, false, generateDistinctDarkColour(0) });
        p.bands.push_back({ 0, 185.0f, 3.8f, 1.35f, EqBandType::Peak, false, generateDistinctDarkColour(1) });
        p.bands.push_back({ 0, 520.0f, -2.8f, 1.70f, EqBandType::Peak, false, generateDistinctDarkColour(2) });
        p.bands.push_back({ 0, 5400.0f, 3.5f, 1.15f, EqBandType::HighShelf, false, generateDistinctDarkColour(3) });
        presets.push_back(p);
    }

    // 3: Synth
    {
        EqPreset p;
        p.name = "Synth";
        p.bands.push_back({ 0, 45.0f, 0.0f, 0.71f, EqBandType::HighPass, false, generateDistinctDarkColour(0) });
        p.bands.push_back({ 0, 260.0f, -2.2f, 1.40f, EqBandType::Peak, false, generateDistinctDarkColour(1) });
        p.bands.push_back({ 0, 1800.0f, 2.6f, 1.20f, EqBandType::Peak, false, generateDistinctDarkColour(2) });
        p.bands.push_back({ 0, 9500.0f, 3.0f, 0.90f, EqBandType::HighShelf, false, generateDistinctDarkColour(3) });
        presets.push_back(p);
    }

    // 4: Vocal
    {
        EqPreset p;
        p.name = "Vocal";
        p.bands.push_back({ 0, 85.0f, 0.0f, 0.71f, EqBandType::HighPass, false, generateDistinctDarkColour(0) });
        p.bands.push_back({ 0, 220.0f, -2.5f, 1.50f, EqBandType::Peak, false, generateDistinctDarkColour(1) });
        p.bands.push_back({ 0, 3200.0f, 2.8f, 1.25f, EqBandType::Peak, false, generateDistinctDarkColour(2) });
        p.bands.push_back({ 0, 11000.0f, 3.2f, 0.85f, EqBandType::HighShelf, false, generateDistinctDarkColour(3) });
        presets.push_back(p);
    }
}

juce::StringArray RipperEQAudioProcessor::getPresetNames() const
{
    juce::StringArray names;
    for (const auto& p : presets)
        names.add(p.name);
    return names;
}

void RipperEQAudioProcessor::applyPreset(int index)
{
    const juce::ScopedLock sl(stateLock);
    if (index < 0 || index >= static_cast<int>(presets.size()))
        return;

    currentPresetIndex = index;
    bands.clear();
    nextBandId = 1;
    colourCursor = 0;

    for (const auto& src : presets[static_cast<size_t>(index)].bands)
    {
        EqBand b = src;
        b.id = nextBandId++;
        b.colour = generateDistinctDarkColour(colourCursor++);
        bands.push_back(b);
    }

    rebuildFilters();
}

juce::Colour RipperEQAudioProcessor::generateDistinctDarkColour(int index)
{
    // Gökkuşağı tonlarını altın açı (137.5°) ile döndürerek koyu ve doygun renkler üretir
    const float hue = std::fmod(index * 0.381966f, 1.0f);
    const float saturation = 0.88f;
    const float brightness = 0.42f;
    return juce::Colour::fromHSV(hue, saturation, brightness, 1.0f);
}

int RipperEQAudioProcessor::addBandAt(float freqHz, float gainDb, float q, EqBandType type)
{
    const juce::ScopedLock sl(stateLock);

    EqBand b;
    b.id = nextBandId++;
    b.freqHz = juce::jlimit(20.0f, 20000.0f, freqHz);
    b.gainDb = juce::jlimit(-18.0f, 18.0f, gainDb);
    b.q = juce::jlimit(0.2f, 12.0f, q);
    b.type = type;
    b.disabled = false;
    b.colour = generateDistinctDarkColour(colourCursor++);

    bands.push_back(b);
    rebuildFilters();
    return b.id;
}

void RipperEQAudioProcessor::removeBandById(int bandId)
{
    const juce::ScopedLock sl(stateLock);
    bands.erase(std::remove_if(bands.begin(), bands.end(),
                               [bandId](const EqBand& b) { return b.id == bandId; }),
                bands.end());
    rebuildFilters();
}

void RipperEQAudioProcessor::clearAllBands()
{
    const juce::ScopedLock sl(stateLock);
    bands.clear();
    rebuildFilters();
}

void RipperEQAudioProcessor::updateBand(int bandId, float freqHz, float gainDb, float q, EqBandType type, bool disabled)
{
    const juce::ScopedLock sl(stateLock);
    for (auto& b : bands)
    {
        if (b.id == bandId)
        {
            b.freqHz = juce::jlimit(20.0f, 20000.0f, freqHz);
            b.gainDb = juce::jlimit(-18.0f, 18.0f, gainDb);
            b.q = juce::jlimit(0.2f, 12.0f, q);
            b.type = type;
            b.disabled = disabled;
            rebuildFilters();
            break;
        }
    }
}

void RipperEQAudioProcessor::resetBand(int bandId)
{
    const juce::ScopedLock sl(stateLock);
    for (auto& b : bands)
    {
        if (b.id == bandId)
        {
            b.gainDb = 0.0f;
            b.q = 1.0f;
            b.disabled = false;
            rebuildFilters();
            break;
        }
    }
}

void RipperEQAudioProcessor::toggleDisableBand(int bandId)
{
    const juce::ScopedLock sl(stateLock);
    for (auto& b : bands)
    {
        if (b.id == bandId)
        {
            b.disabled = !b.disabled;
            rebuildFilters();
            break;
        }
    }
}

void RipperEQAudioProcessor::setBandType(int bandId, EqBandType newType)
{
    const juce::ScopedLock sl(stateLock);
    for (auto& b : bands)
    {
        if (b.id == bandId)
        {
            b.type = newType;
            b.disabled = false;
            rebuildFilters();
            break;
        }
    }
}

std::vector<EqBand> RipperEQAudioProcessor::getBandsCopy() const
{
    const juce::ScopedLock sl(stateLock);
    return bands;
}

EqBand* RipperEQAudioProcessor::getBandPtr(int bandId)
{
    for (auto& b : bands)
        if (b.id == bandId)
            return &b;
    return nullptr;
}

void RipperEQAudioProcessor::setSoloListenState(bool active, float centerFreqHz, float q)
{
    const juce::ScopedLock sl(stateLock);
    soloActive = active;
    soloFreqHz = juce::jlimit(20.0f, 20000.0f, centerFreqHz);
    soloQ = juce::jlimit(0.2f, 12.0f, q);

    if (soloActive && currentSampleRate > 0.0)
    {
        auto coeffs = juce::dsp::IIR::Coefficients<float>::makeBandPass(currentSampleRate, soloFreqHz, soloQ);
        *soloFilter.state = *coeffs;
    }
}

float RipperEQAudioProcessor::getMagnitudeDbAtFrequency(float freqHz) const
{
    const juce::ScopedLock sl(stateLock);
    if (currentSampleRate <= 0.0 || bands.empty())
        return 0.0f;

    double totalMag = 1.0;
    for (const auto& b : bands)
    {
        if (b.disabled)
            continue;

        juce::dsp::IIR::Coefficients<float>::Ptr coeffs;
        switch (b.type)
        {
            case EqBandType::Peak:
                coeffs = juce::dsp::IIR::Coefficients<float>::makePeakFilter(
                    currentSampleRate, b.freqHz, b.q, juce::Decibels::decibelsToGain(b.gainDb));
                break;
            case EqBandType::LowPass:
                coeffs = juce::dsp::IIR::Coefficients<float>::makeLowPass(
                    currentSampleRate, b.freqHz, b.q);
                break;
            case EqBandType::HighPass:
                coeffs = juce::dsp::IIR::Coefficients<float>::makeHighPass(
                    currentSampleRate, b.freqHz, b.q);
                break;
            case EqBandType::LowShelf:
                coeffs = juce::dsp::IIR::Coefficients<float>::makeLowShelf(
                    currentSampleRate, b.freqHz, b.q, juce::Decibels::decibelsToGain(b.gainDb));
                break;
            case EqBandType::HighShelf:
                coeffs = juce::dsp::IIR::Coefficients<float>::makeHighShelf(
                    currentSampleRate, b.freqHz, b.q, juce::Decibels::decibelsToGain(b.gainDb));
                break;
        }

        if (coeffs != nullptr)
            totalMag *= coeffs->getMagnitudeForFrequency(static_cast<double>(freqHz), currentSampleRate);
    }

    return juce::Decibels::gainToDecibels(totalMag, -60.0);
}

void RipperEQAudioProcessor::rebuildFilters()
{
    bandFilters.clear();
    if (currentSampleRate <= 0.0)
        return;

    juce::dsp::ProcessSpec spec { currentSampleRate, static_cast<juce::uint32>(currentBlockSize),
                                  static_cast<juce::uint32>(getTotalNumOutputChannels()) };

    for (const auto& b : bands)
    {
        FilterBand fb;
        fb.prepare(spec);
        fb.reset();

        juce::dsp::IIR::Coefficients<float>::Ptr coeffs;
        switch (b.type)
        {
            case EqBandType::Peak:
                coeffs = juce::dsp::IIR::Coefficients<float>::makePeakFilter(
                    currentSampleRate, b.freqHz, b.q, juce::Decibels::decibelsToGain(b.gainDb));
                break;
            case EqBandType::LowPass:
                coeffs = juce::dsp::IIR::Coefficients<float>::makeLowPass(
                    currentSampleRate, b.freqHz, b.q);
                break;
            case EqBandType::HighPass:
                coeffs = juce::dsp::IIR::Coefficients<float>::makeHighPass(
                    currentSampleRate, b.freqHz, b.q);
                break;
            case EqBandType::LowShelf:
                coeffs = juce::dsp::IIR::Coefficients<float>::makeLowShelf(
                    currentSampleRate, b.freqHz, b.q, juce::Decibels::decibelsToGain(b.gainDb));
                break;
            case EqBandType::HighShelf:
                coeffs = juce::dsp::IIR::Coefficients<float>::makeHighShelf(
                    currentSampleRate, b.freqHz, b.q, juce::Decibels::decibelsToGain(b.gainDb));
                break;
        }

        if (coeffs != nullptr)
            *fb.state = *coeffs;

        bandFilters.push_back(std::move(fb));
    }
}

bool RipperEQAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    if (layouts.getMainOutputChannelSet() != juce::AudioChannelSet::mono()
        && layouts.getMainOutputChannelSet() != juce::AudioChannelSet::stereo())
        return false;

    return layouts.getMainOutputChannelSet() == layouts.getMainInputChannelSet();
}

void RipperEQAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    currentSampleRate = sampleRate;
    currentBlockSize = samplesPerBlock;

    juce::dsp::ProcessSpec spec { sampleRate, static_cast<juce::uint32>(samplesPerBlock),
                                  static_cast<juce::uint32>(getTotalNumOutputChannels()) };

    soloFilter.prepare(spec);
    soloFilter.reset();
    if (soloActive)
    {
        auto coeffs = juce::dsp::IIR::Coefficients<float>::makeBandPass(currentSampleRate, soloFreqHz, soloQ);
        *soloFilter.state = *coeffs;
    }

    const juce::ScopedLock sl(stateLock);
    rebuildFilters();
}

void RipperEQAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const int totalNumInputChannels  = getTotalNumInputChannels();
    const int totalNumOutputChannels = getTotalNumOutputChannels();

    for (int i = totalNumInputChannels; i < totalNumOutputChannels; ++i)
        buffer.clear(i, 0, buffer.getNumSamples());

    if (buffer.getNumSamples() == 0)
        return;

    juce::dsp::AudioBlock<float> block(buffer);
    juce::dsp::ProcessContextReplacing<float> context(block);

    {
        const juce::ScopedLock sl(stateLock);
        for (size_t i = 0; i < bands.size() && i < bandFilters.size(); ++i)
        {
            if (!bands[i].disabled)
                bandFilters[i].process(context);
        }

        if (soloActive)
            soloFilter.process(context);
    }
}

void RipperEQAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    const juce::ScopedLock sl(stateLock);
    juce::ValueTree state("RipperEQState");
    state.setProperty("presetIndex", currentPresetIndex, nullptr);
    state.setProperty("colourCursor", colourCursor, nullptr);

    juce::ValueTree bandsTree("Bands");
    for (const auto& b : bands)
    {
        juce::ValueTree bt("Band");
        bt.setProperty("id", b.id, nullptr);
        bt.setProperty("freq", b.freqHz, nullptr);
        bt.setProperty("gain", b.gainDb, nullptr);
        bt.setProperty("q", b.q, nullptr);
        bt.setProperty("type", static_cast<int>(b.type), nullptr);
        bt.setProperty("disabled", b.disabled, nullptr);
        bt.setProperty("colour", b.colour.toString(), nullptr);
        bandsTree.appendChild(bt, nullptr);
    }
    state.appendChild(bandsTree, nullptr);

    juce::MemoryOutputStream mos(destData, true);
    state.writeToStream(mos);
}

void RipperEQAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    auto tree = juce::ValueTree::readFromData(data, static_cast<size_t>(sizeInBytes));
    if (!tree.isValid())
        return;

    const juce::ScopedLock sl(stateLock);
    currentPresetIndex = tree.getProperty("presetIndex", 0);
    colourCursor = tree.getProperty("colourCursor", 0);
    bands.clear();

    auto bandsTree = tree.getChildWithName("Bands");
    int maxId = 0;
    for (int i = 0; i < bandsTree.getNumChildren(); ++i)
    {
        auto bt = bandsTree.getChild(i);
        EqBand b;
        b.id = bt.getProperty("id", i + 1);
        maxId = juce::jmax(maxId, b.id);
        b.freqHz = bt.getProperty("freq", 1000.0f);
        b.gainDb = bt.getProperty("gain", 0.0f);
        b.q = bt.getProperty("q", 1.0f);
        b.type = static_cast<EqBandType>(static_cast<int>(bt.getProperty("type", 0)));
        b.disabled = bt.getProperty("disabled", false);
        b.colour = juce::Colour::fromString(bt.getProperty("colour", "ff4b0082").toString());
        bands.push_back(b);
    }
    nextBandId = maxId + 1;
    rebuildFilters();
}

juce::AudioProcessorEditor* RipperEQAudioProcessor::createEditor()
{
    return new RipperEQAudioProcessorEditor(*this);
}
