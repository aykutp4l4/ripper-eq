#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include "PluginProcessor.h"

class RipperEQEditor : public juce::AudioProcessorEditor,
                       private juce::Timer
{
public:
    explicit RipperEQEditor(RipperEQProcessor&);
    ~RipperEQEditor() override = default;

    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    void timerCallback() override;
    float freqToX(float freq, float width) const;
    float xToFreq(float x, float width) const;
    float gainToY(float gain, float height) const;
    float yToGain(float y, float height) const;
    int findBandAt(float x, float y, float width, float height) const;

    RipperEQProcessor& audioProcessor;
    int selectedBand = 0;
    int draggingBand = -1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(RipperEQEditor)
};
