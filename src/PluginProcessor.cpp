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
    voices.reserve (reservedBands);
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
    juce::ignoreUnused (samplesPerBlock);
    currentSampleRate = std::max (8000.0, sampleRate);

    for (auto& v : voices)
        for (auto& chState : v.state)
            for (auto& st : chState)
                st = {};

    for (auto& chState : soloState)
        for (auto& st : chState)
            st = {};

    soloLowCurrent = soloLowHz.load();
    soloHighCurrent = soloHighHz.load();
    soloMix = soloOn.load() ? 1.0 : 0.0;

    for (int s = 0; s < soloStages; ++s)
    {
        const double q = butterworthQ (s, soloStages);
        soloLowCoeffs[(size_t) s] = makeSvf (Shape::HighPass, currentSampleRate, soloLowCurrent, q, 0.0);
        soloHighCoeffs[(size_t) s] = makeSvf (Shape::LowPass,  currentSampleRate, soloHighCurrent, q, 0.0);
    }

    snapToTargets = true;
    fifoIndex = 0;
    std::fill (fifo.begin(), fifo.end(), 0.0f);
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

double RipperEQAudioProcessor::butterworthQ (int stage, int numStages)
{
    const int n = std::max (1, numStages);
    const double angle = juce::MathConstants<double>::pi * (double) (2 * stage + 1) / (double) (4 * n);
    const double c = std::cos (angle);
    return 1.0 / (2.0 * std::max (0.05, c));
}

RipperEQAudioProcessor::SvfCoeffs RipperEQAudioProcessor::makeSvf (Shape shape, double sampleRate, double freq, double q, double gainDb)
{
    SvfCoeffs c;
    const double sr = std::max (8000.0, sampleRate);
    const double nyquistLimit = sr * 0.485;
    const double f = juce::jlimit ((double) minFreqHz, nyquistLimit, freq);
    const double resQ = juce::jlimit (0.1, 24.0, q);
    const double g = std::tan (juce::MathConstants<double>::pi * f / sr);

    if (shape == Shape::LowPass)
    {
        const double k = 1.0 / resQ;
        c.a1 = 1.0 / (1.0 + g * (g + k));
        c.a2 = g * c.a1;
        c.a3 = g * c.a2;
        c.m0 = 0.0;
        c.m1 = 0.0;
        c.m2 = 1.0;
        return c;
    }
    if (shape == Shape::HighPass)
    {
        const double k = 1.0 / resQ;
        c.a1 = 1.0 / (1.0 + g * (g + k));
        c.a2 = g * c.a1;
        c.a3 = g * c.a2;
        c.m0 = 1.0;
        c.m1 = -k;
        c.m2 = -1.0;
        return c;
    }

    const double A = std::pow (10.0, gainDb / 40.0);

    if (shape == Shape::Bell)
    {
        const double k = 1.0 / (resQ * A);
        c.a1 = 1.0 / (1.0 + g * (g + k));
        c.a2 = g * c.a1;
        c.a3 = g * c.a2;
        c.m0 = 1.0;
        c.m1 = k * (A * A - 1.0);
        c.m2 = 0.0;
        return c;
    }
    if (shape == Shape::LowShelf)
    {
        const double gShelf = g / std::sqrt (std::max (1e-6, A));
        const double k = 1.0 / resQ;
        c.a1 = 1.0 / (1.0 + gShelf * (gShelf + k));
        c.a2 = gShelf * c.a1;
        c.a3 = gShelf * c.a2;
        c.m0 = 1.0;
        c.m1 = k * (A * A - 1.0);
        c.m2 = A * A - 1.0;
        return c;
    }

    // HighShelf
    const double gShelf = g * std::sqrt (std::max (1e-6, A));
    const double k = 1.0 / resQ;
    c.a1 = 1.0 / (1.0 + gShelf * (gShelf + k));
    c.a2 = gShelf * c.a1;
    c.a3 = gShelf * c.a2;
    c.m0 = A * A;
    c.m1 = k * (1.0 - A * A);
    c.m2 = 1.0 - A * A;
    return c;
}

RipperEQAudioProcessor::VoiceSettings RipperEQAudioProcessor::settingsFor (const EQBand& band) const
{
    VoiceSettings vs {};
    const double nyquistLimit = currentSampleRate * 0.45;
    vs.freq = juce::jlimit ((double) minFreqHz, nyquistLimit, (double) band.freq);
    vs.q = juce::jlimit ((double) minQ, (double) maxQ, (double) band.q);
    vs.gainDb = juce::jlimit ((double) minGainDb, (double) maxGainDb, (double) band.gainDb);
    vs.numStages = 1;

    switch (band.type)
    {
        case BandType::Brickwall:
            vs.shape = (vs.freq <= 500.0) ? Shape::HighPass : Shape::LowPass;
            vs.numStages = brickwallStages;
            vs.gainDb = 0.0;
            vs.q = butterworthQ (0, brickwallStages);
            break;
        case BandType::LowPass:
            vs.shape = Shape::LowPass;
            vs.gainDb = 0.0;
            break;
        case BandType::HighPass:
            vs.shape = Shape::HighPass;
            vs.gainDb = 0.0;
            break;
        case BandType::LowShelf:
            vs.shape = Shape::LowShelf;
            break;
        case BandType::HighShelf:
            vs.shape = Shape::HighShelf;
            break;
        case BandType::Peak:
        default:
            vs.shape = Shape::Bell;
            break;
    }
    return vs;
}

void RipperEQAudioProcessor::updateVoiceCoeffs (BandVoice& voice) const
{
    const int stages = juce::jlimit (1, brickwallStages, voice.numStages);
    for (int s = 0; s < stages; ++s)
    {
        const double stageQ = (stages > 1) ? butterworthQ (s, stages) : voice.q;
        voice.coeffs[(size_t) s] = makeSvf (voice.shape, currentSampleRate, voice.freq, stageQ, voice.gainDb);
    }
}

void RipperEQAudioProcessor::jumpToTarget (BandVoice& voice, const VoiceSettings& settings) const
{
    voice.shape = settings.shape;
    voice.numStages = settings.numStages;
    voice.freq = settings.freq;
    voice.gainDb = settings.gainDb;
    voice.q = settings.q;
    voice.mix = voice.target.disabled ? 0.0 : 1.0;
    voice.present = true;
    updateVoiceCoeffs (voice);
}

void RipperEQAudioProcessor::pullBandChanges()
{
    for (auto& v : voices)
        v.present = false;

    for (const auto& b : incomingBands)
    {
        auto it = std::find_if (voices.begin(), voices.end(),
                              [&] (const BandVoice& v) { return v.present == false && v.target.id == b.id; });

        if (it == voices.end())
        {
            if ((int) voices.size() >= reservedBands)
                continue;

            BandVoice nv;
            nv.target = b;
            nv.present = true;
            nv.mix = snapToTargets ? (b.disabled ? 0.0 : 1.0) : 0.0;
            const auto vs = settingsFor (b);
            jumpToTarget (nv, vs);
            if (!snapToTargets && !b.disabled)
                nv.mix = 0.0;
            voices.push_back (nv);
        }
        else
        {
            const bool typeChanged = (it->target.type != b.type);
            it->target = b;
            it->present = true;
            const auto vs = settingsFor (b);
            if (snapToTargets || typeChanged)
                jumpToTarget (*it, vs);
        }
    }

    snapToTargets = false;
}

void RipperEQAudioProcessor::processBands (juce::AudioBuffer<float>& buffer, int start, int numSamples, int numChannels)
{
    const double dt = (double) numSamples / std::max (8000.0, currentSampleRate);
    const double paramAlpha = 1.0 - std::exp (-dt / std::max (1e-4, smoothingSeconds));
    const double mixAlpha   = 1.0 - std::exp (-dt / std::max (1e-4, fadeSeconds));

    for (auto& v : voices)
    {
        const auto vs = settingsFor (v.target);
        const bool shapeSame = (v.shape == vs.shape) && (v.numStages == vs.numStages);

        if (shapeSame)
        {
            v.freq   += (vs.freq   - v.freq)   * paramAlpha;
            v.gainDb += (vs.gainDb - v.gainDb) * paramAlpha;
            v.q      += (vs.q      - v.q)      * paramAlpha;
        }
        else
        {
            v.mix -= mixAlpha * 2.5;
            if (v.mix <= 0.0)
            {
                v.mix = 0.0;
                jumpToTarget (v, vs);
                v.mix = 0.0;
            }
        }

        const double targetMix = (v.present && !v.target.disabled) ? 1.0 : 0.0;
        v.mix += (targetMix - v.mix) * mixAlpha;

        if (v.mix <= 1e-5 && !v.present)
            continue;

        updateVoiceCoeffs (v);

        const int stages = juce::jlimit (1, brickwallStages, v.numStages);
        const double wetMix = juce::jlimit (0.0, 1.0, v.mix);
        const double dryMix = 1.0 - wetMix;

        for (int ch = 0; ch < std::min (numChannels, maxChannels); ++ch)
        {
            auto* data = buffer.getWritePointer (ch) + start;
            auto& chStates = v.state[(size_t) ch];

            for (int i = 0; i < numSamples; ++i)
            {
                const double x = (double) data[i];
                double y = x;
                for (int s = 0; s < stages; ++s)
                    y = chStates[(size_t) s].process (y, v.coeffs[(size_t) s]);

                data[i] = (float) (dryMix * x + wetMix * y);
            }
        }
    }

    voices.erase (std::remove_if (voices.begin(), voices.end(),
                                  [] (const BandVoice& v) { return !v.present && v.mix <= 1e-4; }),
                  voices.end());
}

void RipperEQAudioProcessor::processSolo (juce::AudioBuffer<float>& buffer, const float (&dry)[maxChannels][chunkSize],
                                          int start, int numSamples, int numChannels)
{
    const double dt = (double) numSamples / std::max (8000.0, currentSampleRate);
    const double paramAlpha = 1.0 - std::exp (-dt / std::max (1e-4, smoothingSeconds));
    const double mixAlpha   = 1.0 - std::exp (-dt / std::max (1e-4, fadeSeconds));

    const bool active = soloOn.load();
    const double targetLow = juce::jlimit ((double) minFreqHz, (double) maxFreqHz, (double) soloLowHz.load());
    const double targetHigh = juce::jlimit ((double) minFreqHz, (double) maxFreqHz, (double) soloHighHz.load());

    soloLowCurrent  += (targetLow  - soloLowCurrent)  * paramAlpha;
    soloHighCurrent += (targetHigh - soloHighCurrent) * paramAlpha;
    soloMix         += ((active ? 1.0 : 0.0) - soloMix) * mixAlpha;

    if (soloMix <= 1e-5)
        return;

    for (int s = 0; s < soloStages; ++s)
    {
        const double q = butterworthQ (s, soloStages);
        soloLowCoeffs[(size_t) s]  = makeSvf (Shape::HighPass, currentSampleRate, soloLowCurrent,  q, 0.0);
        soloHighCoeffs[(size_t) s] = makeSvf (Shape::LowPass,  currentSampleRate, soloHighCurrent, q, 0.0);
    }

    const bool hasLowCut  = soloLowCurrent  > (double) minFreqHz + 0.5;
    const bool hasHighCut = soloHighCurrent < (double) maxFreqHz - 5.0;
    const double sMix = juce::jlimit (0.0, 1.0, soloMix);

    for (int ch = 0; ch < std::min (numChannels, maxChannels); ++ch)
    {
        auto* wet = buffer.getWritePointer (ch) + start;
        auto& st = soloState[(size_t) ch];

        for (int i = 0; i < numSamples; ++i)
        {
            double y = (double) wet[i];
            if (hasLowCut)
                for (int s = 0; s < soloStages; ++s)
                    y = st[(size_t) s].process (y, soloLowCoeffs[(size_t) s]);

            if (hasHighCut)
                for (int s = 0; s < soloStages; ++s)
                    y = st[(size_t) (soloStages + s)].process (y, soloHighCoeffs[(size_t) s]);

            const double drySample = (double) dry[(size_t) ch][(size_t) i];
            wet[i] = (float) (drySample * (1.0 - sMix) + y * sMix);
        }
    }
}

void RipperEQAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const int totalSamples = buffer.getNumSamples();
    const int numChannels = buffer.getNumChannels();

    {
        const juce::ScopedLock sl (stateLock);
        if (bandsDirty)
        {
            incomingBands = activeBands;
            bandsDirty = false;
        }
    }

    float dryChunk[maxChannels][chunkSize] {};

    for (int pos = 0; pos < totalSamples; pos += chunkSize)
    {
        const int n = std::min (chunkSize, totalSamples - pos);
        pullBandChanges();

        for (int ch = 0; ch < std::min (numChannels, maxChannels); ++ch)
        {
            const auto* src = buffer.getReadPointer (ch) + pos;
            std::copy (src, src + n, dryChunk[(size_t) ch]);
        }

        processBands (buffer, pos, n, numChannels);
        processSolo (buffer, dryChunk, pos, n, numChannels);
    }

    for (int i = 0; i < totalSamples; ++i)
    {
        float monoSample = 0.0f;
        for (int ch = 0; ch < numChannels; ++ch)
            monoSample += buffer.getSample (ch, i);
        monoSample /= (float) std::max (1, numChannels);
        pushSampleToSpectrum (monoSample);
    }
}

void RipperEQAudioProcessor::setSolo (float lowHz, float highHz)
{
    soloLowHz.store (std::min (lowHz, highHz));
    soloHighHz.store (std::max (lowHz, highHz));
    soloOn.store (true);
}

void RipperEQAudioProcessor::clearSolo()
{
    soloOn.store (false);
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
    bandsDirty = true;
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
