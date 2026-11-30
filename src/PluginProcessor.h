#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>
#include <array>
#include <atomic>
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
    static constexpr float brickwallQ = 11.5f;   // sadece arayüz kaydı için, sesi etkilemez
    static constexpr int brickwallStages = 8;    // art arda filtre sayısı (yaklaşık 96 dB/oktav)

    // Kulaklık (solo): açıkken sadece lowHz - highHz arasındaki ses duyulur.
    // lowHz = minFreqHz ise alt sınır yoktur, highHz = maxFreqHz ise üst sınır yoktur.
    void setSolo (float lowHz, float highHz);
    void clearSolo();

    // Pencere boyutu: pencere kapatılıp açılınca hatırlanır
    std::atomic<int> editorWidth { 860 };
    std::atomic<int> editorHeight { 440 };

    std::vector<EQBand> getBandsSnapshot() const;
    void setBandsFromUI (const std::vector<EQBand>& newBands, int presetIndex);
    int getCurrentPresetIndex() const;
    static const std::vector<PresetDef>& getPresets();
    void copySpectrumBins (std::array<float, numSpectrumBins>& dest) const;

private:
    //==========================================================================
    // Filtre: "State Variable Filter" (Andrew Simper / Cytomic tasarımı).
    // Ses çalarken ayarı değişse de patlama yapmaz. Hesaplar double yapılır,
    // çünkü dik filtreler düşük frekanslarda float ile yeterince hassas değildir.
    enum class Shape { Bell, LowShelf, HighShelf, LowPass, HighPass };

    struct SvfCoeffs
    {
        double a1 = 0.0, a2 = 0.0, a3 = 0.0;
        double m0 = 1.0, m1 = 0.0, m2 = 0.0;
    };

    struct SvfState
    {
        double ic1 = 0.0, ic2 = 0.0;

        double process (double x, const SvfCoeffs& c) noexcept
        {
            const double v3 = x - ic2;
            const double v1 = c.a1 * ic1 + c.a2 * v3;
            const double v2 = ic2 + c.a2 * ic1 + c.a3 * v3;
            ic1 = 2.0 * v1 - ic1;
            ic2 = 2.0 * v2 - ic2;
            return c.m0 * x + c.m1 * v1 + c.m2 * v2;
        }
    };

    static constexpr int maxChannels = 2;        // mono veya stereo
    static constexpr int chunkSize = 32;         // ayarlar her 32 örnekte bir güncellenir
    static constexpr int reservedBands = 128;    // ses çalarken bellek ayırmamak için
    static constexpr int soloStages = 4;         // solo: her kenarda yaklaşık 48 dB/oktav
    static constexpr double smoothingSeconds = 0.02;  // knob değişiminin yumuşama süresi
    static constexpr double fadeSeconds = 0.02;       // ekleme/silme/tip değişimi geçiş süresi

    // Sesin içinde çalışan tek bir bant
    struct BandVoice
    {
        EQBand target;                  // arayüzden gelen son ayar
        bool present = true;            // false: silindi, sesi yavaşça kapanıyor
        double mix = 0.0;               // 0: etkisiz, 1: tam etkili
        Shape shape = Shape::Bell;
        int numStages = 1;
        double freq = 1000.0, gainDb = 0.0, q = 1.0;   // şu an uygulanan değerler
        std::array<SvfCoeffs, brickwallStages> coeffs {};
        std::array<std::array<SvfState, brickwallStages>, maxChannels> state {};
    };

    struct VoiceSettings
    {
        Shape shape;
        int numStages;
        double freq, gainDb, q;
    };

    static SvfCoeffs makeSvf (Shape shape, double sampleRate, double freq, double q, double gainDb);
    static double butterworthQ (int stage, int numStages);

    VoiceSettings settingsFor (const EQBand& band) const;
    void updateVoiceCoeffs (BandVoice& voice) const;
    void jumpToTarget (BandVoice& voice, const VoiceSettings& settings) const;
    void pullBandChanges();
    void processBands (juce::AudioBuffer<float>& buffer, int start, int numSamples, int numChannels);
    void processSolo (juce::AudioBuffer<float>& buffer, const float (&dry)[maxChannels][chunkSize],
                      int start, int numSamples, int numChannels);
    //==========================================================================

    mutable juce::CriticalSection stateLock;
    double currentSampleRate = 44100.0;
    int currentPresetIndex = 0;
    std::vector<EQBand> activeBands;     // stateLock ile korunur
    bool bandsDirty = true;              // stateLock ile korunur

    // Aşağıdakileri sadece ses iş parçacığı kullanır
    std::vector<EQBand> incomingBands;
    std::vector<BandVoice> voices;
    bool snapToTargets = true;           // ilk açılışta geçiş yapmadan ayarla

    // Solo: arayüz yazar, ses iş parçacığı okur
    std::atomic<bool> soloOn { false };
    std::atomic<float> soloLowHz { minFreqHz };
    std::atomic<float> soloHighHz { maxFreqHz };

    double soloMix = 0.0;
    double soloLowCurrent = minFreqHz;
    double soloHighCurrent = maxFreqHz;
    std::array<SvfCoeffs, soloStages> soloLowCoeffs {};    // alt sınırın altını keser
    std::array<SvfCoeffs, soloStages> soloHighCoeffs {};   // üst sınırın üstünü keser
    std::array<std::array<SvfState, soloStages * 2>, maxChannels> soloState {};

    // Basit FFT / spektrum tamponu
    static constexpr int fftOrder = 11; // 2048
    static constexpr int fftSize = 1 << fftOrder;
    juce::dsp::FFT forwardFFT { fftOrder };
    juce::dsp::WindowingFunction<float> window { fftSize, juce::dsp::WindowingFunction<float>::hann };
    std::array<float, fftSize> fifo {};
    std::array<float, fftSize * 2> fftData {};
    int fifoIndex = 0;
    std::array<float, numSpectrumBins> spectrumBins {};

    void pushSampleToSpectrum (float sample);
    void computeSpectrumBins();

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RipperEQAudioProcessor)
};
