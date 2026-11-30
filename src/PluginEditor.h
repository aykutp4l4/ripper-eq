#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include "PluginProcessor.h"
#include <array>
#include <vector>

class RipperEQAudioProcessorEditor : public juce::AudioProcessorEditor,
                                    private juce::Timer
{
public:
    explicit RipperEQAudioProcessorEditor (RipperEQAudioProcessor&);
    ~RipperEQAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    void mouseMove (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseExit (const juce::MouseEvent&) override;
    bool keyPressed (const juce::KeyPress&) override;

private:
    using BandType = RipperEQAudioProcessor::BandType;

    struct UIBand
    {
        int id = 1;
        float freq = 1000.0f;
        float gainDb = 0.0f;
        float q = 1.0f;
        BandType type = BandType::Peak;
        bool disabled = false;
        float animScale = 1.0f;
        float initialQ = 1.0f;
    };

    struct Snapshot
    {
        int presetIdx = 0;
        int nextId = 1;
        std::vector<UIBand> bands;
    };

    struct RegionDef
    {
        const char* label;
        float startHz;
        float endHz;
    };

    enum class DragMode
    {
        None,
        Creating,
        Dragging,
        Solo
    };

    RipperEQAudioProcessor& audioProcessor;

    static constexpr int topMainH = 46;
    static constexpr int bandBarH = 18;
    static constexpr int freqBarH = 18;
    static constexpr int botMainH = 26;

    static constexpr float knobR = 8.5f;
    static constexpr float actionR = 8.0f;
    static constexpr float actionOffset = 16.0f;
    static constexpr float hoverKeepRadius = 38.0f;
    static constexpr float minKnobDistance = 32.0f;
    static constexpr float centerLineHoverTol = 9.0f;
    static constexpr float edgePassRatio = 0.14f;

    // Pencere boyutu sınırları ve sağ alttaki tutamaç
    static constexpr int minEditorW = 640;
    static constexpr int minEditorH = 340;
    static constexpr int maxEditorW = 1720;
    static constexpr int maxEditorH = 1000;
    static constexpr int gripSize = 12;

    juce::ResizableCornerComponent resizeGrip { this, getConstrainer() };

    static const std::vector<RegionDef>& getRegions();

    std::vector<UIBand> bands;
    std::vector<UIBand> closingBands;
    int nextId = 1;
    int currentPresetIdx = 0;

    int hoveredId = -1;
    int activeId = -1;
    DragMode dragMode = DragMode::None;
    juce::Point<float> linePreviewPos;
    bool showLinePreview = false;

    bool presetMenuOpen = false;
    bool contextMenuOpen = false;
    int contextMenuBandId = -1;
    juce::Rectangle<float> contextMenuRect;

    std::vector<Snapshot> undoStack;
    std::vector<Snapshot> redoStack;
    bool historyCapturedForDrag = false;
    juce::Point<float> soloDragOffset;

    std::array<float, RipperEQAudioProcessor::numSpectrumBins> smoothedSpectrum {};

    void timerCallback() override;
    void syncProcessorState();
    void updateSoloState();
    void applyPreset (int idx, bool recordUndo);

    Snapshot cloneSnapshot() const;
    void restoreSnapshot (const Snapshot& snap);
    void pushUndoState();
    void performUndo();
    void performRedo();
    void removeBandWithAnimation (int bandId);

    juce::Rectangle<float> getGraphRect() const;
    juce::Rectangle<float> getPresetBtnRect() const;

    float xToFreq (float x) const;
    float freqToX (float freq) const;
    float yToGain (float y) const;
    float gainToY (float gainDb) const;

    juce::Point<float> bandPos (const UIBand& b) const;
    juce::Point<float> closePos (juce::Point<float> p) const;
    juce::Point<float> hpPos (juce::Point<float> p) const;

    int findBandIndexAt (juce::Point<float> pt, float radius) const;
    bool isTooCloseToExistingBand (juce::Point<float> pt) const;
    bool isOverCenterLine (juce::Point<float> pt) const;
    bool getEdgeZoneInfo (juce::Point<float> pt, BandType& outType, float& outGain) const;

    float getPassCurveDb (float freq, const UIBand& b, float overrideQ) const;
    float getBrickwallCurveDb (float freq, const UIBand& b, float scale) const;
    float getBandContributionDb (float freq, const UIBand& b, float scale, float overrideQ) const;
    float getCurveDb (float freq) const;
    void getSoloRangeFreqs (const UIBand& b, float& lowHz, float& highHz) const;

    void updateAnimations();
    void updateSpectrum();

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RipperEQAudioProcessorEditor)
};
