#include "PluginEditor.h"

namespace
{
    constexpr float kTopMainBarHeight    = 36.0f;
    constexpr float kBandLabelBarHeight  = 18.0f;
    constexpr float kFreqScaleBarHeight  = 18.0f;
    constexpr float kBottomMainBarHeight = 26.0f;

    constexpr float kMinFreq = 20.0f;
    constexpr float kMaxFreq = 20000.0f;
    constexpr float kMinGain = -18.0f;
    constexpr float kMaxGain = 18.0f;

    constexpr float kKnobRadius = 11.0f;
    constexpr float kActionCircleRadius = 8.5f;
    constexpr float kActionDiagonalOffset = 18.0f;

    const juce::Colour kDeepPurple = juce::Colour(0xff4b0082);
    const juce::Colour kDarkBg     = juce::Colour(0xff0b0b0f);
    const juce::Colour kBarBg      = juce::Colour(0xff13131a);
    const juce::Colour kDividerCol = juce::Colour(0xff2c2c38);
}

RipperEQAudioProcessorEditor::RipperEQAudioProcessorEditor(RipperEQAudioProcessor& p)
    : AudioProcessorEditor(&p), audioProcessor(p)
{
    setSize(860, 440);
    setWantsKeyboardFocus(true);
    startTimerHz(30);
}

RipperEQAudioProcessorEditor::~RipperEQAudioProcessorEditor()
{
    audioProcessor.setSoloListenState(false, 1000.0f, 1.0f);
}

void RipperEQAudioProcessorEditor::timerCallback()
{
    repaint();
}

juce::Rectangle<float> RipperEQAudioProcessorEditor::getTopMainBarBounds() const
{
    return { 0.0f, 0.0f, static_cast<float>(getWidth()), kTopMainBarHeight };
}

juce::Rectangle<float> RipperEQAudioProcessorEditor::getBandLabelBarBounds() const
{
    return { 0.0f, kTopMainBarHeight, static_cast<float>(getWidth()), kBandLabelBarHeight };
}

juce::Rectangle<float> RipperEQAudioProcessorEditor::getBottomMainBarBounds() const
{
    const float h = static_cast<float>(getHeight());
    return { 0.0f, h - kBottomMainBarHeight, static_cast<float>(getWidth()), kBottomMainBarHeight };
}

juce::Rectangle<float> RipperEQAudioProcessorEditor::getFreqScaleBarBounds() const
{
    const float h = static_cast<float>(getHeight());
    return { 0.0f, h - kBottomMainBarHeight - kFreqScaleBarHeight,
             static_cast<float>(getWidth()), kFreqScaleBarHeight };
}

juce::Rectangle<float> RipperEQAudioProcessorEditor::getGraphBounds() const
{
    const float topY = kTopMainBarHeight + kBandLabelBarHeight;
    const float botY = static_cast<float>(getHeight()) - kBottomMainBarHeight - kFreqScaleBarHeight;
    return { 0.0f, topY, static_cast<float>(getWidth()), juce::jmax(10.0f, botY - topY) };
}

juce::Rectangle<float> RipperEQAudioProcessorEditor::getPresetButtonBounds() const
{
    auto topBar = getTopMainBarBounds();
    return { topBar.getWidth() - 170.0f, 5.0f, 154.0f, topBar.getHeight() - 10.0f };
}

float RipperEQAudioProcessorEditor::xToFreq(float x) const
{
    auto g = getGraphBounds();
    const float norm = juce::jlimit(0.0f, 1.0f, (x - g.getX()) / juce::jmax(1.0f, g.getWidth()));
    return kMinFreq * std::pow(kMaxFreq / kMinFreq, norm);
}

float RipperEQAudioProcessorEditor::freqToX(float freqHz) const
{
    auto g = getGraphBounds();
    const float clamped = juce::jlimit(kMinFreq, kMaxFreq, freqHz);
    const float norm = std::log(clamped / kMinFreq) / std::log(kMaxFreq / kMinFreq);
    return g.getX() + norm * g.getWidth();
}

float RipperEQAudioProcessorEditor::yToGain(float y) const
{
    auto g = getGraphBounds();
    const float norm = juce::jlimit(0.0f, 1.0f, (y - g.getY()) / juce::jmax(1.0f, g.getHeight()));
    return kMaxGain - norm * (kMaxGain - kMinGain);
}

float RipperEQAudioProcessorEditor::gainToY(float gainDb) const
{
    auto g = getGraphBounds();
    const float clamped = juce::jlimit(kMinGain, kMaxGain, gainDb);
    const float norm = (kMaxGain - clamped) / (kMaxGain - kMinGain);
    return g.getY() + norm * g.getHeight();
}

juce::Point<float> RipperEQAudioProcessorEditor::getBandScreenPos(const EqBand& b) const
{
    return { freqToX(b.freqHz), gainToY(b.gainDb) };
}

int RipperEQAudioProcessorEditor::findBandAt(juce::Point<float> pt, float hitRadius) const
{
    auto bandsCopy = audioProcessor.getBandsCopy();
    for (auto it = bandsCopy.rbegin(); it != bandsCopy.rend(); ++it)
    {
        auto pos = getBandScreenPos(*it);
        if (pos.getDistanceFrom(pt) <= hitRadius)
            return it->id;
    }
    return -1;
}

juce::Point<float> RipperEQAudioProcessorEditor::getCloseIconCenter(juce::Point<float> knobPos) const
{
    return { knobPos.x + kActionDiagonalOffset, knobPos.y - kActionDiagonalOffset };
}

juce::Point<float> RipperEQAudioProcessorEditor::getHeadphoneIconCenter(juce::Point<float> knobPos) const
{
    return { knobPos.x - kActionDiagonalOffset, knobPos.y + kActionDiagonalOffset };
}

void RipperEQAudioProcessorEditor::paint(juce::Graphics& g)
{
    g.fillAll(kDarkBg);

    auto graph = getGraphBounds();
    auto topBar = getTopMainBarBounds();
    auto bandBar = getBandLabelBarBounds();
    auto freqBar = getFreqScaleBarBounds();
    auto botBar = getBottomMainBarBounds();

    // 1. Grafik Alanı (Izgara ve 0 dB orta yatay çizgi)
    g.setColour(juce::Colour(0xff191922));
    const float gridFreqs[] = { 30.0f, 100.0f, 300.0f, 1000.0f, 3000.0f, 10000.0f };
    for (float f : gridFreqs)
    {
        float gx = freqToX(f);
        g.drawVerticalLine(static_cast<int>(gx), graph.getY(), graph.getBottom());
    }

    const float zeroY = gainToY(0.0f);
    g.setColour(juce::Colour(0xff5a5a70));
    g.drawLine(graph.getX(), zeroY, graph.getRight(), zeroY, 1.5f);

    // 2. Frekans Eğrisi
    auto bandsCopy = audioProcessor.getBandsCopy();
    if (!bandsCopy.empty())
    {
        juce::Path curvePath;
        const int numSteps = static_cast<int>(graph.getWidth());
        for (int i = 0; i <= numSteps; ++i)
        {
            float px = graph.getX() + static_cast<float>(i);
            float hz = xToFreq(px);
            float db = audioProcessor.getMagnitudeDbAtFrequency(hz);
            float py = gainToY(db);

            if (i == 0)
                curvePath.startNewSubPath(px, py);
            else
                curvePath.lineTo(px, py);
        }

        g.setColour(juce::Colours::white.withAlpha(0.92f));
        g.strokePath(curvePath, juce::PathStrokeType(2.0f));
    }

    // 3. Knoblar ve Hover İkonları (Grafik alanı sınırları içinde çizilir)
    g.saveState();
    g.reduceClipRegion(graph.getSmallestIntegerContainer());

    for (const auto& b : bandsCopy)
    {
        auto pos = getBandScreenPos(b);
        juce::Colour fillCol = b.disabled ? b.colour.withAlpha(0.28f) : b.colour;

        g.setColour(fillCol);
        g.fillEllipse(pos.x - kKnobRadius, pos.y - kKnobRadius,
                      kKnobRadius * 2.0f, kKnobRadius * 2.0f);

        g.setColour(b.disabled ? juce::Colours::grey : juce::Colours::white.withAlpha(0.75f));
        g.drawEllipse(pos.x - kKnobRadius, pos.y - kKnobRadius,
                      kKnobRadius * 2.0f, kKnobRadius * 2.0f, 1.3f);

        if (b.id == hoveredBandId && !contextMenuOpen)
        {
            // Sağ üst çaprazda siyah daire içinde koyu mor çarpı
            auto closePt = getCloseIconCenter(pos);
            g.setColour(juce::Colours::black);
            g.fillEllipse(closePt.x - kActionCircleRadius, closePt.y - kActionCircleRadius,
                          kActionCircleRadius * 2.0f, kActionCircleRadius * 2.0f);
            g.setColour(kDeepPurple);
            g.drawEllipse(closePt.x - kActionCircleRadius, closePt.y - kActionCircleRadius,
                          kActionCircleRadius * 2.0f, kActionCircleRadius * 2.0f, 1.2f);
            g.drawLine(closePt.x - 4.0f, closePt.y - 4.0f, closePt.x + 4.0f, closePt.y + 4.0f, 1.8f);
            g.drawLine(closePt.x + 4.0f, closePt.y - 4.0f, closePt.x - 4.0f, closePt.y + 4.0f, 1.8f);

            // Sol alt çaprazda siyah daire içinde koyu mor kulaklık ikonu
            auto hpPt = getHeadphoneIconCenter(pos);
            g.setColour(juce::Colours::black);
            g.fillEllipse(hpPt.x - kActionCircleRadius, hpPt.y - kActionCircleRadius,
                          kActionCircleRadius * 2.0f, kActionCircleRadius * 2.0f);
            g.setColour(kDeepPurple);
            g.drawEllipse(hpPt.x - kActionCircleRadius, hpPt.y - kActionCircleRadius,
                          kActionCircleRadius * 2.0f, kActionCircleRadius * 2.0f, 1.2f);

            juce::Path arc;
            arc.addCentredArc(hpPt.x, hpPt.y - 0.5f, 4.2f, 4.2f, 0.0f,
                              -juce::MathConstants<float>::pi * 0.85f,
                              juce::MathConstants<float>::pi * 0.85f, true);
            g.strokePath(arc, juce::PathStrokeType(1.6f));
            g.fillRect(hpPt.x - 5.2f, hpPt.y - 0.5f, 2.2f, 3.8f);
            g.fillRect(hpPt.x + 3.0f, hpPt.y - 0.5f, 2.2f, 3.8f);
        }
    }

    g.restoreState();

    // 4. En Üst Kalın Bar ve Hemen Altındaki Bölünmüş Frekans Bölgesi Barı
    g.setColour(kBarBg);
    g.fillRect(topBar);
    g.setColour(kDividerCol);
    g.drawLine(topBar.getX(), topBar.getBottom(), topBar.getRight(), topBar.getBottom(), 1.0f);

    g.setColour(juce::Colours::white);
    g.setFont(juce::Font(14.0f, juce::Font::bold));
    g.drawText("Ripper EQ", topBar.toNearestInt().withTrimmedLeft(14), juce::Justification::centredLeft);

    // Preset butonu
    auto presetBtn = getPresetButtonBounds();
    g.setColour(juce::Colour(0xff1c1c26));
    g.fillRoundedRectangle(presetBtn, 4.0f);
    g.setColour(kDeepPurple);
    g.drawRoundedRectangle(presetBtn, 4.0f, 1.0f);
    g.setColour(juce::Colours::white);
    g.setFont(juce::Font(12.0f, juce::Font::bold));
    auto presetNames = audioProcessor.getPresetNames();
    int pIdx = audioProcessor.getCurrentPresetIndex();
    juce::String pLabel = (pIdx >= 0 && pIdx < presetNames.size()) ? presetNames[pIdx] : "Default";
    g.drawText("Preset: " + pLabel, presetBtn.toNearestInt(), juce::Justification::centred);

    // Üst barın altındaki bitişik bölge barı: sub, bass, low mid, mid, high mid, prs, treble
    g.setColour(kBarBg);
    g.fillRect(bandBar);
    g.setColour(kDividerCol);
    g.drawLine(bandBar.getX(), bandBar.getBottom(), bandBar.getRight(), bandBar.getBottom(), 1.0f);

    struct BandRegion { const char* name; float startHz; float endHz; };
    const BandRegion regions[] = {
        { "sub",      20.0f,   60.0f },
        { "bass",     60.0f,   250.0f },
        { "low mid",  250.0f,  500.0f },
        { "mid",      500.0f,  2000.0f },
        { "high mid", 2000.0f, 4000.0f },
        { "prs",      4000.0f, 6000.0f },
        { "treble",   6000.0f, 20000.0f }
    };

    g.setFont(juce::Font(10.0f, juce::Font::bold));
    for (size_t i = 0; i < std::size(regions); ++i)
    {
        float x1 = freqToX(regions[i].startHz);
        float x2 = freqToX(regions[i].endHz);

        if (i > 0)
        {
            g.setColour(kDividerCol);
            g.drawVerticalLine(static_cast<int>(x1), bandBar.getY(), bandBar.getBottom());
        }

        g.setColour(juce::Colours::lightgrey);
        juce::Rectangle<int> cell(static_cast<int>(x1), static_cast<int>(bandBar.getY()),
                                  static_cast<int>(x2 - x1), static_cast<int>(bandBar.getHeight()));
        g.drawText(regions[i].name, cell, juce::Justification::centred);
    }

    // 5. En Alt Kalın Bar ve Hemen Üstündeki Bölünmüş Hz Cetveli Barı
    g.setColour(kBarBg);
    g.fillRect(botBar);
    g.setColour(kDividerCol);
    g.drawLine(botBar.getX(), botBar.getY(), botBar.getRight(), botBar.getY(), 1.0f);

    g.setColour(juce::Colour(0xff9a9ab0));
    g.setFont(juce::Font(11.0f));
    g.drawText("Alt+Click: Sil  |  Sag Tik: Menu  |  Kulaklik: Solo Dinleme",
               botBar.toNearestInt().withTrimmedLeft(14), juce::Justification::centredLeft);

    // Alt barın üzerindeki bitişik Hz barı: 20, 50, 100, 200, 500, 1k, 2k, 5k, 10k
    g.setColour(kBarBg);
    g.fillRect(freqBar);
    g.setColour(kDividerCol);
    g.drawLine(freqBar.getX(), freqBar.getY(), freqBar.getRight(), freqBar.getY(), 1.0f);

    struct HzTick { const char* label; float hz; };
    const HzTick ticks[] = {
        { "20",  20.0f },
        { "50",  50.0f },
        { "100", 100.0f },
        { "200", 200.0f },
        { "500", 500.0f },
        { "1k",  1000.0f },
        { "2k",  2000.0f },
        { "5k",  5000.0f },
        { "10k", 10000.0f }
    };

    g.setFont(juce::Font(10.0f, juce::Font::bold));
    for (size_t i = 0; i < std::size(ticks); ++i)
    {
        float xStart = (i == 0) ? freqBar.getX() : freqToX(ticks[i].hz);
        float xEnd   = (i + 1 < std::size(ticks)) ? freqToX(ticks[i + 1].hz) : freqBar.getRight();

        if (i > 0)
        {
            g.setColour(kDividerCol);
            g.drawVerticalLine(static_cast<int>(xStart), freqBar.getY(), freqBar.getBottom());
        }

        g.setColour(juce::Colours::lightgrey);
        juce::Rectangle<int> cell(static_cast<int>(xStart), static_cast<int>(freqBar.getY()),
                                  static_cast<int>(juce::jmax(10.0f, xEnd - xStart)),
                                  static_cast<int>(freqBar.getHeight()));
        g.drawText(ticks[i].label, cell, juce::Justification::centred);
    }

    // 6. Sağ Tık Menüsü (Siyah zemin, incecik koyu mor çerçeve ve kısa ayırıcı çizgiler)
    if (contextMenuOpen)
    {
        auto menuRect = getContextMenuBounds();
        g.setColour(juce::Colours::black);
        g.fillRect(menuRect);

        g.setColour(kDeepPurple);
        g.drawRect(menuRect, 1.0f);

        const float rowH = 22.0f;
        const float divH = 9.0f;
        float curY = menuRect.getY();

        auto drawItem = [&](const char* text)
        {
            g.setColour(juce::Colours::white);
            g.setFont(juce::Font(12.0f));
            g.drawText(text, juce::Rectangle<int>(static_cast<int>(menuRect.getX() + 10.0f),
                                                  static_cast<int>(curY),
                                                  static_cast<int>(menuRect.getWidth() - 20.0f),
                                                  static_cast<int>(rowH)),
                       juce::Justification::centredLeft);
            curY += rowH;
        };

        auto drawShortPurpleDivider = [&]()
        {
            float midY = curY + divH * 0.5f;
            float padX = menuRect.getWidth() * 0.24f;
            g.setColour(kDeepPurple);
            g.drawLine(menuRect.getX() + padX, midY, menuRect.getRight() - padX, midY, 1.0f);
            curY += divH;
        };

        drawItem("reset");
        drawItem("disable");
        drawShortPurpleDivider();
        drawItem("low pass");
        drawItem("high pass");
        drawShortPurpleDivider();
        drawItem("low shelf");
        drawItem("high shelf");
    }
}

void RipperEQAudioProcessorEditor::resized()
{
}

juce::Rectangle<float> RipperEQAudioProcessorEditor::getContextMenuBounds() const
{
    const float w = 132.0f;
    // 6 satır * 22px + 2 kısa ayırıcı * 9px = 150px
    const float h = 6.0f * 22.0f + 2.0f * 9.0f;
    float x = juce::jlimit(4.0f, static_cast<float>(getWidth()) - w - 4.0f, contextMenuOrigin.x);
    float y = juce::jlimit(4.0f, static_cast<float>(getHeight()) - h - 4.0f, contextMenuOrigin.y);
    return { x, y, w, h };
}

RipperEQAudioProcessorEditor::ContextMenuAction RipperEQAudioProcessorEditor::getContextMenuActionAt(juce::Point<float> pt) const
{
    auto r = getContextMenuBounds();
    if (!r.contains(pt))
        return ContextMenuAction::None;

    const float rowH = 22.0f;
    const float divH = 9.0f;
    float y = r.getY();

    if (pt.y >= y && pt.y < y + rowH) return ContextMenuAction::Reset;
    y += rowH;
    if (pt.y >= y && pt.y < y + rowH) return ContextMenuAction::Disable;
    y += rowH + divH;
    if (pt.y >= y && pt.y < y + rowH) return ContextMenuAction::LowPass;
    y += rowH;
    if (pt.y >= y && pt.y < y + rowH) return ContextMenuAction::HighPass;
    y += rowH + divH;
    if (pt.y >= y && pt.y < y + rowH) return ContextMenuAction::LowShelf;
    y += rowH;
    if (pt.y >= y && pt.y < y + rowH) return ContextMenuAction::HighShelf;

    return ContextMenuAction::None;
}

void RipperEQAudioProcessorEditor::executeContextMenuAction(ContextMenuAction action)
{
    if (contextMenuBandId < 0)
        return;

    switch (action)
    {
        case ContextMenuAction::Reset:
            audioProcessor.resetBand(contextMenuBandId);
            break;
        case ContextMenuAction::Disable:
            audioProcessor.toggleDisableBand(contextMenuBandId);
            break;
        case ContextMenuAction::LowPass:
            audioProcessor.setBandType(contextMenuBandId, EqBandType::LowPass);
            break;
        case ContextMenuAction::HighPass:
            audioProcessor.setBandType(contextMenuBandId, EqBandType::HighPass);
            break;
        case ContextMenuAction::LowShelf:
            audioProcessor.setBandType(contextMenuBandId, EqBandType::LowShelf);
            break;
        case ContextMenuAction::HighShelf:
            audioProcessor.setBandType(contextMenuBandId, EqBandType::HighShelf);
            break;
        default:
            break;
    }
}

void RipperEQAudioProcessorEditor::openContextMenuAt(int bandId, juce::Point<float> screenPt)
{
    contextMenuOpen = true;
    contextMenuBandId = bandId;
    contextMenuOrigin = screenPt;
    repaint();
}

void RipperEQAudioProcessorEditor::showPresetPopupMenu()
{
    juce::PopupMenu menu;
    auto names = audioProcessor.getPresetNames();
    int cur = audioProcessor.getCurrentPresetIndex();

    for (int i = 0; i < names.size(); ++i)
        menu.addItem(i + 1, names[i], true, i == cur);

    menu.showMenuAsync(juce::PopupMenu::Options().withTargetScreenArea(
        getPresetButtonBounds().toNearestInt() + getScreenPosition()),
        [this](int chosenId)
        {
            if (chosenId > 0)
            {
                audioProcessor.applyPreset(chosenId - 1);
                hoveredBandId = -1;
                activeBandId = -1;
                contextMenuOpen = false;
                repaint();
            }
        });
}

void RipperEQAudioProcessorEditor::mouseMove(const juce::MouseEvent& e)
{
    auto pt = e.position;
    if (contextMenuOpen)
        return;

    int hitBand = findBandAt(pt, kKnobRadius + 4.0f);
    bool hitClose = false;
    bool hitHp = false;

    if (hoveredBandId != -1)
    {
        auto bandsCopy = audioProcessor.getBandsCopy();
        for (const auto& b : bandsCopy)
        {
            if (b.id == hoveredBandId)
            {
                auto pos = getBandScreenPos(b);
                if (getCloseIconCenter(pos).getDistanceFrom(pt) <= kActionCircleRadius + 2.0f)
                {
                    hitClose = true;
                    hitBand = hoveredBandId;
                }
                else if (getHeadphoneIconCenter(pos).getDistanceFrom(pt) <= kActionCircleRadius + 2.0f)
                {
                    hitHp = true;
                    hitBand = hoveredBandId;
                }
                break;
            }
        }
    }

    hoveredBandId = hitBand;
    hoverOverClose = hitClose;
    hoverOverHeadphone = hitHp;
}

void RipperEQAudioProcessorEditor::mouseDown(const juce::MouseEvent& e)
{
    auto pt = e.position;

    // Preset butonu kontrolü
    if (getPresetButtonBounds().contains(pt))
    {
        showPresetPopupMenu();
        return;
    }

    // Açık sağ tık menüsü varsa önce onu yönet
    if (contextMenuOpen)
    {
        auto action = getContextMenuActionAt(pt);
        if (action != ContextMenuAction::None)
            executeContextMenuAction(action);

        contextMenuOpen = false;
        contextMenuBandId = -1;
        repaint();
        return;
    }

    // Sağ tık: Knob üzerindeyse minik menüyü aç
    if (e.mods.isRightButtonDown())
    {
        int hitBand = findBandAt(pt, kKnobRadius + 5.0f);
        if (hitBand != -1)
            openContextMenuAt(hitBand, pt);
        return;
    }

    // Hover çarpı ikonu kontrolü: knob'u sil ve yeri flat olsun
    if (hoveredBandId != -1)
    {
        auto bandsCopy = audioProcessor.getBandsCopy();
        for (const auto& b : bandsCopy)
        {
            if (b.id == hoveredBandId)
            {
                auto pos = getBandScreenPos(b);
                if (getCloseIconCenter(pos).getDistanceFrom(pt) <= kActionCircleRadius + 3.0f)
                {
                    audioProcessor.removeBandById(b.id);
                    hoveredBandId = -1;
                    hoverOverClose = false;
                    hoverOverHeadphone = false;
                    return;
                }

                // Hover kulaklık ikonu kontrolü: Pro Q4 benzeri band dinleme + sürükleme
                if (getHeadphoneIconCenter(pos).getDistanceFrom(pt) <= kActionCircleRadius + 3.0f)
                {
                    activeBandId = b.id;
                    dragMode = DragMode::SoloScrubbing;
                    dragStartPt = pt;
                    dragStartFreq = b.freqHz;
                    dragStartGain = b.gainDb;
                    dragStartQ = b.q;
                    audioProcessor.setSoloListenState(true, b.freqHz, b.q);
                    return;
                }
                break;
            }
        }
    }

    // Mevcut knob kontrolü
    int hitBand = findBandAt(pt, kKnobRadius + 4.0f);
    if (hitBand != -1)
    {
        // Alt + Sol Tık: knob'u yok et, o kısım flat pozisyona dönsün
        if (e.mods.isAltDown())
        {
            audioProcessor.removeBandById(hitBand);
            if (hoveredBandId == hitBand)
                hoveredBandId = -1;
            return;
        }

        auto bandsCopy = audioProcessor.getBandsCopy();
        for (const auto& b : bandsCopy)
        {
            if (b.id == hitBand)
            {
                activeBandId = b.id;
                dragMode = DragMode::DraggingBand;
                dragStartPt = pt;
                dragStartFreq = b.freqHz;
                dragStartGain = b.gainDb;
                dragStartQ = b.q;
                return;
            }
        }
    }

    // Grafik alanı içinde tıklama / sürükleme ile yeni knob oluşturma
    auto graph = getGraphBounds();
    if (graph.contains(pt))
    {
        float f = xToFreq(pt.x);
        float gDb = yToGain(pt.y);
        int newId = audioProcessor.addBandAt(f, gDb, 1.0f, EqBandType::Peak);
        activeBandId = newId;
        hoveredBandId = newId;
        dragMode = DragMode::CreatingBand;
        dragStartPt = pt;
        dragStartFreq = f;
        dragStartGain = gDb;
        dragStartQ = 1.0f;
    }
}

void RipperEQAudioProcessorEditor::mouseDrag(const juce::MouseEvent& e)
{
    if (activeBandId == -1 || dragMode == DragMode::None)
        return;

    auto pt = e.position;
    auto bandsCopy = audioProcessor.getBandsCopy();
    const EqBand* target = nullptr;
    for (const auto& b : bandsCopy)
    {
        if (b.id == activeBandId)
        {
            target = &b;
            break;
        }
    }
    if (target == nullptr)
        return;

    if (dragMode == DragMode::SoloScrubbing)
    {
        float newFreq = xToFreq(pt.x);
        audioProcessor.updateBand(target->id, newFreq, target->gainDb, target->q, target->type, target->disabled);
        audioProcessor.setSoloListenState(true, newFreq, target->q);
        return;
    }

    float newFreq = xToFreq(pt.x);
    float newGain = (target->type == EqBandType::LowPass || target->type == EqBandType::HighPass)
                        ? 0.0f
                        : yToGain(pt.y);

    audioProcessor.updateBand(target->id, newFreq, newGain, target->q, target->type, target->disabled);
}

void RipperEQAudioProcessorEditor::mouseUp(const juce::MouseEvent&)
{
    if (dragMode == DragMode::SoloScrubbing)
        audioProcessor.setSoloListenState(false, 1000.0f, 1.0f);

    activeBandId = -1;
    dragMode = DragMode::None;
}

void RipperEQAudioProcessorEditor::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    int targetId = (hoveredBandId != -1) ? hoveredBandId : findBandAt(e.position, kKnobRadius + 6.0f);
    if (targetId == -1)
        return;

    auto bandsCopy = audioProcessor.getBandsCopy();
    for (const auto& b : bandsCopy)
    {
        if (b.id == targetId)
        {
            float deltaQ = wheel.deltaY * 0.45f;
            float newQ = juce::jlimit(0.2f, 12.0f, b.q + deltaQ);
            audioProcessor.updateBand(b.id, b.freqHz, b.gainDb, newQ, b.type, b.disabled);
            break;
        }
    }
}
