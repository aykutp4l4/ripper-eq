#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"

class RipperEQAudioProcessorEditor : public juce::AudioProcessorEditor,
                                    private juce::Timer
{
public:
    explicit RipperEQAudioProcessorEditor(RipperEQAudioProcessor&);
    ~RipperEQAudioProcessorEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;

    void mouseMove(const juce::MouseEvent&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    enum class DragMode
    {
        None = 0,
        CreatingBand,
        DraggingBand,
        SoloScrubbing
    };

    enum class ContextMenuAction
    {
        None = 0,
        Reset,
        Disable,
        LowPass,
        HighPass,
        LowShelf,
        HighShelf
    };

    void timerCallback() override;

    // Koordinat dönüşümleri
    juce::Rectangle<float> getGraphBounds() const;
    juce::Rectangle<float> getTopMainBarBounds() const;
    juce::Rectangle<float> getBandLabelBarBounds() const;
    juce::Rectangle<float> getFreqScaleBarBounds() const;
    juce::Rectangle<float> getBottomMainBarBounds() const;

    float xToFreq(float x) const;
    float freqToX(float freqHz) const;
    float yToGain(float y) const;
    float gainToY(float gainDb) const;

    int findBandAt(juce::Point<float> pt, float hitRadius = 15.0f) const;
    juce::Point<float> getBandScreenPos(const EqBand& b) const;

    // Hover ikon daireleri (sağ üst çapraz çarpı, sol alt çapraz kulaklık)
    juce::Point<float> getCloseIconCenter(juce::Point<float> knobPos) const;
    juce::Point<float> getHeadphoneIconCenter(juce::Point<float> knobPos) const;

    // Sağ tık menüsü yardımcıları
    void openContextMenuAt(int bandId, juce::Point<float> screenPt);
    juce::Rectangle<float> getContextMenuBounds() const;
    ContextMenuAction getContextMenuActionAt(juce::Point<float> pt) const;
    void executeContextMenuAction(ContextMenuAction action);

    // Preset menüsü yardımcıları
    juce::Rectangle<float> getPresetButtonBounds() const;
    void showPresetPopupMenu();

    RipperEQAudioProcessor& audioProcessor;

    int hoveredBandId = -1;
    bool hoverOverClose = false;
    bool hoverOverHeadphone = false;

    int activeBandId = -1;
    DragMode dragMode = DragMode::None;
    juce::Point<float> dragStartPt;
    float dragStartFreq = 1000.0f;
    float dragStartGain = 0.0f;
    float dragStartQ = 1.0f;

    bool contextMenuOpen = false;
    int contextMenuBandId = -1;
    juce::Point<float> contextMenuOrigin;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(RipperEQAudioProcessorEditor)
};
