#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <cmath>

RipperEQEditor::RipperEQEditor(RipperEQProcessor& p)
    : AudioProcessorEditor(&p), audioProcessor(p)
{
    setSize(820, 440);
    setResizable(true, true);
    startTimerHz(30);
}

void RipperEQEditor::resized()
{
}

void RipperEQEditor::timerCallback()
{
    repaint();
}

float RipperEQEditor::freqToX(float freq, float width) const
{
    const float minLog = std::log10(20.0f);
    const float maxLog = std::log10(20000.0f);
    float clamped = juce::jlimit(20.0f, 20000.0f, freq);
    return ((std::log10(clamped) - minLog) / (maxLog - minLog)) * width;
}

float RipperEQEditor::xToFreq(float x, float width) const
{
    const float minLog = std::log10(20.0f);
    const float maxLog = std::log10(20000.0f);
    float ratio = juce::jlimit(0.0f, 1.0f, x / juce::jmax(1.0f, width));
    return std::pow(10.0f, minLog + ratio * (maxLog - minLog));
}

float RipperEQEditor::gainToY(float gain, float height) const
{
    const float maxDb = 18.0f;
    return height * 0.5f - (gain / maxDb) * (height * 0.5f);
}

float RipperEQEditor::yToGain(float y, float height) const
{
    const float maxDb = 18.0f;
    float g = ((height * 0.5f - y) / (height * 0.5f)) * maxDb;
    return juce::jlimit(-18.0f, 18.0f, g);
}

int RipperEQEditor::findBandAt(float x, float y, float width, float height) const
{
    for (int i = 3; i >= 0; --i)
    {
        auto idx = juce::String(i + 1);
        float freq = audioProcessor.apvts.getRawParameterValue("freq" + idx)->load();
        float gain = audioProcessor.apvts.getRawParameterValue("gain" + idx)->load();
        float bx = freqToX(freq, width);
        float by = gainToY(gain, height);
        if (std::hypot(bx - x, by - y) <= 18.0f)
            return i;
    }
    return -1;
}

void RipperEQEditor::paint(juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();
    float w = bounds.getWidth();
    float h = bounds.getHeight();

    // Mat siyah zemin
    g.fillAll(juce::Colour(0xff0d0d10));

    // Izgara çizgileri
    g.setColour(juce::Colour(0xff191920));
    const float freqs[] = { 30.0f, 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f, 16000.0f };
    for (float f : freqs)
    {
        float x = freqToX(f, w);
        g.drawVerticalLine(static_cast<int>(x), 52.0f, h - 42.0f);
    }

    const float dbs[] = { -12.0f, -6.0f, 0.0f, 6.0f, 12.0f };
    for (float db : dbs)
    {
        float y = gainToY(db, h);
        g.setColour(db == 0.0f ? juce::Colour(0xff252530) : juce::Colour(0xff16161c));
        g.drawHorizontalLine(static_cast<int>(y), 0.0f, w);
    }

    // EQ eğrisi
    juce::Path curve;
    for (float x = 0.0f; x <= w; x += 4.0f)
    {
        float f = xToFreq(x, w);
        float totalGain = 0.0f;
        for (int i = 0; i < 4; ++i)
        {
            auto idx = juce::String(i + 1);
            float bFreq = audioProcessor.apvts.getRawParameterValue("freq" + idx)->load();
            float bGain = audioProcessor.apvts.getRawParameterValue("gain" + idx)->load();
            float bQ    = audioProcessor.apvts.getRawParameterValue("q" + idx)->load();
            float oct   = std::log2(f / juce::jmax(20.0f, bFreq));
            float bw    = 1.0f / juce::jmax(0.25f, bQ);

            if (i < 3)
                totalGain += bGain * std::exp(-(oct * oct) / (2.0f * bw * bw * 0.45f));
            else
                totalGain += bGain / (1.0f + std::exp(-oct * 3.5f * bQ));
        }
        float y = gainToY(totalGain, h);
        if (x == 0.0f) curve.startNewSubPath(x, y);
        else curve.lineTo(x, y);
    }

    g.setColour(juce::Colour(0xff8d72b0));
    g.strokePath(curve, juce::PathStrokeType(2.0f));

    // Bant düğümleri
    for (int i = 0; i < 4; ++i)
    {
        auto idx = juce::String(i + 1);
        float freq = audioProcessor.apvts.getRawParameterValue("freq" + idx)->load();
        float gain = audioProcessor.apvts.getRawParameterValue("gain" + idx)->load();
        bool  dyn  = audioProcessor.apvts.getRawParameterValue("dyn" + idx)->load() > 0.5f;

        float bx = freqToX(freq, w);
        float by = gainToY(gain, h);
        bool isSel = (i == selectedBand);

        if (dyn)
        {
            g.setColour(juce::Colour(0x559b80bf));
            g.drawEllipse(bx - 11.0f, by - 11.0f, 22.0f, 22.0f, 1.2f);
        }

        g.setColour(isSel ? juce::Colour(0xffd8c8ec) : juce::Colour(0xff725694));
        g.fillEllipse(bx - 6.0f, by - 6.0f, 12.0f, 12.0f);
    }

    // Üst bar ve sol üst beyaz "Ripper EQ" başlığı
    g.setColour(juce::Colour(0xff131317));
    g.fillRect(0.0f, 0.0f, w, 46.0f);

    g.setColour(juce::Colours::white);
    g.setFont(juce::FontOptions(18.0f, juce::Font::bold));
    g.drawText("Ripper EQ", 16, 8, 180, 30, juce::Justification::centredLeft);

    g.setColour(juce::Colour(0xff7c6896));
    g.setFont(juce::FontOptions(11.0f));
    g.drawText("RIP MUSIC COMMUNITY", 118, 12, 220, 24, juce::Justification::centredLeft);

    // Alt bilgi şeridi
    g.setColour(juce::Colour(0xff131317));
    g.fillRect(0.0f, h - 36.0f, w, 36.0f);

    auto selIdx = juce::String(selectedBand + 1);
    float sFreq = audioProcessor.apvts.getRawParameterValue("freq" + selIdx)->load();
    float sGain = audioProcessor.apvts.getRawParameterValue("gain" + selIdx)->load();
    float sQ    = audioProcessor.apvts.getRawParameterValue("q" + selIdx)->load();
    bool  sDyn  = audioProcessor.apvts.getRawParameterValue("dyn" + selIdx)->load() > 0.5f;

    juce::String info = "Bant #" + selIdx
                      + "   |   " + (sFreq >= 1000.0f ? juce::String(sFreq / 1000.0f, 2) + " kHz" : juce::String(static_cast<int>(sFreq)) + " Hz")
                      + "   |   " + (sGain >= 0.0f ? "+" : "") + juce::String(sGain, 1) + " dB"
                      + "   |   Q: " + juce::String(sQ, 2)
                      + "   |   DYN: " + (sDyn ? "ON" : "OFF");

    g.setColour(juce::Colour(0xffd4d4d8));
    g.setFont(juce::FontOptions(12.0f));
    g.drawText(info, 16, static_cast<int>(h) - 32, static_cast<int>(w) - 32, 28, juce::Justification::centredLeft);
}

void RipperEQEditor::mouseDown(const juce::MouseEvent& e)
{
    auto bounds = getLocalBounds().toFloat();
    int hit = findBandAt(e.position.x, e.position.y, bounds.getWidth(), bounds.getHeight());
    if (hit >= 0)
    {
        selectedBand = hit;
        draggingBand = hit;
        if (e.mods.isRightButtonDown())
        {
            auto idx = juce::String(hit + 1);
            if (auto* p = audioProcessor.apvts.getParameter("dyn" + idx))
            {
                bool cur = p->getValue() > 0.5f;
                p->setValueNotifyingHost(cur ? 0.0f : 1.0f);
            }
        }
    }
    repaint();
}

void RipperEQEditor::mouseDrag(const juce::MouseEvent& e)
{
    if (draggingBand < 0) return;
    auto bounds = getLocalBounds().toFloat();
    auto idx = juce::String(draggingBand + 1);

    float newFreq = xToFreq(e.position.x, bounds.getWidth());
    float newGain = yToGain(e.position.y, bounds.getHeight());

    if (auto* freqParam = dynamic_cast<juce::AudioParameterFloat*>(audioProcessor.apvts.getParameter("freq" + idx)))
        *freqParam = newFreq;

    if (auto* gainParam = dynamic_cast<juce::AudioParameterFloat*>(audioProcessor.apvts.getParameter("gain" + idx)))
        *gainParam = newGain;

    repaint();
}

void RipperEQEditor::mouseUp(const juce::MouseEvent&)
{
    draggingBand = -1;
}

void RipperEQEditor::mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& wheel)
{
    auto idx = juce::String(selectedBand + 1);
    if (auto* qParam = dynamic_cast<juce::AudioParameterFloat*>(audioProcessor.apvts.getParameter("q" + idx)))
    {
        float delta = wheel.deltaY > 0.0f ? 0.15f : -0.15f;
        *qParam = juce::jlimit(0.2f, 12.0f, qParam->get() + delta);
    }
    repaint();
}
