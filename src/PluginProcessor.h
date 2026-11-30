#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include <vector>
#include <cmath>

enum class EqBandType
{
    Peak = 0,
    LowPass,
    HighPass,
    LowShelf,
    HighShelf
};

struct EqBand
{
    int id = 0;
    float freqHz = 1000.0f;
    float gainDb = 0.0f;
    float q = 1.0f;
    EqBandType type = EqBandType::Peak;
    bool disabled = false;
    juce::Colour colour = juce::Colours::purple;
};

struct EqPreset
{
    juce::String name;
    std::vector<EqBand> bands;
};

class RipperEQAudioProcessor : public juce::AudioProcessor
{
public:
    RipperEQAudioProcessor();
    ~RipperEQAudioProcessor() override = default;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    // Band yönetimi
    int addBandAt(float freqHz, float gainDb, float q = 1.0f, EqBandType type = EqBandType::Peak);
    void removeBandById(int bandId);
    void clearAllBands();
    void updateBand(int bandId, float freqHz, float gainDb, float q, EqBandType type, bool disabled);
    void resetBand(int bandId);
    void toggleDisableBand(int bandId);
    void setBandType(int bandId, EqBandType newType);

    std::vector<EqBand> getBandsCopy() const;
    EqBand* getBandPtr(int bandId);

    // Audition / Kulaklık modu
    void setSoloListenState(bool active, float centerFreqHz, float q);

    // Presetler
    juce::StringArray getPresetNames() const;
    int getCurrentPresetIndex() const { return currentPresetIndex; }
    void applyPreset(int index);

    // Frekans eğrisi hesabı
    float getMagnitudeDbAtFrequency(float freqHz) const;
    static juce::Colour generateDistinctDarkColour(int index);

    juce::CriticalSection& getStateLock() { return stateLock; }

private:
    using FilterBand = juce::dsp::ProcessorDuplicator<juce::dsp::IIR::Filter<float>,
                                                        juce::dsp::IIR::Coefficients<float>>;
    using BandpassFilter = juce::dsp::ProcessorDuplicator<juce::dsp::IIR::Filter<float>,
                                                          juce::dsp::IIR::Coefficients<float>>;

    void rebuildFilters();
    void buildPresets();

    double currentSampleRate = 44100.0;
    int currentBlockSize = 512;

    mutable juce::CriticalSection stateLock;
    std::vector<EqBand> bands;
    std::vector<FilterBand> bandFilters;
    int nextBandId = 1;
    int colourCursor = 0;

    bool soloActive = false;
    float soloFreqHz = 1000.0f;
    float soloQ = 1.0f;
    BandpassFilter soloFilter;

    std::vector<EqPreset> presets;
    int currentPresetIndex = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(RipperEQAudioProcessor)
};
