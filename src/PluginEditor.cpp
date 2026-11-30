#include "PluginEditor.h"
#include <algorithm>
#include <cmath>

const std::vector<RipperEQAudioProcessorEditor::RegionDef>& RipperEQAudioProcessorEditor::getRegions()
{
    static const std::vector<RegionDef> regions = {
        { "sub",      20.0f,    60.0f },
        { "bass",     60.0f,   250.0f },
        { "low mid", 250.0f,   500.0f },
        { "mid",     500.0f,  2000.0f },
        { "high mid", 2000.0f, 4000.0f },
        { "prs",     4000.0f,  6000.0f },
        { "treble",  6000.0f, 20000.0f }
    };
    return regions;
}

RipperEQAudioProcessorEditor::RipperEQAudioProcessorEditor (RipperEQAudioProcessor& p)
    : AudioProcessorEditor (&p), audioProcessor (p)
{
    // Kayıtlı boyutu en başta oku: aşağıdaki ayarlar resized() çağırıp üzerine yazabilir
    const int startW = juce::jlimit (minEditorW, maxEditorW, audioProcessor.editorWidth.load());
    const int startH = juce::jlimit (minEditorH, maxEditorH, audioProcessor.editorHeight.load());

    addAndMakeVisible (resizeGrip);
    resizeGrip.setAlwaysOnTop (true);

    // true: DAW pencereyi boyutlandırabilir. false: JUCE'un büyük tutamacı yerine bizimki kullanılır
    setResizable (true, false);
    setResizeLimits (minEditorW, minEditorH, maxEditorW, maxEditorH);
    setSize (startW, startH);

    setWantsKeyboardFocus (true);

    const int savedPreset = audioProcessor.getCurrentPresetIndex();
    const auto savedBands = audioProcessor.getBandsSnapshot();

    if (!savedBands.empty())
    {
        currentPresetIdx = savedPreset;
        nextId = 1;
        for (const auto& b : savedBands)
        {
            nextId = std::max (nextId, b.id + 1);
            bands.push_back ({ b.id, b.freq, b.gainDb, b.q, b.type, b.disabled, 1.0f, b.q });
        }
    }
    else
    {
        applyPreset (juce::jlimit (0, (int) RipperEQAudioProcessor::getPresets().size() - 1, savedPreset), false);
    }

    smoothedSpectrum.fill (0.0f);
    startTimerHz (60);
}

RipperEQAudioProcessorEditor::~RipperEQAudioProcessorEditor()
{
    stopTimer();
    audioProcessor.clearSolo(); // pencere kapanırsa solo açık kalmasın
}

void RipperEQAudioProcessorEditor::timerCallback()
{
    updateAnimations();
    updateSpectrum();
    repaint();
}

void RipperEQAudioProcessorEditor::syncProcessorState()
{
    std::vector<RipperEQAudioProcessor::EQBand> out;
    out.reserve (bands.size());
    for (const auto& b : bands)
        out.push_back ({ b.id, b.freq, b.gainDb, b.q, b.type, b.disabled });

    audioProcessor.setBandsFromUI (out, currentPresetIdx);
    updateSoloState();
}

// Kulaklığa basılı tutuluyorsa ses motoruna aralığı bildirir, değilse soloyu kapatır
void RipperEQAudioProcessorEditor::updateSoloState()
{
    if (dragMode == DragMode::Solo)
    {
        auto it = std::find_if (bands.begin(), bands.end(), [this] (const UIBand& b) { return b.id == activeId; });
        if (it != bands.end())
        {
            float lowHz = 20.0f, highHz = 20000.0f;
            getSoloRangeFreqs (*it, lowHz, highHz);
            audioProcessor.setSolo (lowHz, highHz);
            return;
        }
    }

    audioProcessor.clearSolo();
}

void RipperEQAudioProcessorEditor::applyPreset (int idx, bool recordUndo)
{
    const auto& presets = RipperEQAudioProcessor::getPresets();
    if (idx < 0 || idx >= (int) presets.size()) return;

    if (recordUndo) pushUndoState();
    currentPresetIdx = idx;

    for (const auto& old : bands)
        closingBands.push_back ({ old.id, old.freq, old.gainDb, old.q, old.type, old.disabled, old.animScale, old.q });

    bands.clear();
    nextId = 1;
    for (const auto& b : presets[(size_t) idx].bands)
    {
        bands.push_back ({ nextId++, b.freq, b.gainDb, b.q, b.type, b.disabled, 1.0f, b.q });
    }

    hoveredId = -1;
    activeId = -1;
    dragMode = DragMode::None;
    showLinePreview = false;
    contextMenuOpen = false;
    syncProcessorState();
}

RipperEQAudioProcessorEditor::Snapshot RipperEQAudioProcessorEditor::cloneSnapshot() const
{
    return { currentPresetIdx, nextId, bands };
}

void RipperEQAudioProcessorEditor::restoreSnapshot (const Snapshot& snap)
{
    currentPresetIdx = snap.presetIdx;
    nextId = snap.nextId;
    closingBands.clear();
    bands.clear();
    for (const auto& b : snap.bands)
    {
        UIBand copy = b;
        copy.animScale = 0.05f;
        bands.push_back (copy);
    }
    hoveredId = -1;
    activeId = -1;
    dragMode = DragMode::None;
    showLinePreview = false;
    contextMenuOpen = false;
    syncProcessorState();
}

void RipperEQAudioProcessorEditor::pushUndoState()
{
    undoStack.push_back (cloneSnapshot());
    if (undoStack.size() > 80) undoStack.erase (undoStack.begin());
    redoStack.clear();
}

void RipperEQAudioProcessorEditor::performUndo()
{
    if (undoStack.empty()) return;
    redoStack.push_back (cloneSnapshot());
    auto prev = undoStack.back();
    undoStack.pop_back();
    restoreSnapshot (prev);
}

void RipperEQAudioProcessorEditor::performRedo()
{
    if (redoStack.empty()) return;
    undoStack.push_back (cloneSnapshot());
    auto next = redoStack.back();
    redoStack.pop_back();
    restoreSnapshot (next);
}

void RipperEQAudioProcessorEditor::removeBandWithAnimation (int bandId)
{
    auto it = std::find_if (bands.begin(), bands.end(), [bandId] (const UIBand& b) { return b.id == bandId; });
    if (it == bands.end()) return;

    closingBands.push_back ({ it->id, it->freq, it->gainDb, it->q, it->type, it->disabled, it->animScale, it->q });
    bands.erase (it);

    if (hoveredId == bandId) hoveredId = -1;
    if (activeId == bandId)
    {
        activeId = -1;
        dragMode = DragMode::None;
    }
    syncProcessorState();
}

juce::Rectangle<float> RipperEQAudioProcessorEditor::getGraphRect() const
{
    const float top = (float) (topMainH + bandBarH);
    const float bot = (float) (getHeight() - botMainH - freqBarH);
    return { 0.0f, top, (float) getWidth(), std::max (10.0f, bot - top) };
}

juce::Rectangle<float> RipperEQAudioProcessorEditor::getPresetBtnRect() const
{
    return { (float) getWidth() - 170.0f, 7.0f, 154.0f, (float) (topMainH - 14) };
}

float RipperEQAudioProcessorEditor::xToFreq (float x) const
{
    const auto g = getGraphRect();
    const float norm = juce::jlimit (0.0f, 1.0f, (x - g.getX()) / std::max (1.0f, g.getWidth()));
    return RipperEQAudioProcessor::minFreqHz * std::pow (RipperEQAudioProcessor::maxFreqHz / RipperEQAudioProcessor::minFreqHz, norm);
}

float RipperEQAudioProcessorEditor::freqToX (float freq) const
{
    const auto g = getGraphRect();
    const float clamped = juce::jlimit (RipperEQAudioProcessor::minFreqHz, RipperEQAudioProcessor::maxFreqHz, freq);
    const float norm = std::log (clamped / RipperEQAudioProcessor::minFreqHz)
                     / std::log (RipperEQAudioProcessor::maxFreqHz / RipperEQAudioProcessor::minFreqHz);
    return g.getX() + norm * g.getWidth();
}

float RipperEQAudioProcessorEditor::yToGain (float y) const
{
    const auto g = getGraphRect();
    const float norm = juce::jlimit (0.0f, 1.0f, (y - g.getY()) / std::max (1.0f, g.getHeight()));
    return RipperEQAudioProcessor::maxGainDb - norm * (RipperEQAudioProcessor::maxGainDb - RipperEQAudioProcessor::minGainDb);
}

float RipperEQAudioProcessorEditor::gainToY (float gainDb) const
{
    const auto g = getGraphRect();
    const float clamped = juce::jlimit (RipperEQAudioProcessor::minGainDb, RipperEQAudioProcessor::maxGainDb, gainDb);
    const float norm = (RipperEQAudioProcessor::maxGainDb - clamped)
                     / (RipperEQAudioProcessor::maxGainDb - RipperEQAudioProcessor::minGainDb);
    return g.getY() + norm * g.getHeight();
}

juce::Point<float> RipperEQAudioProcessorEditor::bandPos (const UIBand& b) const
{
    return { freqToX (b.freq), gainToY (b.gainDb) };
}

juce::Point<float> RipperEQAudioProcessorEditor::closePos (juce::Point<float> p) const
{
    return { p.x + actionOffset, p.y - actionOffset };
}

juce::Point<float> RipperEQAudioProcessorEditor::hpPos (juce::Point<float> p) const
{
    return { p.x - actionOffset, p.y + actionOffset };
}

int RipperEQAudioProcessorEditor::findBandIndexAt (juce::Point<float> pt, float radius) const
{
    for (int i = (int) bands.size() - 1; i >= 0; --i)
    {
        const auto p = bandPos (bands[(size_t) i]);
        if (p.getDistanceFrom (pt) <= radius)
            return i;
    }
    return -1;
}

bool RipperEQAudioProcessorEditor::isTooCloseToExistingBand (juce::Point<float> pt) const
{
    return findBandIndexAt (pt, minKnobDistance) != -1;
}

bool RipperEQAudioProcessorEditor::isOverCenterLine (juce::Point<float> pt) const
{
    const auto g = getGraphRect();
    const float zeroY = gainToY (0.0f);
    return pt.x >= g.getX() && pt.x <= g.getRight() && std::abs (pt.y - zeroY) <= centerLineHoverTol;
}

bool RipperEQAudioProcessorEditor::getEdgeZoneInfo (juce::Point<float> pt, BandType& outType, float& outGain) const
{
    const auto g = getGraphRect();
    if (!g.contains (pt)) return false;

    const float ratio = (pt.x - g.getX()) / std::max (1.0f, g.getWidth());
    const float zeroY = gainToY (0.0f);
    const bool aboveLine = pt.y < zeroY - centerLineHoverTol;

    if (ratio <= edgePassRatio)
    {
        outType = aboveLine ? BandType::LowShelf : BandType::HighPass;
        outGain = aboveLine ? yToGain (pt.y) : 0.0f;
        return true;
    }
    if (ratio >= 1.0f - edgePassRatio)
    {
        outType = aboveLine ? BandType::HighShelf : BandType::LowPass;
        outGain = aboveLine ? yToGain (pt.y) : 0.0f;
        return true;
    }
    return false;
}

float RipperEQAudioProcessorEditor::getPassCurveDb (float freq, const UIBand& b, float overrideQ) const
{
    const float octDist = std::log2 (std::max (20.0f, freq) / std::max (20.0f, b.freq));
    const bool isHighPass = (b.type == BandType::HighPass);
    const float cutSideDist = isHighPass ? -octDist : octDist;

    const float clampedQ = juce::jlimit (RipperEQAudioProcessor::minQ, RipperEQAudioProcessor::maxQ, overrideQ);
    const float t = (clampedQ - RipperEQAudioProcessor::minQ) / (RipperEQAudioProcessor::maxQ - RipperEQAudioProcessor::minQ);

    const float kneeWidth = 0.16f + (1.0f - t) * 0.95f;
    const float slopeDbPerOct = 12.0f + t * 44.0f;

    const float u = (cutSideDist + kneeWidth * 0.35f) / kneeWidth;
    const float smoothRamp = u > 12.0f ? u : std::log (1.0f + std::exp (u));
    const float baseAtten = -slopeDbPerOct * kneeWidth * smoothRamp * 0.5f;

    const float resGain = juce::jlimit (0.0f, 8.0f, b.gainDb);
    const float resWidth = 0.25f + (1.0f - t) * 0.35f;
    const float resonance = resGain * std::exp (-std::pow (octDist / resWidth, 2.0f));

    return std::max (-48.0f, std::min (resonance, baseAtten + resonance));
}

float RipperEQAudioProcessorEditor::getBrickwallCurveDb (float freq, const UIBand& b, float scale) const
{
    const float octDist = std::log2 (std::max (20.0f, freq) / std::max (20.0f, b.freq));
    const bool isLowCut = (b.freq <= 500.0f);
    const float cutSideDist = isLowCut ? -octDist : octDist;

    constexpr float wallWidth = 0.045f;
    const float u = cutSideDist / wallWidth;
    const float soft = u > 12.0f ? u : std::log (1.0f + std::exp (u));
    const float atten = -std::min (48.0f, soft * 28.0f);
    return atten * scale;
}

float RipperEQAudioProcessorEditor::getBandContributionDb (float freq, const UIBand& b, float scale, float overrideQ) const
{
    if (b.disabled) return 0.0f;
    if (b.type == BandType::Brickwall)
        return getBrickwallCurveDb (freq, b, scale);

    const float octDist = std::log2 (std::max (20.0f, freq) / std::max (20.0f, b.freq));
    const float width = 1.15f / std::max (RipperEQAudioProcessor::minQ, b.q);

    if (b.type == BandType::Peak)
    {
        return b.gainDb * scale * std::exp (-std::pow (octDist / width, 2.0f));
    }
    if (b.type == BandType::LowShelf)
    {
        const float t = 1.0f / (1.0f + std::exp (octDist * 2.2f));
        return b.gainDb * scale * t;
    }
    if (b.type == BandType::HighShelf)
    {
        const float t = 1.0f / (1.0f + std::exp (-octDist * 2.2f));
        return b.gainDb * scale * t;
    }
    if (b.type == BandType::LowPass || b.type == BandType::HighPass)
    {
        return getPassCurveDb (freq, b, overrideQ) * scale;
    }
    return 0.0f;
}

float RipperEQAudioProcessorEditor::getCurveDb (float freq) const
{
    float total = 0.0f;
    for (const auto& b : bands)
        total += getBandContributionDb (freq, b, b.animScale, b.q);

    for (const auto& cb : closingBands)
    {
        if (cb.animScale <= 0.01f) continue;
        const float blendedQ = RipperEQAudioProcessor::defaultPassQ
                             + (cb.initialQ - RipperEQAudioProcessor::defaultPassQ) * std::pow (cb.animScale, 1.4f);
        total += getBandContributionDb (freq, cb, cb.animScale, blendedQ);
    }

    return juce::jlimit (RipperEQAudioProcessor::minGainDb, RipperEQAudioProcessor::maxGainDb, total);
}

// Bandın etkilediği aralık. Hem ekrandaki mor alan hem de duyulan ses bunu kullanır.
void RipperEQAudioProcessorEditor::getSoloRangeFreqs (const UIBand& b, float& lowHz, float& highHz) const
{
    lowHz = RipperEQAudioProcessor::minFreqHz;
    highHz = RipperEQAudioProcessor::maxFreqHz;

    const bool isWall = (b.type == BandType::Brickwall);
    const bool affectsBelow = b.type == BandType::LowShelf || b.type == BandType::HighPass || (isWall && b.freq <= 500.0f);
    const bool affectsAbove = b.type == BandType::HighShelf || b.type == BandType::LowPass || (isWall && b.freq > 500.0f);

    if (affectsBelow)
    {
        highHz = b.freq;
    }
    else if (affectsAbove)
    {
        lowHz = b.freq;
    }
    else // Peak: frekansın iki yanı, Q büyüdükçe daralır
    {
        const float halfOctaves = std::max (0.08f, 1.35f / std::max (RipperEQAudioProcessor::minQ, b.q));
        lowHz = std::max (RipperEQAudioProcessor::minFreqHz, b.freq / std::pow (2.0f, halfOctaves));
        highHz = std::min (RipperEQAudioProcessor::maxFreqHz, b.freq * std::pow (2.0f, halfOctaves));
    }
}

void RipperEQAudioProcessorEditor::updateAnimations()
{
    for (auto& b : bands)
    {
        if (b.animScale < 1.0f)
            b.animScale = std::min (1.0f, b.animScale + (1.0f - b.animScale) * 0.24f + 0.015f);
    }

    for (int i = (int) closingBands.size() - 1; i >= 0; --i)
    {
        auto& cb = closingBands[(size_t) i];
        cb.animScale = cb.animScale * 0.74f - 0.02f;
        if (cb.animScale <= 0.02f)
            closingBands.erase (closingBands.begin() + i);
    }
}

void RipperEQAudioProcessorEditor::updateSpectrum()
{
    std::array<float, RipperEQAudioProcessor::numSpectrumBins> raw {};
    audioProcessor.copySpectrumBins (raw);

    for (int i = 0; i < RipperEQAudioProcessor::numSpectrumBins; ++i)
    {
        const float u = (float) i / (float) (RipperEQAudioProcessor::numSpectrumBins - 1);
        const float hz = RipperEQAudioProcessor::minFreqHz
                       * std::pow (RipperEQAudioProcessor::maxFreqHz / RipperEQAudioProcessor::minFreqHz, u);
        const float curveBoost = std::pow (10.0f, getCurveDb (hz) / 28.0f);
        const float target = juce::jlimit (0.0f, 1.0f, raw[(size_t) i] * curveBoost);
        const float smooth = target > smoothedSpectrum[(size_t) i] ? 0.32f : 0.12f;
        smoothedSpectrum[(size_t) i] += (target - smoothedSpectrum[(size_t) i]) * smooth;
    }
}

void RipperEQAudioProcessorEditor::paint (juce::Graphics& g)
{
    const juce::Colour deepPurple  = juce::Colour (0xff4b0082);
    const juce::Colour topBarBg    = juce::Colour (0xff121216);
    const juce::Colour barBg       = juce::Colour (0xff13131a);
    const juce::Colour divider     = juce::Colour (0xff2c2c38);

    g.fillAll (juce::Colour (0xff0b0b0f));

    const auto graph = getGraphRect();
    const auto& regions = getRegions();

    // Bölge dikey çizgileri
    g.setColour (juce::Colour (0xff191922));
    for (size_t i = 1; i < regions.size(); ++i)
    {
        const float gx = std::round (freqToX (regions[i].startHz)) + 0.5f;
        g.drawVerticalLine ((int) gx, graph.getY(), graph.getBottom());
    }

    // Spektrum dalgası
    {
        juce::Graphics::ScopedSaveState clipScope (g);
        g.reduceClipRegion (graph.toNearestInt());

        const float baseY = graph.getBottom();
        juce::Path fillPath, strokePath;
        fillPath.startNewSubPath (graph.getX(), baseY);

        for (int i = 0; i < RipperEQAudioProcessor::numSpectrumBins; ++i)
        {
            const float u = (float) i / (float) (RipperEQAudioProcessor::numSpectrumBins - 1);
            const float x = graph.getX() + u * graph.getWidth();
            const float y = baseY - smoothedSpectrum[(size_t) i] * (graph.getHeight() * 0.68f);
            fillPath.lineTo (x, y);
            if (i == 0) strokePath.startNewSubPath (x, y);
            else strokePath.lineTo (x, y);
        }

        fillPath.lineTo (graph.getRight(), baseY);
        fillPath.closeSubPath();

        juce::ColourGradient grad (juce::Colour (0x568a2be2), 0.0f, graph.getY() + graph.getHeight() * 0.2f,
                               juce::Colour (0x0f4b0082), 0.0f, baseY, false);
        g.setGradientFill (grad);
        g.fillPath (fillPath);

        g.setColour (juce::Colour (0x8cb066ff));
        g.strokePath (strokePath, juce::PathStrokeType (1.25f));
    }

    // Solo aralığı
    if (dragMode == DragMode::Solo && activeId != -1)
    {
        auto it = std::find_if (bands.begin(), bands.end(), [this] (const UIBand& b) { return b.id == activeId; });
        if (it != bands.end())
        {
            float lowHz = 20.0f, highHz = 20000.0f;
            getSoloRangeFreqs (*it, lowHz, highHz);
            const float xLow = freqToX (lowHz);
            const float xHigh = freqToX (highHz);
            const float leftX = std::min (xLow, xHigh);
            const float w = std::max (2.0f, std::abs (xHigh - xLow));

            g.setColour (juce::Colour (0x404b0082));
            g.fillRect (leftX, graph.getY(), w, graph.getHeight());

            g.setColour (juce::Colour (0xff8a2be2));
            g.drawVerticalLine ((int) std::round (leftX), graph.getY(), graph.getBottom());
            g.drawVerticalLine ((int) std::round (leftX + w), graph.getY(), graph.getBottom());
        }
    }

    // 0 dB merkez çizgisi
    const float zeroY = gainToY (0.0f);
    g.setColour (juce::Colour (0xff5a5a70));
    g.drawHorizontalLine ((int) std::round (zeroY), graph.getX(), graph.getRight());

    // EQ eğrisi
    if (!bands.empty() || !closingBands.empty())
    {
        juce::Path curvePath;
        for (int px = (int) graph.getX(); px <= (int) graph.getRight(); ++px)
        {
            const float db = getCurveDb (xToFreq ((float) px));
            const float py = gainToY (db);
            if (px == (int) graph.getX()) curvePath.startNewSubPath ((float) px, py);
            else curvePath.lineTo ((float) px, py);
        }
        g.setColour (juce::Colours::white.withAlpha (0.92f));
        g.strokePath (curvePath, juce::PathStrokeType (2.0f));
    }

    // Önizleme ve knoblar
    {
        juce::Graphics::ScopedSaveState clipScope (g);
        g.reduceClipRegion (graph.toNearestInt());

        if (showLinePreview && dragMode == DragMode::None && hoveredId == -1
            && !contextMenuOpen && !presetMenuOpen && !isTooCloseToExistingBand (linePreviewPos))
        {
            g.setColour (deepPurple.withAlpha (0.85f));
            g.fillEllipse (linePreviewPos.x - knobR, linePreviewPos.y - knobR, knobR * 2.0f, knobR * 2.0f);
            g.setColour (juce::Colours::white.withAlpha (0.75f));
            g.drawEllipse (linePreviewPos.x - knobR, linePreviewPos.y - knobR, knobR * 2.0f, knobR * 2.0f, 1.2f);
        }

        for (const auto& cb : closingBands)
        {
            const auto p = bandPos (cb);
            const float s = std::max (0.01f, cb.animScale);
            const float r = knobR * s;
            const float alpha = (cb.disabled ? 0.28f : 1.0f) * s;

            g.setColour (deepPurple.withAlpha (alpha));
            g.fillEllipse (p.x - r, p.y - r, r * 2.0f, r * 2.0f);
            g.setColour ((cb.disabled ? juce::Colours::grey : juce::Colours::white).withAlpha (alpha * 0.75f));
            g.drawEllipse (p.x - r, p.y - r, r * 2.0f, r * 2.0f, 1.2f * s);
        }

        for (const auto& b : bands)
        {
            const auto p = bandPos (b);
            const float s = b.animScale;
            const float r = knobR * s;
            const float alpha = (b.disabled ? 0.28f : 1.0f) * s;

            g.setColour (deepPurple.withAlpha (alpha));
            g.fillEllipse (p.x - r, p.y - r, r * 2.0f, r * 2.0f);
            g.setColour ((b.disabled ? juce::Colours::grey : juce::Colours::white).withAlpha (alpha * 0.75f));
            g.drawEllipse (p.x - r, p.y - r, r * 2.0f, r * 2.0f, 1.2f);

            if (b.id == hoveredId && !contextMenuOpen && s > 0.7f)
            {
                const auto cp = closePos (p);
                g.setColour (juce::Colours::black);
                g.fillEllipse (cp.x - actionR, cp.y - actionR, actionR * 2.0f, actionR * 2.0f);
                g.setColour (deepPurple);
                g.drawEllipse (cp.x - actionR, cp.y - actionR, actionR * 2.0f, actionR * 2.0f, 1.4f);
                g.drawLine (cp.x - 3.6f, cp.y - 3.6f, cp.x + 3.6f, cp.y + 3.6f, 1.4f);
                g.drawLine (cp.x + 3.6f, cp.y - 3.6f, cp.x - 3.6f, cp.y + 3.6f, 1.4f);

                const auto hp = hpPos (p);
                g.setColour (juce::Colours::black);
                g.fillEllipse (hp.x - actionR, hp.y - actionR, actionR * 2.0f, actionR * 2.0f);
                g.setColour (deepPurple);
                g.drawEllipse (hp.x - actionR, hp.y - actionR, actionR * 2.0f, actionR * 2.0f, 1.4f);

                // Kulaklık ikonu: üstte kafa bandı, iki yanda kulaklıklar
                juce::Path headband;
                headband.addCentredArc (hp.x, hp.y + 0.5f, 4.0f, 4.5f, 0.0f,
                                        -juce::MathConstants<float>::halfPi,
                                        juce::MathConstants<float>::halfPi, true);
                g.strokePath (headband, juce::PathStrokeType (1.4f));
                g.fillRoundedRectangle (hp.x - 5.0f, hp.y + 0.2f, 2.6f, 4.4f, 1.0f);
                g.fillRoundedRectangle (hp.x + 2.4f, hp.y + 0.2f, 2.6f, 4.4f, 1.0f);
            }
        }
    }

    // En üst kalın bar
    g.setColour (topBarBg);
    g.fillRect (0.0f, 0.0f, (float) getWidth(), (float) topMainH);
    g.setColour (juce::Colour (0xff1f1f26));
    g.drawHorizontalLine (topMainH, 0.0f, (float) getWidth());

    const juce::Font titleFont (juce::FontOptions (18.0f, juce::Font::bold));
    g.setFont (titleFont);
    g.setColour (juce::Colours::white);
    const juce::String titleText = "Ripper EQ";
    const float titleX = 14.0f;
    g.drawText (titleText, (int) titleX, 0, 140, topMainH, juce::Justification::centredLeft, false);

    const float titleW = juce::GlyphArrangement::getStringWidth (titleFont, titleText);
    g.setFont (juce::FontOptions (10.0f, juce::Font::bold));
    g.setColour (juce::Colour (0xff4d3666));
    g.drawText ("RIP MUSIC COMMUNITY", (int) (titleX + titleW + 14.0f), 1, 220, topMainH, juce::Justification::centredLeft, false);

    // Preset butonu
    const auto pb = getPresetBtnRect();
    const auto& presets = RipperEQAudioProcessor::getPresets();
    g.setColour (juce::Colour (0xff191920));
    g.fillRoundedRectangle (pb, 4.0f);
    g.setColour (juce::Colours::white);
    g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
    g.drawText ("Preset: " + juce::String (presets[(size_t) currentPresetIdx].name), pb.toNearestInt(), juce::Justification::centred, false);

    // Bölge barı
    g.setColour (barBg);
    g.fillRect (0.0f, (float) topMainH, (float) getWidth(), (float) bandBarH);
    g.setColour (divider);
    g.drawHorizontalLine (topMainH + bandBarH, 0.0f, (float) getWidth());

    g.setFont (juce::FontOptions (10.0f, juce::Font::bold));
    for (size_t i = 0; i < regions.size(); ++i)
    {
        const float x1 = freqToX (regions[i].startHz);
        const float x2 = freqToX (regions[i].endHz);
        if (i > 0)
        {
            g.setColour (divider);
            g.drawVerticalLine ((int) std::round (x1), (float) topMainH, (float) (topMainH + bandBarH));
        }
        g.setColour (juce::Colour (0xffd0d0de));
        g.drawText (regions[i].label, (int) x1, topMainH, (int) (x2 - x1), bandBarH, juce::Justification::centred, false);
    }

    // Hz cetveli barı
    const int freqBarY = getHeight() - botMainH - freqBarH;
    g.setColour (barBg);
    g.fillRect (0, freqBarY, getWidth(), freqBarH);
    g.setColour (divider);
    g.drawHorizontalLine (freqBarY, 0.0f, (float) getWidth());

    struct Tick { const char* label; float hz; };
    static const std::array<Tick, 9> ticks {{
        { "20", 20.0f }, { "50", 50.0f }, { "100", 100.0f },
        { "200", 200.0f }, { "500", 500.0f }, { "1k", 1000.0f },
        { "2k", 2000.0f }, { "5k", 5000.0f }, { "10k", 10000.0f }
    }};

    for (size_t i = 0; i < ticks.size(); ++i)
    {
        const float xStart = (i == 0) ? 0.0f : freqToX (ticks[i].hz);
        const float xEnd   = (i + 1 < ticks.size()) ? freqToX (ticks[i + 1].hz) : (float) getWidth();
        if (i > 0)
        {
            g.setColour (divider);
            g.drawVerticalLine ((int) std::round (xStart), (float) freqBarY, (float) (freqBarY + freqBarH));
        }
        g.setColour (juce::Colour (0xffd0d0de));
        g.drawText (ticks[i].label, (int) xStart, freqBarY, (int) (xEnd - xStart), freqBarH, juce::Justification::centred, false);
    }

    // En alt bar: Bant #1 | 536 Hz | -0.3 dB | Q: 1.05
    const int botBarY = getHeight() - botMainH;
    g.setColour (barBg);
    g.fillRect (0, botBarY, getWidth(), botMainH);
    g.setColour (divider);
    g.drawHorizontalLine (botBarY, 0.0f, (float) getWidth());

    const int inspectId = (activeId != -1) ? activeId : hoveredId;
    int inspectIdx = -1;
    for (int i = 0; i < (int) bands.size(); ++i)
    {
        if (bands[(size_t) i].id == inspectId)
        {
            inspectIdx = i;
            break;
        }
    }

    if (inspectIdx != -1)
    {
        const auto& ib = bands[(size_t) inspectIdx];
        const juce::String freqStr = (ib.freq >= 1000.0f)
            ? juce::String (ib.freq / 1000.0f, 2) + " kHz"
            : juce::String (std::round (ib.freq)) + " Hz";
        const juce::String gainStr = juce::String (ib.gainDb, 1) + " dB";
        const juce::String qStr    = (ib.type == BandType::Brickwall) ? "Q: WALL" : ("Q: " + juce::String (ib.q, 2));
        const juce::String infoText = "Bant #" + juce::String (inspectIdx + 1)
                                    + "   |   " + freqStr
                                    + "   |   " + gainStr
                                    + "   |   " + qStr;

        g.setColour (juce::Colour (0xffdcdce8));
        g.setFont (juce::FontOptions (12.0f));
        g.drawText (infoText, 0, botBarY, getWidth(), botMainH, juce::Justification::centred, false);
    }

    // Preset açılır menüsü
    if (presetMenuOpen)
    {
        const float rh = 24.0f;
        const float mh = (float) presets.size() * rh;
        const float mx = pb.getX();
        const float my = pb.getBottom() + 4.0f;

        g.setColour (juce::Colours::black);
        g.fillRect (mx, my, pb.getWidth(), mh);
        g.setColour (deepPurple);
        g.drawRect (mx, my, pb.getWidth(), mh, 1.0f);

        for (size_t i = 0; i < presets.size(); ++i)
        {
            const float ry = my + (float) i * rh;
            if ((int) i == currentPresetIdx)
            {
                g.setColour (juce::Colour (0x594b0082));
                g.fillRect (mx + 1.0f, ry, pb.getWidth() - 2.0f, rh);
            }
            g.setColour (juce::Colours::white);
            g.setFont (juce::FontOptions (12.0f));
            g.drawText (presets[i].name, (int) (mx + 10.0f), (int) ry, (int) (pb.getWidth() - 16.0f), (int) rh,
                        juce::Justification::centredLeft, false);
        }
    }

    // Sağ tık menüsü (en altta brickwall)
    if (contextMenuOpen)
    {
        const auto& r = contextMenuRect;
        g.setColour (juce::Colours::black);
        g.fillRect (r);
        g.setColour (deepPurple);
        g.drawRect (r, 1.0f);

        const float rowH = 22.0f;
        const float divH = 9.0f;
        float cy = r.getY();

        auto drawRow = [&] (const char* label)
        {
            g.setColour (juce::Colours::white);
            g.setFont (juce::FontOptions (12.0f));
            g.drawText (label, (int) (r.getX() + 10.0f), (int) cy, (int) (r.getWidth() - 16.0f), (int) rowH,
                        juce::Justification::centredLeft, false);
            cy += rowH;
        };

        auto drawShortLine = [&] ()
        {
            const float midY = cy + divH * 0.5f;
            const float pad = r.getWidth() * 0.24f;
            g.setColour (deepPurple);
            g.drawHorizontalLine ((int) std::round (midY), r.getX() + pad, r.getRight() - pad);
            cy += divH;
        };

        drawRow ("reset");
        drawRow ("disable");
        drawShortLine();
        drawRow ("low pass");
        drawRow ("high pass");
        drawShortLine();
        drawRow ("low shelf");
        drawRow ("high shelf");
        drawShortLine();
        drawRow ("brickwall");
    }
}

void RipperEQAudioProcessorEditor::resized()
{
    resizeGrip.setBounds (getWidth() - gripSize, getHeight() - gripSize, gripSize, gripSize);

    // Açık menüler eski konumda kalmasın
    contextMenuOpen = false;
    presetMenuOpen = false;
    showLinePreview = false;

    audioProcessor.editorWidth = getWidth();
    audioProcessor.editorHeight = getHeight();
}

void RipperEQAudioProcessorEditor::mouseMove (const juce::MouseEvent& e)
{
    const auto pt = e.position;

    if (contextMenuOpen || presetMenuOpen)
    {
        showLinePreview = false;
        return;
    }

    int hitIdx = findBandIndexAt (pt, knobR + 4.0f);
    if (hitIdx == -1 && hoveredId != -1)
    {
        for (int i = 0; i < (int) bands.size(); ++i)
        {
            if (bands[(size_t) i].id == hoveredId)
            {
                if (bandPos (bands[(size_t) i]).getDistanceFrom (pt) <= hoverKeepRadius)
                    hitIdx = i;
                break;
            }
        }
    }

    hoveredId = (hitIdx != -1) ? bands[(size_t) hitIdx].id : -1;

    if (hoveredId == -1 && isOverCenterLine (pt) && !isTooCloseToExistingBand (pt))
    {
        showLinePreview = true;
        linePreviewPos = { pt.x, gainToY (0.0f) };
    }
    else
    {
        showLinePreview = false;
    }
}

void RipperEQAudioProcessorEditor::mouseDown (const juce::MouseEvent& e)
{
    const auto pt = e.position;
    const auto pb = getPresetBtnRect();
    const auto& presets = RipperEQAudioProcessor::getPresets();

    if (presetMenuOpen)
    {
        const float rh = 24.0f;
        const float mh = (float) presets.size() * rh;
        const float my = pb.getBottom() + 4.0f;
        if (pt.x >= pb.getX() && pt.x <= pb.getRight() && pt.y >= my && pt.y <= my + mh)
        {
            const int idx = (int) ((pt.y - my) / rh);
            applyPreset (idx, true);
        }
        presetMenuOpen = false;
        return;
    }

    if (pb.contains (pt))
    {
        contextMenuOpen = false;
        presetMenuOpen = true;
        return;
    }

    if (contextMenuOpen)
    {
        const auto& r = contextMenuRect;
        auto it = std::find_if (bands.begin(), bands.end(), [this] (const UIBand& b) { return b.id == contextMenuBandId; });
        if (it != bands.end() && r.contains (pt))
        {
            const float rowH = 22.0f;
            const float divH = 9.0f;
            const float relY = pt.y - r.getY();

            if (relY < rowH)
            {
                pushUndoState();
                it->gainDb = 0.0f;
                it->q = 1.0f;
                if (it->type == BandType::Brickwall) it->type = BandType::Peak;
                it->disabled = false;
                syncProcessorState();
            }
            else if (relY < rowH * 2.0f)
            {
                pushUndoState();
                it->disabled = !it->disabled;
                syncProcessorState();
            }
            else if (relY >= rowH * 2.0f + divH && relY < rowH * 3.0f + divH)
            {
                pushUndoState();
                it->type = BandType::LowPass;
                it->gainDb = 0.0f;
                it->q = RipperEQAudioProcessor::defaultPassQ;
                it->disabled = false;
                syncProcessorState();
            }
            else if (relY >= rowH * 3.0f + divH && relY < rowH * 4.0f + divH)
            {
                pushUndoState();
                it->type = BandType::HighPass;
                it->gainDb = 0.0f;
                it->q = RipperEQAudioProcessor::defaultPassQ;
                it->disabled = false;
                syncProcessorState();
            }
            else if (relY >= rowH * 4.0f + divH * 2.0f && relY < rowH * 5.0f + divH * 2.0f)
            {
                pushUndoState();
                if (it->type == BandType::Brickwall) it->q = 1.0f; // brickwall'un yüksek Q değeri kalmasın
                it->type = BandType::LowShelf;
                it->disabled = false;
                syncProcessorState();
            }
            else if (relY >= rowH * 5.0f + divH * 2.0f && relY < rowH * 6.0f + divH * 2.0f)
            {
                pushUndoState();
                if (it->type == BandType::Brickwall) it->q = 1.0f;
                it->type = BandType::HighShelf;
                it->disabled = false;
                syncProcessorState();
            }
            else if (relY >= rowH * 6.0f + divH * 3.0f && relY < rowH * 7.0f + divH * 3.0f)
            {
                pushUndoState();
                it->type = BandType::Brickwall;
                it->gainDb = 0.0f;
                it->q = RipperEQAudioProcessor::brickwallQ;
                it->disabled = false;
                syncProcessorState();
            }
        }
        contextMenuOpen = false;
        return;
    }

    if (e.mods.isRightButtonDown())
    {
        const int hitIdx = findBandIndexAt (pt, knobR + 6.0f);
        if (hitIdx != -1)
        {
            const float w = 132.0f;
            const float h = 7.0f * 22.0f + 3.0f * 9.0f;
            const float x = juce::jlimit (4.0f, (float) getWidth() - w - 4.0f, pt.x);
            const float y = juce::jlimit (4.0f, (float) getHeight() - h - 4.0f, pt.y);
            contextMenuOpen = true;
            contextMenuBandId = bands[(size_t) hitIdx].id;
            contextMenuRect = { x, y, w, h };
            showLinePreview = false;
        }
        return;
    }

    if (!e.mods.isLeftButtonDown()) return;

    if (hoveredId != -1)
    {
        auto it = std::find_if (bands.begin(), bands.end(), [this] (const UIBand& b) { return b.id == hoveredId; });
        if (it != bands.end())
        {
            const auto p = bandPos (*it);
            if (closePos (p).getDistanceFrom (pt) <= actionR + 4.0f)
            {
                pushUndoState();
                removeBandWithAnimation (it->id);
                return;
            }
            if (hpPos (p).getDistanceFrom (pt) <= actionR + 4.0f)
            {
                // Sadece dinlemek geri al listesine eklenmez; sürüklenirse mouseDrag ekler
                historyCapturedForDrag = false;
                showLinePreview = false;
                activeId = it->id;
                dragMode = DragMode::Solo;
                soloDragOffset = p - pt; // sürüklerken knob ikonun olduğu yere zıplamasın
                updateSoloState();
                return;
            }
        }
    }

    const int hitIdx = findBandIndexAt (pt, knobR + 5.0f);
    if (hitIdx != -1)
    {
        if (e.mods.isAltDown())
        {
            pushUndoState();
            removeBandWithAnimation (bands[(size_t) hitIdx].id);
            return;
        }
        pushUndoState();
        historyCapturedForDrag = true;
        showLinePreview = false;
        activeId = bands[(size_t) hitIdx].id;
        dragMode = DragMode::Dragging;
        return;
    }

    const auto graph = getGraphRect();
    if (graph.contains (pt) && !isTooCloseToExistingBand (pt))
    {
        pushUndoState();
        historyCapturedForDrag = true;

        BandType bandType = BandType::Peak;
        float initialGain = isOverCenterLine (pt) ? 0.0f : yToGain (pt.y);
        if (getEdgeZoneInfo (pt, bandType, initialGain)) {}

        const float initialQ = (bandType == BandType::LowPass || bandType == BandType::HighPass)
            ? RipperEQAudioProcessor::defaultPassQ
            : 1.0f;

        UIBand newBand { nextId++, xToFreq (pt.x), initialGain, initialQ, bandType, false, 0.05f, initialQ };
        bands.push_back (newBand);
        activeId = newBand.id;
        hoveredId = newBand.id;
        showLinePreview = false;
        dragMode = DragMode::Creating;
        syncProcessorState();
    }
}

void RipperEQAudioProcessorEditor::mouseDrag (const juce::MouseEvent& e)
{
    if (dragMode == DragMode::None || activeId == -1) return;

    if (!historyCapturedForDrag)
    {
        pushUndoState();
        historyCapturedForDrag = true;
    }

    auto it = std::find_if (bands.begin(), bands.end(), [this] (const UIBand& b) { return b.id == activeId; });
    if (it == bands.end()) return;

    const auto pt = (dragMode == DragMode::Solo) ? e.position + soloDragOffset : e.position;
    it->freq = juce::jlimit (RipperEQAudioProcessor::minFreqHz, RipperEQAudioProcessor::maxFreqHz, xToFreq (pt.x));

    if (dragMode != DragMode::Solo)
    {
        if (it->type == BandType::Brickwall)
        {
            it->gainDb = 0.0f;
        }
        else if (it->type == BandType::LowPass || it->type == BandType::HighPass)
        {
            const float rawGain = yToGain (pt.y);
            it->gainDb = (std::abs (rawGain) < 1.2f) ? 0.0f : juce::jlimit (-8.0f, 8.0f, rawGain);
        }
        else
        {
            it->gainDb = juce::jlimit (RipperEQAudioProcessor::minGainDb, RipperEQAudioProcessor::maxGainDb, yToGain (pt.y));
        }
    }

    syncProcessorState();
}

void RipperEQAudioProcessorEditor::mouseUp (const juce::MouseEvent&)
{
    activeId = -1;
    dragMode = DragMode::None;
    historyCapturedForDrag = false;
    updateSoloState(); // kulaklık bırakıldı
}

void RipperEQAudioProcessorEditor::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    const int idx = (hoveredId != -1)
        ? [&] () {
            for (int i = 0; i < (int) bands.size(); ++i)
                if (bands[(size_t) i].id == hoveredId) return i;
            return -1;
        }()
        : findBandIndexAt (e.position, knobR + 6.0f);

    if (idx == -1) return;
    auto& b = bands[(size_t) idx];
    if (b.type == BandType::Brickwall) return;

    pushUndoState();
    const float delta = (wheel.deltaY > 0.0f) ? 0.55f : -0.55f;
    b.q = juce::jlimit (RipperEQAudioProcessor::minQ, RipperEQAudioProcessor::maxQ, b.q + delta);
    syncProcessorState();
}

void RipperEQAudioProcessorEditor::mouseExit (const juce::MouseEvent&)
{
    showLinePreview = false;
    if (dragMode == DragMode::None) hoveredId = -1;
}

bool RipperEQAudioProcessorEditor::keyPressed (const juce::KeyPress& key)
{
    const auto mods = key.getModifiers();
    const auto ch = juce::CharacterFunctions::toLowerCase (key.getTextCharacter());

    if (mods.isCommandDown() && mods.isAltDown() && ch == 'z')
    {
        performRedo();
        return true;
    }
    if (mods.isCommandDown() && !mods.isAltDown() && ch == 'z')
    {
        performUndo();
        return true;
    }
    if (mods.isCommandDown() && !mods.isAltDown() && ch == 'y')
    {
        performRedo();
        return true;
    }
    return false;
}
