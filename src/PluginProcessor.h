#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>
#include <array>
#include <vector>

class RipperEQAudioProcessor : public juce::AudioProcessor
{
public:
    enum class BandType
    {
        Peak,
        LowPass,
        HighPass,
        LowShelf,
        HighShelf,
        Brickwall
    };

    struct EQBand
    {
        int id = 1;
        float freq = 1000.0f;
        float gainDb = 0.0f;
        float q = 1.0f;
        BandType type = BandType::Peak;
        bool disabled = false;
    };

    struct PresetDef
    {
        const char* name;
        std::vector<EQBand> bands;
    };

    RipperEQAudioProcessor();
    ~RipperEQAudioProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;

   #ifndef JucePlugin_PreferredChannelConfigurations
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
   #endif

    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override;

    const juce::String getName() const override;

    bool acceptsMidi() const override;
    bool producesMidi() const override;
    bool isMidiEffect() const override;
    double getTailLengthSeconds() const override;

    int getNumPrograms() override;
    int getCurrentProgram() override;
    void setCurrentProgram (int index) override;
    const juce::String getProgramName (int index) override;
    void changeProgramName (int index, const juce::String& newName) override;

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    // UI ve DSP paylaşımı
    static constexpr int numSpectrumBins = 140;
    static constexpr float minFreqHz = 20.0f;
    static constexpr float maxFreqHz = 20000.0f;
    static constexpr float minGainDb = -18.0f;
    static constexpr float maxGainDb = 18.0f;
    static constexpr float minQ = 0.55f;
    static constexpr float maxQ = 12.0f;
    static constexpr float defaultPassQ = 0.85f;
    static constexpr float brickwallQ = 11.5f;

    std::vector<EQBand> getBandsSnapshot() const;
    void setBandsFromUI (const std::vector<EQBand>& newBands, int presetIndex);
    int getCurrentPresetIndex() const;
    static const std::vector<PresetDef>& getPresets();
    void copySpectrumBins (std::array<float, numSpectrumBins>& dest) const;

private:
    using FilterBand = juce::dsp::IIR::Filter<float>;
    using FilterCoeffs = juce::dsp::IIR::Coefficients<float>;

    struct ChannelChain
    {
        std::vector<FilterBand> filters;
    };

    mutable juce::CriticalSection stateLock;
    double currentSampleRate = 44100.0;
    int currentBlockSize = 512;
    int currentPresetIndex = 0;
    std::vector<EQBand> activeBands;
    bool filtersDirty = true;

    std::vector<ChannelChain> channelChains;

    // Basit FFT / spektrum tamponu
    static constexpr int fftOrder = 11; // 2048
    static constexpr int fftSize = 1 << fftOrder;
    juce::dsp::FFT forwardFFT { fftOrder };
    juce::dsp::WindowingFunction<float> window { fftSize, juce::dsp::WindowingFunction<float>::hann };
    std::array<float, fftSize> fifo {};
    std::array<float, fftSize * 2> fftData {};
    int fifoIndex = 0;
    std::array<float, numSpectrumBins> spectrumBins {};

    void rebuildFilters();
    void pushSampleToSpectrum (float sample);
    void computeSpectrumBins();

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RipperEQAudioProcessor)
};
