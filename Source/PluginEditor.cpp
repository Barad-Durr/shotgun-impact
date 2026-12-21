#include "PluginEditor.h"

using namespace ui;

namespace
{
const char* kHintTitle[pFxBase] = {
    "PUNCH", "KICK", "KICK  \xc2\xb7  TUNE", "MECHANISM", "MECHANISM  \xc2\xb7  BRIGHT", "MECHANISM  \xc2\xb7  WIDTH", "MECHANISM  \xc2\xb7  LENGTH",
    "BODY", "BODY  \xc2\xb7  WIDTH", "TAIL", "TAIL  \xc2\xb7  SIZE", "TAIL  \xc2\xb7  WIDTH", "TAIL  \xc2\xb7  LENGTH", "DISTANCE", "GLUE", "MIX"
};
const char* kHintText[pFxBase] = {
    "Makes the hit of your shot harder and sharper.",
    "Adds a deep low boom under the shot. Turn right for more.",
    "Lower = deeper, slower thump.  Higher = tighter, punchier.",
    "Weapon handling: reloads, magazine, slide, bolt, pump, trigger. Pick the weapon and the action in the sound box.",
    "Left = duller, softer metal.  Right = brighter, sharper clicks.",
    "Left = narrow (mono).  Middle = natural.  Right = extra wide.",
    "How slowly the hands work: 1 s quick ... 4 s calm, with natural pauses between the steps (a reload has the most room).",
    "Adds meat in the middle, so thin shots sound fuller.",
    "Left = narrow (mono).  Middle = natural.  Right = extra wide.",
    "Adds the echo and room that follows the shot.",
    "Small = tight room.  Large = big open space with a long echo.",
    "Left = narrow (mono).  Middle = natural.  Right = extra wide.",
    "How long the tail runs: 1 to 5 seconds.",
    "Moves the shot away from you: quieter, duller, later, more echo.",
    "Squeezes all layers into one solid shot. Higher = tighter and louder.",
    "Blend between your original shot (left) and the processed sound (right)."
};

juce::Colour hintColourFor(int idx)
{
    if (idx < 0) return kAccent;
    if (idx <= pPunch) return kPunch;
    if (idx <= pKickTune) return kKick;
    if (idx <= pCrackLen) return kCrack;
    if (idx <= pBodyWidth) return kBody;
    if (idx <= pTailLen) return kTail;
    if (idx == pDistance) return kDist;
    return kGlue;
}

void paintBullet(juce::Graphics& g, float x, float y, float h, juce::Colour c)
{
    const float w = h * 0.34f;
    juce::Path tip;
    tip.startNewSubPath(x, y + h * 0.45f);
    tip.cubicTo(x, y + h * 0.02f, x + w, y + h * 0.02f, x + w, y + h * 0.45f);
    tip.closeSubPath();
    g.setColour(c.darker(0.25f));
    g.fillPath(tip);
    g.setColour(c);
    g.fillRect(x, y + h * 0.42f, w, h * 0.5f);
    g.setColour(c.darker(0.7f));
    g.fillRect(x, y + h * 0.92f, w, h * 0.08f);
}
} // namespace

// =====================================================================================
ShotLook::ShotLook()
{
    setColour(juce::PopupMenu::backgroundColourId, kPanel);
    setColour(juce::PopupMenu::textColourId, kText);
    setColour(juce::PopupMenu::headerTextColourId, kDim);
    setColour(juce::PopupMenu::highlightedBackgroundColourId, juce::Colour(90, 34, 26));
    setColour(juce::PopupMenu::highlightedTextColourId, juce::Colours::white);
}

void ShotLook::drawRotarySlider(juce::Graphics& g, int x, int y, int width, int height, float sliderPos,
                                float startAngle, float endAngle, juce::Slider& s)
{
    const auto c = juce::Rectangle<float>((float) x, (float) y, (float) width, (float) height).getCentre();
    const float r = (float) juce::jmin(width, height) * 0.5f - 2.0f;
    const float th = juce::jmax(2.5f, r * 0.13f);
    const float ar = r - th * 0.5f;
    const juce::Colour col = s.findColour(juce::Slider::rotarySliderFillColourId);

    juce::Path track;
    track.addCentredArc(c.x, c.y, ar, ar, 0.0f, startAngle, endAngle, true);
    g.setColour(juce::Colour(44, 47, 54));
    g.strokePath(track, juce::PathStrokeType(th, juce::PathStrokeType::curved, juce::PathStrokeType::butt));

    const float ang = startAngle + sliderPos * (endAngle - startAngle);
    if (sliderPos > 0.002f)
    {
        juce::Path val;
        val.addCentredArc(c.x, c.y, ar, ar, 0.0f, startAngle, ang, true);
        g.setColour(col);
        g.strokePath(val, juce::PathStrokeType(th, juce::PathStrokeType::curved, juce::PathStrokeType::butt));
    }

    const float ri = r - th - 3.0f;
    g.setColour(juce::Colour(28, 30, 34));
    g.fillEllipse(c.x - ri, c.y - ri, ri * 2.0f, ri * 2.0f);
    g.setColour(s.isMouseOverOrDragging() ? col.withAlpha(0.8f) : juce::Colour(52, 55, 62));
    g.drawEllipse(c.x - ri, c.y - ri, ri * 2.0f, ri * 2.0f, 1.2f);

    const float x0 = c.x + std::sin(ang) * ri * 0.30f, y0 = c.y - std::cos(ang) * ri * 0.30f;
    const float x1 = c.x + std::sin(ang) * ri * 0.92f, y1 = c.y - std::cos(ang) * ri * 0.92f;
    g.setColour(juce::Colour(240, 240, 236));
    g.drawLine(x0, y0, x1, y1, juce::jmax(1.6f, r * 0.05f));
}

void ShotLook::drawPopupMenuBackground(juce::Graphics& g, int width, int height)
{
    g.fillAll(kPanel);
    g.setColour(kLine.brighter(0.3f));
    g.drawRect(0, 0, width, height, 1);
}

// =====================================================================================
KnobBox::KnobBox(juce::AudioProcessorValueTreeState& apvts, int paramIndex, const juce::String& label,
                 juce::Colour colour, bool big)
    : index(paramIndex), text(label), col(colour), isBig(big)
{
    slider.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    slider.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    slider.setRotaryParameters(juce::degreesToRadians(225.0f), juce::degreesToRadians(495.0f), true);
    slider.setColour(juce::Slider::rotarySliderFillColourId, col);
    slider.setDoubleClickReturnValue(true, (double) paramDefs()[paramIndex].def);
    addAndMakeVisible(slider);
    attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
        apvts, paramDefs()[paramIndex].id, slider);
    slider.onValueChange = [this] { repaint(); if (onChange) onChange(); };
    slider.addMouseListener(this, false);
}

void KnobBox::resized()
{
    if (isBig) slider.setBounds(6, 0, 88, 88);
    else slider.setBounds(10, 0, 34, 34);
}

void KnobBox::paint(juce::Graphics& g)
{
    const int v = (int) std::lround(slider.getValue() * 100.0);
    if (isBig)
    {
        g.setColour(kText);
        g.setFont(font(11.0f));
        g.drawText(text, 0, 96, getWidth(), 14, juce::Justification::centred, false);
        g.setColour(col);
        g.setFont(font(15.0f));
        g.drawText(juce::String(v), 0, 112, getWidth(), 18, juce::Justification::centred, false);
    }
    else
    {
        g.setColour(kText);
        g.setFont(font(9.0f));
        g.drawText(text, 0, 40, getWidth(), 12, juce::Justification::centred, false);
        g.setColour(kDim);
        g.setFont(font(10.0f));
        g.drawText(format ? format(slider.getValue()) : juce::String(v), 0, 54, getWidth(), 13, juce::Justification::centred, false);
    }
}

// =====================================================================================
namespace
{
const char* kEnvLong[sgi::kNumEnv] = {
    "FIELD  -  open field", "FOREST  -  trees all around", "STREET  -  between buildings", "ROOM  -  small room",
    "HALL  -  big hall", "HANGAR  -  metal hangar", "TUNNEL  -  long echo", "CAVE  -  stone and dark"
};
constexpr int kArrowW = 20;
}

void SoundBox::paint(juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat().reduced(0.5f);
    g.setColour(juce::Colour(11, 12, 14));
    g.fillRoundedRectangle(b, 6.0f);
    g.setColour(hover ? col : juce::Colour(58, 62, 70));
    g.drawRoundedRectangle(b, 6.0f, hover ? 1.4f : 1.0f);

    const juce::String name = proc.getSoundName(layer);
    const bool synth = name.isEmpty();
    const juce::String synthName = layer == sgi::LTail ? juce::String("SYNTH ") + sgi::envName(proc.getTailEnv())
                                 : layer == sgi::LCrack ? juce::String(sgi::mechModeName(proc.getMechMode())) + juce::String(" \xc2\xb7 ") + sgi::mechPartName(proc.getMechMode(), proc.getMechPart())
                                                        : juce::String("SYNTH ") + layerName(layer);
    const int w = getWidth(), h = getHeight();

    // the two arrows: next / previous variant (or next / previous file of the folder)
    g.setColour(col);
    for (int side = 0; side < 2; ++side)
    {
        const float cx = side == 0 ? (float) kArrowW * 0.5f + 1.0f : (float) w - (float) kArrowW * 0.5f - 1.0f;
        const float cy = (float) h * 0.5f, s = side == 0 ? -1.0f : 1.0f;
        juce::Path tri;
        tri.addTriangle(cx - s * 3.0f, cy - 4.5f, cx - s * 3.0f, cy + 4.5f, cx + s * 3.5f, cy);
        g.fillPath(tri);
    }
    g.setColour(juce::Colour(40, 43, 49));
    g.fillRect((float) kArrowW, 5.0f, 1.0f, (float) h - 10.0f);
    g.fillRect((float) (w - kArrowW), 5.0f, 1.0f, (float) h - 10.0f);

    const juce::Rectangle<int> zone(kArrowW + 6, 0, w - 2 * kArrowW - 12, h);
    g.setColour(synth ? col : kText);
    g.setFont(font(10.0f));
    if (synth)
    {
        g.drawFittedText(synthName, zone.withTrimmedRight(14), juce::Justification::centredLeft, 1, 0.75f);
        g.setColour(kDim);
        g.setFont(font(9.0f));
        g.drawText(juce::String(proc.getVariant(layer) + 1), zone, juce::Justification::centredRight, false);
    }
    else
        g.drawFittedText(name, zone, juce::Justification::centredLeft, 1, 0.75f);
}

void SoundBox::mouseDown(const juce::MouseEvent& e)
{
    const int x = e.getPosition().x;
    if (x < kArrowW || x > getWidth() - kArrowW)
    {
        const int dir = x < kArrowW ? -1 : 1;
        if (proc.getSoundName(layer).isEmpty()) proc.stepVariant(layer, dir);
        else proc.stepSound(layer, dir);
        repaint();
        return;
    }
    showMenu();
}

void SoundBox::showMenu()
{
    juce::PopupMenu m;
    const juce::String current = proc.getSoundName(layer);
    const juce::StringArray names = proc.listSounds(layer);
    if (layer == sgi::LTail)
    {
        for (int e = 0; e < sgi::kNumEnv; ++e)
            m.addItem(10 + e, juce::String::fromUTF8(kEnvLong[e]), true, current.isEmpty() && proc.getTailEnv() == e);
    }
    else if (layer == sgi::LCrack)
    {
        // first the weapon, then the part of it: a sub menu for every weapon
        for (int k = 0; k < sgi::mechModeCount(); ++k)
        {
            juce::PopupMenu sub;
            for (int pt = 0; pt < sgi::mechPartCount(k); ++pt)
                sub.addItem(100000 + k * 100 + pt, sgi::mechPartName(k, pt), true,
                            current.isEmpty() && proc.getMechMode() == k && proc.getMechPart() == pt);
            m.addSubMenu(sgi::mechModeName(k), sub, true);
        }
    }
    else
        m.addItem(1, juce::String("SYNTH ") + layerName(layer), true, current.isEmpty());
    m.addSeparator();
    for (int i = 0; i < names.size(); ++i)
        m.addItem(100 + i, names[i], true, names[i] == current);
    if (names.isEmpty())
        m.addItem(9001, "(no sounds in the folder yet)", false, false);
    m.addSeparator();
    m.addItem(9000, "+  Add my sounds...");

    juce::Component::SafePointer<SoundBox> safe(this);
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withMinimumWidth(juce::jmax(200, getWidth())),
                    [safe, names](int result)
                    {
                        if (safe == nullptr || result == 0)
                            return;
                        if (result == 1) safe->proc.selectSound(safe->layer, juce::String());
                        else if (result >= 10 && result < 10 + sgi::kNumEnv)
                        {
                            safe->proc.setTailEnv(result - 10);
                            safe->proc.selectSound(safe->layer, juce::String());
                        }
                        else if (result >= 100000)
                        {
                            safe->proc.setMechMode((result - 100000) / 100);
                            safe->proc.setMechPart((result - 100000) % 100);
                            safe->proc.selectSound(safe->layer, juce::String());
                        }
                        else if (result == 9000) safe->chooseFolder();
                        else if (result >= 100 && result < 9000 && (result - 100) < names.size())
                            safe->proc.selectSound(safe->layer, names[result - 100]);
                        safe->repaint();
                    });
}

void SoundBox::chooseFolder()
{
    chooser = std::make_unique<juce::FileChooser>(
        juce::String("Choose the folder with your ") + juce::String(layerName(layer)).toLowerCase() + " sounds",
        proc.getSoundFolder(layer), "*");
    juce::Component::SafePointer<SoundBox> safe(this);
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                         [safe](const juce::FileChooser& fc)
                         {
                             if (safe == nullptr)
                                 return;
                             const juce::File f = fc.getResult();
                             if (f.isDirectory())
                             {
                                 safe->proc.setSoundFolder(safe->layer, f);
                                 juce::MessageManager::callAsync([safe] { if (safe != nullptr) safe->showMenu(); });
                             }
                         });
}

// =====================================================================================
ShotScreen::ShotScreen(ShotgunProcessor& p) : proc(p)
{
    startTimerHz(30);
}

void ShotScreen::timerCallback()
{
    const int c = proc.getEngine().shotCount.load(std::memory_order_relaxed);
    if (c != lastCount) { lastCount = c; framesLeft = 100; }
    if (framesLeft > 0) { --framesLeft; repaint(); }
}

void ShotScreen::paint(juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat();
    g.setColour(juce::Colour(14, 15, 17));
    g.fillRoundedRectangle(b, 8.0f);
    g.setColour(kLine);
    g.drawRoundedRectangle(b.reduced(0.5f), 8.0f, 1.0f);

    g.setFont(font(10.0f));
    g.setColour(kDim);
    g.drawText("YOUR SHOT + ADDED LAYERS", 14, 8, 300, 14, juce::Justification::centredLeft, false);

    // legend
    const char* nm[5] = { "PUNCH", "KICK", "MECH", "BODY", "TAIL" };
    const juce::Colour lc[5] = { kPunch, kKick, kCrack, kBody, kTail };
    float lx = (float) getWidth() - 5.0f * 70.0f - 10.0f;
    for (int k = 0; k < 5; ++k)
    {
        g.setColour(lc[k]);
        g.fillEllipse(lx, 11.0f, 7.0f, 7.0f);
        g.setColour(kDim);
        g.setFont(font(9.0f));
        g.drawText(nm[k], (int) lx + 11, 8, 56, 14, juce::Justification::centredLeft, false);
        lx += 70.0f;
    }

    const auto area = juce::Rectangle<float>(20.0f, 30.0f, (float) getWidth() - 40.0f, (float) getHeight() - 42.0f);
    const float cy = area.getCentreY(), half = area.getHeight() * 0.5f;
    auto& e = proc.getEngine();

    if (e.shotCount.load(std::memory_order_relaxed) == 0)
    {
        g.setColour(juce::Colour(60, 62, 68));
        g.drawHorizontalLine((int) cy, area.getX(), area.getRight());
        g.setColour(kDim);
        g.setFont(font(13.0f));
        g.drawText("Play a gunshot through the plugin and its layers appear here.", area.toNearestInt(),
                   juce::Justification::centred, false);
        return;
    }

    float mx = 0.05f;
    for (int k = 0; k < 6; ++k)
        for (int i = 0; i < sgi::kBins; ++i)
            mx = juce::jmax(mx, e.bins[(size_t) k][(size_t) i].load(std::memory_order_relaxed));

    const int order[6] = { 5, 4, 3, 2, 1, 0 };
    const juce::Colour colours[6] = { kPunch, kKick, kCrack, kBody, kTail, juce::Colour(214, 210, 200) };
    for (int oi = 0; oi < 6; ++oi)
    {
        const int k = order[oi];
        juce::Path p;
        p.startNewSubPath(area.getX(), cy);
        for (int i = 0; i < sgi::kBins; ++i)
        {
            const float x = area.getX() + area.getWidth() * (float) i / (float) (sgi::kBins - 1);
            const float a = juce::jmin(1.0f, e.bins[(size_t) k][(size_t) i].load(std::memory_order_relaxed) / mx) * half;
            p.lineTo(x, cy - a);
        }
        for (int i = sgi::kBins - 1; i >= 0; --i)
        {
            const float x = area.getX() + area.getWidth() * (float) i / (float) (sgi::kBins - 1);
            const float a = juce::jmin(1.0f, e.bins[(size_t) k][(size_t) i].load(std::memory_order_relaxed) / mx) * half;
            p.lineTo(x, cy + a);
        }
        p.closeSubPath();
        g.setColour(colours[k].withAlpha(k == 5 ? 0.30f : 0.78f));
        g.fillPath(p);
    }
    g.setColour(juce::Colour(70, 70, 74));
    g.drawHorizontalLine((int) cy, area.getX(), area.getRight());
}

// =====================================================================================
namespace
{
constexpr float kEqPad = 7.0f;
constexpr float kEqRange = 18.0f; // the graph shows +-18 dB
}

EqBox::EqBox(juce::AudioProcessorValueTreeState& a, int layerIndex, juce::Colour c)
    : apvts(a), layer(layerIndex), col(c)
{
    startTimerHz(15);
}

float EqBox::get(int field) const
{
    return apvts.getRawParameterValue(paramDefs()[fxIndex(layer, field)].id)->load();
}

void EqBox::set(int field, float v)
{
    if (auto* p = apvts.getParameter(paramDefs()[fxIndex(layer, field)].id))
        p->setValueNotifyingHost(juce::jlimit(0.0f, 1.0f, v));
}

float EqBox::xOfHz(float hz) const
{
    const float t = std::log10(std::max(20.0f, hz) / 20.0f) / 3.0f;
    return kEqPad + juce::jlimit(0.0f, 1.0f, t) * ((float) getWidth() - 2.0f * kEqPad);
}

float EqBox::hzOfX(float x) const
{
    const float t = juce::jlimit(0.0f, 1.0f, (x - kEqPad) / ((float) getWidth() - 2.0f * kEqPad));
    return 20.0f * std::pow(1000.0f, t);
}

float EqBox::yOfDb(float db) const
{
    const float half = (float) getHeight() * 0.5f;
    return half - juce::jlimit(-kEqRange, kEqRange, db) / kEqRange * (half - kEqPad);
}

float EqBox::dbOfY(float y) const
{
    const float half = (float) getHeight() * 0.5f;
    return juce::jlimit(-kEqRange, kEqRange, (half - y) / (half - kEqPad) * kEqRange);
}

float EqBox::curveDb(float hz) const
{
    const float sr = 48000.0f;
    float db = 0.0f;
    const float low = get(fLow), high = get(fHigh), fr = get(fFreq), gn = get(fGain);
    if (low > 0.004f) { sgi::dsp::Biquad b; b.set(1, sgi::fxmap::lowHz(low), sgi::fxmap::kCutQ, sr); db += b.magDb(hz, sr); }
    if (high < 0.996f) { sgi::dsp::Biquad b; b.set(0, sgi::fxmap::highHz(high), sgi::fxmap::kCutQ, sr); db += b.magDb(hz, sr); }
    if (std::fabs(sgi::fxmap::bellDb(gn)) > 0.05f) { sgi::dsp::Biquad b; b.setPeak(sgi::fxmap::bellHz(fr), sgi::fxmap::kBellQ, sgi::fxmap::bellDb(gn), sr); db += b.magDb(hz, sr); }
    return db;
}

void EqBox::timerCallback()
{
    const float sum = get(fLow) * 1.0f + get(fHigh) * 3.1f + get(fFreq) * 7.3f + get(fGain) * 13.7f;
    if (std::fabs(sum - lastSum) > 1.0e-6f) { lastSum = sum; repaint(); }
}

int EqBox::nearestHandle(float x, float y) const
{
    const float lowHz = get(fLow) > 0.004f ? sgi::fxmap::lowHz(get(fLow)) : 20.0f;
    const float highHz = get(fHigh) < 0.996f ? sgi::fxmap::highHz(get(fHigh)) : 20000.0f;
    const float hx[3] = { xOfHz(lowHz), xOfHz(sgi::fxmap::bellHz(get(fFreq))), xOfHz(highHz) };
    const float hy[3] = { yOfDb(curveDb(lowHz)), yOfDb(sgi::fxmap::bellDb(get(fGain))), yOfDb(curveDb(highHz)) };
    int best = -1;
    float bestD = 16.0f * 16.0f;
    for (int i = 0; i < 3; ++i)
    {
        const float d = (hx[i] - x) * (hx[i] - x) + (hy[i] - y) * (hy[i] - y);
        if (d < bestD) { bestD = d; best = i; }
    }
    return best;
}

void EqBox::paint(juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat();
    g.setColour(juce::Colour(11, 12, 14));
    g.fillRoundedRectangle(b, 6.0f);
    g.setColour(juce::Colour(40, 43, 49));
    g.drawRoundedRectangle(b.reduced(0.5f), 6.0f, 1.0f);

    // grid: 100 Hz, 1 kHz, 10 kHz and 0 dB
    g.setColour(juce::Colour(27, 29, 34));
    for (float hz : { 100.0f, 1000.0f, 10000.0f }) g.drawVerticalLine((int) xOfHz(hz), 3.0f, b.getBottom() - 3.0f);
    g.setColour(juce::Colour(44, 47, 54));
    g.drawHorizontalLine((int) yOfDb(0.0f), kEqPad, b.getRight() - kEqPad);

    juce::Path line, fill;
    const int steps = 64;
    const float y0 = yOfDb(0.0f);
    fill.startNewSubPath(xOfHz(20.0f), y0);
    for (int i = 0; i <= steps; ++i)
    {
        const float hz = 20.0f * std::pow(1000.0f, (float) i / (float) steps);
        const float x = xOfHz(hz), y = yOfDb(curveDb(hz));
        if (i == 0) line.startNewSubPath(x, y); else line.lineTo(x, y);
        fill.lineTo(x, y);
    }
    fill.lineTo(xOfHz(20000.0f), y0);
    fill.closeSubPath();
    g.setColour(col.withAlpha(0.20f));
    g.fillPath(fill);
    g.setColour(col);
    g.strokePath(line, juce::PathStrokeType(1.8f));

    // the three dots
    const bool lowOn = get(fLow) > 0.004f, highOn = get(fHigh) < 0.996f;
    const float lowHz = lowOn ? sgi::fxmap::lowHz(get(fLow)) : 20.0f;
    const float highHz = highOn ? sgi::fxmap::highHz(get(fHigh)) : 20000.0f;
    const float hx[3] = { xOfHz(lowHz), xOfHz(sgi::fxmap::bellHz(get(fFreq))), xOfHz(highHz) };
    const float hy[3] = { yOfDb(curveDb(lowHz)), yOfDb(sgi::fxmap::bellDb(get(fGain))), yOfDb(curveDb(highHz)) };
    const bool on[3] = { lowOn, std::fabs(sgi::fxmap::bellDb(get(fGain))) > 0.05f, highOn };
    for (int i = 0; i < 3; ++i)
    {
        const float r = dragging == i ? 5.5f : 4.5f;
        g.setColour(juce::Colour(11, 12, 14));
        g.fillEllipse(hx[i] - r - 1.5f, hy[i] - r - 1.5f, 2 * r + 3.0f, 2 * r + 3.0f);
        g.setColour(on[i] ? col : kDim);
        if (on[i] || dragging == i) g.fillEllipse(hx[i] - r, hy[i] - r, 2 * r, 2 * r);
        else g.drawEllipse(hx[i] - r, hy[i] - r, 2 * r, 2 * r, 1.4f);
    }

    // numbers: what is cut or boosted, and where
    auto fmtHz = [](float hz) { return hz < 1000.0f ? juce::String((int) std::lround(hz)) + " Hz" : juce::String(hz / 1000.0f, hz < 10000.0f ? 1 : 0) + " k"; };
    const float bellDb = sgi::fxmap::bellDb(get(fGain));
    const juce::String tLow = lowOn ? "LOW CUT " + fmtHz(lowHz) : "LOW CUT off";
    const juce::String tHigh = highOn ? "HIGH CUT " + fmtHz(highHz) : "HIGH CUT off";
    const juce::String tBell = on[1] ? (bellDb > 0 ? "+" : "") + juce::String(bellDb, 1) + " dB  " + fmtHz(sgi::fxmap::bellHz(get(fFreq))) : "BELL off";
    g.setFont(font(8.0f));
    const juce::Colour offc(78, 82, 90);
    g.setColour(dragging == 0 ? kText : (lowOn ? kText.withAlpha(0.85f) : offc));
    g.drawText(tLow, 5, 2, getWidth() / 2 + 8, 10, juce::Justification::centredLeft, false);
    g.setColour(dragging == 2 ? kText : (highOn ? kText.withAlpha(0.85f) : offc));
    g.drawText(tHigh, getWidth() / 2 - 8, 2 + 10, getWidth() / 2 + 3, 10, juce::Justification::centredRight, false);
    g.setColour(dragging == 1 ? kText : (on[1] ? kText.withAlpha(0.85f) : offc));
    g.drawText(tBell, 5, getHeight() - 12, getWidth() - 10, 10, juce::Justification::centredLeft, false);
}

void EqBox::mouseDown(const juce::MouseEvent& e)
{
    const auto pos = e.getPosition();
    dragging = nearestHandle((float) pos.x, (float) pos.y);
    if (dragging < 0) dragging = 1; // a click in empty space moves the middle dot there
    const int fields[2][2] = { { fLow, -1 }, { fFreq, fGain } };
    const int fs[3][2] = { { fields[0][0], -1 }, { fields[1][0], fields[1][1] }, { fHigh, -1 } };
    for (int j = 0; j < 2; ++j)
        if (fs[dragging][j] >= 0)
            if (auto* p = apvts.getParameter(paramDefs()[fxIndex(layer, fs[dragging][j])].id)) p->beginChangeGesture();
    mouseDrag(e);
    repaint();
}

void EqBox::mouseDrag(const juce::MouseEvent& e)
{
    if (dragging < 0) return;
    const auto pos = e.getPosition();
    const float hz = hzOfX((float) pos.x);
    if (dragging == 0) set(fLow, std::log(std::max(20.0f, hz) / 20.0f) / std::log(100.0f));
    else if (dragging == 2) set(fHigh, std::log(std::max(200.0f, hz) / 200.0f) / std::log(100.0f));
    else
    {
        set(fFreq, std::log(std::max(40.0f, hz) / 40.0f) / std::log(400.0f));
        set(fGain, dbOfY((float) pos.y) / 36.0f + 0.5f);
    }
}

void EqBox::mouseUp(const juce::MouseEvent&)
{
    if (dragging >= 0)
    {
        const int fs[3][2] = { { fLow, -1 }, { fFreq, fGain }, { fHigh, -1 } };
        for (int j = 0; j < 2; ++j)
            if (fs[dragging][j] >= 0)
                if (auto* p = apvts.getParameter(paramDefs()[fxIndex(layer, fs[dragging][j])].id)) p->endChangeGesture();
    }
    dragging = -1;
    repaint();
}

void EqBox::mouseDoubleClick(const juce::MouseEvent& e)
{
    const auto pos = e.getPosition();
    const int h = nearestHandle((float) pos.x, (float) pos.y);
    if (h == 0) set(fLow, 0.0f);
    else if (h == 2) set(fHigh, 1.0f);
    else if (h == 1) { set(fGain, 0.5f); set(fFreq, 0.5f); }
    repaint();
}

// =====================================================================================
LayerButton::LayerButton(juce::AudioProcessorValueTreeState& a, int layerIndex, bool isSolo)
    : apvts(a), layer(layerIndex), solo(isSolo)
{
    startTimerHz(10);
}

bool LayerButton::isOn() const
{
    return apvts.getRawParameterValue(paramDefs()[fxIndex(layer, solo ? fSolo : fMute)].id)->load() > 0.5f;
}

void LayerButton::mouseDown(const juce::MouseEvent&)
{
    if (auto* p = apvts.getParameter(paramDefs()[fxIndex(layer, solo ? fSolo : fMute)].id))
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost(isOn() ? 0.0f : 1.0f);
        p->endChangeGesture();
    }
    repaint();
}

void LayerButton::paint(juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat().reduced(0.5f);
    const bool on = isOn();
    const juce::Colour c = solo ? juce::Colour(255, 200, 60) : juce::Colour(235, 72, 52);
    if (on)
    {
        g.setColour(c);
        g.fillRoundedRectangle(b, 4.0f);
    }
    else
    {
        g.setColour(hover ? c.withAlpha(0.8f) : juce::Colour(58, 62, 70));
        g.drawRoundedRectangle(b, 4.0f, 1.2f);
    }
    g.setColour(on ? juce::Colour(14, 15, 17) : (hover ? c : kDim));
    g.setFont(font(10.0f));
    g.drawText(solo ? "S" : "M", getLocalBounds(), juce::Justification::centred, false);
}

// =====================================================================================
void ExportButton::paint(juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat().reduced(0.5f);
    g.setColour(flash ? col : juce::Colour(11, 12, 14));
    g.fillRoundedRectangle(b, 6.0f);
    g.setColour(hover || flash ? col : juce::Colour(58, 62, 70));
    g.drawRoundedRectangle(b, 6.0f, hover ? 1.4f : 1.0f);
    const juce::Colour ink = flash ? juce::Colour(14, 15, 17) : (hover ? col : kText);
    // arrow pointing down into a tray
    const float cx = 15.0f, cy = (float) getHeight() * 0.5f;
    g.setColour(ink);
    g.drawLine(cx, cy - 7.0f, cx, cy + 2.0f, 1.8f);
    juce::Path tri;
    tri.addTriangle(cx - 4.5f, cy - 1.0f, cx + 4.5f, cy - 1.0f, cx, cy + 4.5f);
    g.fillPath(tri);
    g.drawLine(cx - 6.0f, cy + 8.0f, cx + 6.0f, cy + 8.0f, 1.8f);
    g.setFont(font(11.0f));
    g.drawText(flash ? "SAVED" : "WAV", 26, 0, getWidth() - 28, getHeight(), juce::Justification::centred, false);
}

void ExportButton::done(bool ok)
{
    if (onHover) onHover((ok ? 600 : 500) + layer);
    flash = ok;
    if (ok) startTimer(1200);
    repaint();
}

void ExportButton::mouseDrag(const juce::MouseEvent& e)
{
    if (dragStarted || e.mods.isPopupMenu() || e.getDistanceFromDragStart() < 6)
        return;
    dragStarted = true;
    const juce::File f = proc.defaultExportFile(layer);
    if (!proc.exportLayerTo(layer, f))
    {
        done(false);
        return;
    }
    done(true);
    juce::DragAndDropContainer::performExternalDragDropOfFiles(juce::StringArray(f.getFullPathName()), false, this);
}

void ExportButton::mouseUp(const juce::MouseEvent& e)
{
    if (dragStarted || e.getDistanceFromDragStart() >= 6)
        return;
    juce::Component::SafePointer<ExportButton> safe(this);
    if (e.mods.isPopupMenu()) // right click: where do the files go?
    {
        juce::PopupMenu m;
        m.addItem(1, "Choose the export folder...");
        m.addItem(2, "Show the export folder");
        m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this),
                        [safe](int result)
                        {
                            if (safe == nullptr || result == 0)
                                return;
                            if (result == 2)
                            {
                                safe->proc.getExportFolder().createDirectory();
                                safe->proc.getExportFolder().revealToUser();
                                return;
                            }
                            safe->chooser = std::make_unique<juce::FileChooser>("Choose the folder for the exported WAV files", safe->proc.getExportFolder(), "*");
                            safe->chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                                                       [safe](const juce::FileChooser& fc)
                                                       {
                                                           if (safe == nullptr || !fc.getResult().isDirectory())
                                                               return;
                                                           safe->proc.setExportFolder(fc.getResult());
                                                           if (safe->onHover) safe->onHover(700 + safe->layer);
                                                       });
                        });
        return;
    }
    chooser = std::make_unique<juce::FileChooser>("Save this sound as a WAV file", proc.defaultExportFile(layer), "*.wav");
    chooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                             | juce::FileBrowserComponent::warnAboutOverwriting,
                         [safe](const juce::FileChooser& fc)
                         {
                             if (safe == nullptr)
                                 return;
                             const juce::File f = fc.getResult();
                             if (f == juce::File())
                                 return;
                             const juce::File target = f.withFileExtension("wav");
                             if (safe->proc.exportLayerTo(safe->layer, target))
                                 safe->proc.setExportFolder(target.getParentDirectory()); // next time start here
                             safe->done(target.existsAsFile());
                         });
}

// =====================================================================================
ChipToggle::ChipToggle(juce::AudioProcessorValueTreeState& a, int layerIndex, int fieldIndex, const char* name, juce::Colour c)
    : apvts(a), layer(layerIndex), field(fieldIndex), text(name), col(c)
{
    lastState = isOn();
    startTimerHz(10);
}

bool ChipToggle::isOn() const
{
    return apvts.getRawParameterValue(paramDefs()[fxIndex(layer, field)].id)->load() > 0.5f;
}

void ChipToggle::timerCallback()
{
    const bool now = isOn();
    if (now != lastState) { lastState = now; repaint(); if (onChange) onChange(); }
}

void ChipToggle::mouseDown(const juce::MouseEvent&)
{
    if (auto* p = apvts.getParameter(paramDefs()[fxIndex(layer, field)].id))
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost(isOn() ? 0.0f : 1.0f);
        p->endChangeGesture();
    }
    lastState = isOn();
    repaint();
    if (onChange) onChange();
}

void ChipToggle::paint(juce::Graphics& g)
{
    const bool on = isOn();
    const auto b = getLocalBounds().toFloat().reduced(0.5f);
    g.setColour(on ? col.withAlpha(0.16f) : juce::Colour(11, 12, 14));
    g.fillRoundedRectangle(b, 5.0f);
    g.setColour(on ? col : (hover ? col.withAlpha(0.7f) : juce::Colour(58, 62, 70)));
    g.drawRoundedRectangle(b, 5.0f, hover ? 1.4f : 1.0f);
    g.setColour(on ? col : juce::Colour(70, 73, 80));
    g.fillEllipse(8.0f, (float) getHeight() * 0.5f - 3.0f, 6.0f, 6.0f);
    g.setColour(on ? kText : kDim);
    g.setFont(font(9.5f));
    g.drawText(text, 17, 0, getWidth() - 36, getHeight(), juce::Justification::centredLeft, false);
    g.setColour(on ? col : kDim);
    g.setFont(font(8.5f));
    g.drawText(on ? "ON" : "OFF", getWidth() - 26, 0, 22, getHeight(), juce::Justification::centredRight, false);
}

// =====================================================================================
ModuleCard::ModuleCard(ShotgunProcessor& p, Kind k, std::function<void(int)> hover, std::function<float()> grSource)
    : proc(p), kind(k), getGr(std::move(grSource))
{
    auto& ap = p.apvts;
    auto add = [&](int idx, const char* label, bool big)
    {
        auto* kb = new KnobBox(ap, idx, label, col, big);
        kb->onHover = hover;
        kb->onChange = [this] { repaint(); }; // the pictures on the card follow the knob
        knobs.add(kb);
        addAndMakeVisible(kb);
    };
    switch (kind)
    {
        case Punch: col = kPunch; title = "PUNCH"; break;
        case Kick: col = kKick; title = "KICK"; break;
        case Crack: col = kCrack; title = "MECHANISM"; break;
        case Body: col = kBody; title = "BODY"; break;
        case Tail: col = kTail; title = "TAIL"; break;
        case Distance: col = kDist; title = "DISTANCE"; caption = "Moves the shot away"; break;
        case Glue: col = kGlue; title = "GLUE"; caption = "Joins layers, no clipping"; break;
    }
    if (kind <= Tail)
    {
        sound = std::make_unique<SoundBox>(p, (int) kind, col);
        sound->onHover = hover;
        addAndMakeVisible(*sound);

        eq = std::make_unique<EqBox>(ap, (int) kind, col);
        eq->onHover = hover;
        addAndMakeVisible(*eq);

        drive = std::make_unique<KnobBox>(ap, fxIndex((int) kind, fDrive), "DRIVE", col, false);
        drive->onHover = hover;
        addAndMakeVisible(*drive);

        timeKnob = std::make_unique<KnobBox>(ap, fxIndex((int) kind, fOffset), "TIME", col, false);
        timeKnob->onHover = hover;
        timeKnob->format = [](double x)
        {
            const float ms = sgi::fxmap::offsetMs((float) x);
            const juce::String s = juce::String(std::fabs(ms) < 0.05f ? 0.0f : ms, 1);
            return (ms > 0.05f ? "+" + s : s) + " ms";
        };
        addAndMakeVisible(*timeKnob);

        exportBtn = std::make_unique<ExportButton>(p, (int) kind, col);
        exportBtn->onHover = hover;
        addAndMakeVisible(*exportBtn);
        eqChip = std::make_unique<ChipToggle>(ap, (int) kind, fEqOn, "EQ", col);
        driveChip = std::make_unique<ChipToggle>(ap, (int) kind, fDriveOn, "DRIVE", col);
        for (auto* chip : { eqChip.get(), driveChip.get() })
        {
            chip->onHover = hover;
            chip->onChange = [this] { updateChain(); };
            addAndMakeVisible(*chip);
        }

        soloBtn = std::make_unique<LayerButton>(ap, (int) kind, true);
        muteBtn = std::make_unique<LayerButton>(ap, (int) kind, false);
        soloBtn->onHover = hover;
        muteBtn->onHover = hover;
        addAndMakeVisible(*soloBtn);
        addAndMakeVisible(*muteBtn);
    }
    switch (kind)
    {
        case Punch: add(pPunch, "PUNCH", true); break;
        case Kick: add(pKick, "KICK", true); add(pKickTune, "TUNE", false); break;
        case Crack: add(pCrack, "MECHANISM", true); add(pCrackBright, "BRIGHT", false); add(pCrackWidth, "WIDTH", false); add(pCrackLen, "LENGTH", false); knobs[knobs.size() - 1]->format = [](double x) { return juce::String(1.0 + 3.0 * x, 1) + " s"; }; break;
        case Body: add(pBody, "BODY", true); add(pBodyWidth, "WIDTH", false); break;
        case Tail: add(pTail, "TAIL", true); add(pTailSize, "SIZE", false); add(pTailWidth, "WIDTH", false); add(pTailLen, "LENGTH", false); knobs[knobs.size() - 1]->format = [](double x) { return juce::String(1.0 + 4.0 * x, 1) + " s"; }; break;
        case Distance: add(pDistance, "DISTANCE", true); break;
        case Glue: add(pGlue, "GLUE", true); break;
    }
}

void ModuleCard::updateChain()
{
    if (eq) eq->setAlpha(eqChip && eqChip->isOn() ? 1.0f : 0.35f);
    if (drive) drive->setAlpha(driveChip && driveChip->isOn() ? 1.0f : 0.35f);
    repaint();
}

void ModuleCard::resized()
{
    const int w = getWidth();
    if (soloBtn) soloBtn->setBounds(w - 52, 19, 20, 18);
    if (muteBtn) muteBtn->setBounds(w - 28, 19, 20, 18);
    if (sound) sound->setBounds(12, 50, w - 24, 28);
    if (!knobs.isEmpty())
    {
        knobs[0]->setBounds((w - KnobBox::widthFor(true)) / 2, 88, KnobBox::widthFor(true), KnobBox::heightFor(true));
        const int n = knobs.size() - 1;
        for (int j = 0; j < n; ++j)
        {
            const int bw = KnobBox::widthFor(false);
            const double step = std::min((double) bw, ((double) w - 8.0) / (double) n); // three small knobs must fit in the card
            const int x = (int) std::lround((double) w * 0.5 + ((double) j - (double) (n - 1) * 0.5) * step) - bw / 2;
            knobs[j + 1]->setBounds(x, 228, bw, KnobBox::heightFor(false));
        }
    }
    if (eq) eq->setBounds(12, 326, w - 24, 66);
    const int kw = KnobBox::widthFor(false), kh = KnobBox::heightFor(false);
    if (drive) drive->setBounds(w / 2 - kw - 2, 398, kw, kh);
    if (timeKnob) timeKnob->setBounds(w / 2 + 2, 398, kw, kh);
    const int cw = (w - 30) / 2;
    if (eqChip) eqChip->setBounds(12, 486, cw, 20);
    if (driveChip) driveChip->setBounds(w - 12 - cw, 486, cw, 20);
    if (exportBtn) exportBtn->setBounds(12, 524, w - 24, 26);
    updateChain();
}

void ModuleCard::paint(juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat();
    const float w = (float) getWidth();
    g.setColour(kCard);
    g.fillRoundedRectangle(b, 9.0f);
    g.setColour(kLine);
    g.drawRoundedRectangle(b.reduced(0.5f), 9.0f, 1.0f);
    g.setColour(col);
    g.fillRect(14.0f, 0.0f, w - 28.0f, 3.0f);

    paintBullet(g, 14.0f, 16.0f, 24.0f, col);
    g.setColour(kText);
    g.setFont(font(14.0f));
    g.drawText(title, 32, 16, getWidth() - 40 - (soloBtn ? 44 : 0), 24, juce::Justification::centredLeft, false);

    if (caption.isNotEmpty())
    {
        g.setColour(kDim);
        g.setFont(font(10.0f, false));
        g.drawText(caption, 6, 52, getWidth() - 12, 24, juce::Justification::centred, false);
    }

    if (kind <= Tail)
    {
        g.setColour(kDim);
        g.setFont(font(8.5f));
        g.drawText("EQ", 14, 314, 40, 12, juce::Justification::centredLeft, false);
    }

    if (kind <= Tail && eqChip && driveChip)
    {
        // how it all hangs together: sound -> level knob, and EQ + DRIVE -> WAV
        const juce::Colour dimLine(50, 53, 60);
        g.setColour(col.withAlpha(0.55f));
        g.drawLine(w * 0.5f, 78.0f, w * 0.5f, 90.0f, 1.4f);
        g.setColour(kDim);
        g.setFont(font(8.5f));
        g.drawText("PLUGINS", 12, 470, getWidth() - 24, 14, juce::Justification::centredLeft, false);
        const float x1 = (float) eqChip->getX() + (float) eqChip->getWidth() * 0.5f;
        const float x2 = (float) driveChip->getX() + (float) driveChip->getWidth() * 0.5f;
        const float yTop = (float) eqChip->getBottom(), yBar = 515.0f, yWav = (float) exportBtn->getY();
        const float xm = w * 0.5f;
        g.setColour(eqChip->isOn() ? col : dimLine);
        g.drawLine(x1, yTop, x1, yBar, 1.6f);
        g.drawLine(x1, yBar, xm, yBar, 1.6f);
        g.setColour(driveChip->isOn() ? col : dimLine);
        g.drawLine(x2, yTop, x2, yBar, 1.6f);
        g.drawLine(xm, yBar, x2, yBar, 1.6f);
        g.setColour(eqChip->isOn() || driveChip->isOn() ? col : dimLine);
        g.drawLine(xm, yBar, xm, yWav - 3.0f, 1.6f);
        juce::Path arrow;
        arrow.addTriangle(xm - 4.0f, yWav - 5.0f, xm + 4.0f, yWav - 5.0f, xm, yWav);
        g.fillPath(arrow);
    }

    // graphics of the cards that have no EQ: what the knob does to the sound
    if (kind == Distance || kind == Glue)
    {
        const double v = knobs.isEmpty() ? 0.0 : knobs[0]->value();
        const juce::Rectangle<float> box(12.0f, 326.0f, w - 24.0f, 66.0f);
        g.setColour(juce::Colour(11, 12, 14));
        g.fillRoundedRectangle(box, 6.0f);
        g.setColour(juce::Colour(40, 43, 49));
        g.drawRoundedRectangle(box.reduced(0.5f), 6.0f, 1.0f);
        g.setColour(kDim);
        g.setFont(font(8.5f));
        g.drawText(kind == Distance ? "AIR TAKES THE HIGHS" : "GLUE CURVE", 14, 314, 130, 12, juce::Justification::centredLeft, false);
        juce::Path curve;
        const int steps = 60;
        for (int i = 0; i <= steps; ++i)
        {
            const float t = (float) i / (float) steps;
            float y; // 0 = top, 1 = bottom of the box
            if (kind == Distance)
            {
                const float hz = 20.0f * std::pow(1000.0f, t);
                const float meters = 0.01f * std::pow(500000.0f, (float) v);
                const float fc = std::min(20000.0f / std::pow(1.0f + meters / 30.0f, 0.55f), 20000.0f);
                const float db = -20.0f * std::log10(1.0f + (hz / fc) * (hz / fc)) ; // two soft stages
                y = 0.18f + 0.78f * juce::jlimit(0.0f, 1.0f, -db / 36.0f);
            }
            else
            {
                const float in = -48.0f + 48.0f * t;
                const float thr = -3.0f - (float) v * 21.0f, ratio = 2.0f + (float) v * 4.0f;
                float out = in <= thr ? in : thr + (in - thr) / ratio;
                out += (float) v * 21.0f * (1.0f - 1.0f / ratio) * 0.3f;
                y = 1.0f - juce::jlimit(0.0f, 1.0f, (out + 48.0f) / 48.0f);
            }
            const float px = box.getX() + 6.0f + (box.getWidth() - 12.0f) * t, py = box.getY() + 6.0f + (box.getHeight() - 12.0f) * y;
            if (i == 0) curve.startNewSubPath(px, py); else curve.lineTo(px, py);
        }
        if (kind == Glue)
        {
            g.setColour(juce::Colour(52, 55, 62)); // straight line = nothing happens
            g.drawLine(box.getX() + 6.0f, box.getBottom() - 6.0f, box.getRight() - 6.0f, box.getY() + 6.0f, 1.0f);
        }
        g.setColour(col);
        g.strokePath(curve, juce::PathStrokeType(2.0f));
    }

    const float cx = w * 0.5f, gy = 232.0f;
    const double v = knobs.isEmpty() ? 0.0 : knobs[0]->value();
    if (kind == Punch)
    {
        // how sharp the start of the shot gets
        juce::Path soft, sharp;
        for (int k = 0; k <= 80; ++k)
        {
            const float x = cx - 40.0f + (float) k;
            const float ys = gy + 22.0f - (k > 10 ? std::exp(-(float) (k - 10) / 26.0f) * 12.0f : 0.0f);
            const float yp = gy + 22.0f - (k > 10 ? std::exp(-(float) (k - 10) / 9.0f) * (12.0f + 20.0f * (float) v) : (float) k * 0.2f);
            if (k == 0) { soft.startNewSubPath(x, ys); sharp.startNewSubPath(x, yp); }
            else { soft.lineTo(x, ys); sharp.lineTo(x, yp); }
        }
        g.setColour(juce::Colour(70, 72, 78));
        g.strokePath(soft, juce::PathStrokeType(1.6f));
        g.setColour(col);
        g.strokePath(sharp, juce::PathStrokeType(2.2f));
        g.setColour(kDim);
        g.setFont(font(8.5f));
        g.drawText("SHAPE OF THE HIT", 0, (int) gy + 36, getWidth(), 12, juce::Justification::centred, false);
    }
    else if (kind == Distance)
    {
        g.setColour(juce::Colour(52, 55, 62));
        g.drawHorizontalLine((int) gy + 14, cx - 44.0f, cx + 44.0f);
        g.setColour(col);
        g.fillEllipse(cx - 44.0f - 5.0f, gy + 14.0f - 5.0f, 10.0f, 10.0f); // the shot
        const float lx = cx - 30.0f + 74.0f * (float) v;                      // you
        g.setColour(kText);
        g.drawEllipse(lx - 4.0f, gy + 14.0f - 4.0f, 8.0f, 8.0f, 1.6f);
        g.setColour(kDim);
        g.setFont(font(8.5f));
        g.drawText("SHOT", (int) (cx - 62.0f), (int) gy + 30, 40, 12, juce::Justification::centredLeft, false);
        g.drawText("YOU", (int) (cx + 22.0f), (int) gy + 30, 40, 12, juce::Justification::centredRight, false);
    }
    else if (kind == Glue)
    {
        const float gr = getGr ? getGr() : 0.0f; // dB, zero or negative
        const int lit = juce::jlimit(0, 10, (int) std::lround(-gr / 1.2f));
        for (int q = 0; q < 10; ++q)
        {
            g.setColour(q < lit ? kAccent : juce::Colour(38, 41, 47));
            g.fillRect(cx - 45.0f + (float) q * 9.5f, gy + 6.0f, 6.5f, 18.0f);
        }
        g.setColour(kDim);
        g.setFont(font(8.5f));
        g.drawText("REDUCTION", 0, (int) gy + 36, getWidth(), 12, juce::Justification::centred, false);
    }
}

// =====================================================================================
void HeaderButton::paint(juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat().reduced(0.5f);
    g.setColour(active ? kAccent : juce::Colour(11, 12, 14));
    g.fillRoundedRectangle(b, 7.0f);
    g.setColour(hover || active ? kAccent : juce::Colour(58, 62, 70));
    g.drawRoundedRectangle(b, 7.0f, hover ? 1.4f : 1.0f);
    // arrow into a tray
    const float cx = 20.0f, cy = (float) getHeight() * 0.5f;
    const juce::Colour ink = active ? juce::Colour(14, 15, 17) : (hover ? kAccent : kText);
    g.setColour(ink);
    g.drawLine(cx, cy - 8.0f, cx, cy + 2.0f, 2.0f);
    juce::Path tri;
    tri.addTriangle(cx - 5.0f, cy - 1.0f, cx + 5.0f, cy - 1.0f, cx, cy + 5.0f);
    g.fillPath(tri);
    g.drawLine(cx - 7.0f, cy + 9.0f, cx + 7.0f, cy + 9.0f, 2.0f);
    g.setFont(font(12.0f));
    g.drawText(text, 36, 0, getWidth() - 40, getHeight(), juce::Justification::centredLeft, false);
}

// =====================================================================================
namespace
{
constexpr int kPageW = 560, kPageH = 360;
// zones of the export page
enum { zClose = 0, zChip0 = 1, zMinus = 8, zPlus = 9, zVar = 10, zFolder = 11, zGo = 12 };
const char* kChipName[6] = { "SHOT", "PUNCH", "KICK", "MECHANISM", "BODY", "TAIL" };
juce::Colour chipColour(int i) { const juce::Colour c[6] = { kAccent, kPunch, kKick, kCrack, kBody, kTail }; return c[i]; }
int chipBit(int i) { return i == 0 ? sgi::kSetShotBit : sgi::kSetLayerBit(i - 1); }
}

ExportSetPage::ExportSetPage(ShotgunProcessor& p) : proc(p)
{
    auto& st = proc.apvts.state;
    mask = juce::jlimit(1, 63, (int) st.getProperty("setMask", 1));
    count = juce::jlimit(1, 10, (int) st.getProperty("setCount", 5));
    variation = juce::jlimit(0.0f, 1.0f, (float) (double) st.getProperty("setVar", 0.4));
    startTimerHz(10);
}

juce::Rectangle<int> ExportSetPage::rectOf(int z) const
{
    if (z == zClose) return { kPageW - 44, 12, 32, 28 };
    if (z >= zChip0 && z < zChip0 + 6) return { 20 + (z - zChip0) * 88, 112, 82, 36 };
    if (z == zMinus) return { 200, 170, 46, 46 };
    if (z == zPlus) return { 320, 170, 46, 46 };
    if (z == zVar) return { 200, 232, 340, 22 };
    if (z == zFolder) return { 444, 276, 96, 26 };
    if (z == zGo) return { 20, 314, kPageW - 40, 36 };
    return {};
}

int ExportSetPage::zoneAt(juce::Point<int> pt) const
{
    for (int z = 0; z <= zGo; ++z)
        if (z == zVar ? rectOf(z).expanded(0, 8).contains(pt) : rectOf(z).contains(pt)) return z;
    return -1;
}

int ExportSetPage::filesWanted() const
{
    int n = 0;
    for (int i = 0; i < 6; ++i) if (mask & chipBit(i)) ++n;
    return n * count;
}

void ExportSetPage::timerCallback() { if (isVisible()) repaint(); }

void ExportSetPage::paint(juce::Graphics& g)
{
    const auto all = getLocalBounds().toFloat();
    g.setColour(juce::Colour(8, 9, 10));
    g.fillRoundedRectangle(all, 12.0f);
    g.setColour(kAccent);
    g.drawRoundedRectangle(all.reduced(0.5f), 12.0f, 1.5f);

    g.setColour(kAccent);
    g.setFont(font(18.0f));
    g.drawText("EXPORT SET", 20, 14, 300, 24, juce::Justification::centredLeft, false);
    g.setColour(kDim);
    g.setFont(font(10.0f, false));
    g.drawText("The same sound, several times, each copy a little different.", 20, 40, 480, 14, juce::Justification::centredLeft, false);
    g.drawText("Put the files into a random container in FMOD so that no two shots sound the same.", 20, 54, 500, 14, juce::Justification::centredLeft, false);

    // close
    {
        const auto r = rectOf(zClose).toFloat();
        g.setColour(zone == zClose ? kAccent : kDim);
        g.drawLine(r.getCentreX() - 6, r.getCentreY() - 6, r.getCentreX() + 6, r.getCentreY() + 6, 2.0f);
        g.drawLine(r.getCentreX() + 6, r.getCentreY() - 6, r.getCentreX() - 6, r.getCentreY() + 6, 2.0f);
    }

    auto label = [&](const juce::String& t, int y) { g.setColour(kText); g.setFont(font(10.0f)); g.drawText(t, 20, y, 170, 14, juce::Justification::centredLeft, false); };
    label("1.  WHAT TO SAVE", 88);
    g.setColour(kDim); g.setFont(font(9.0f, false));
    g.drawText("switch on everything you want", 200, 88, 340, 14, juce::Justification::centredLeft, false);
    for (int i = 0; i < 6; ++i)
    {
        const auto r = rectOf(zChip0 + i).toFloat();
        const bool on = (mask & chipBit(i)) != 0, hov = zone == zChip0 + i;
        const juce::Colour c = chipColour(i);
        g.setColour(on ? c : juce::Colour(15, 16, 19));
        g.fillRoundedRectangle(r, 7.0f);
        g.setColour(on || hov ? c : juce::Colour(58, 62, 70));
        g.drawRoundedRectangle(r.reduced(0.5f), 7.0f, hov ? 1.6f : 1.0f);
        g.setColour(on ? juce::Colour(14, 15, 17) : (hov ? c : kText));
        g.setFont(font(11.0f));
        g.drawText(kChipName[i], r.toNearestInt(), juce::Justification::centred, false);
    }
    g.setColour(kDim); g.setFont(font(9.0f, false));
    g.drawText("SHOT = all layers together in one file.  The others = one layer alone.", 20, 150, 520, 14, juce::Justification::centredLeft, false);

    label("2.  HOW MANY COPIES", 183);
    for (int z : { (int) zMinus, (int) zPlus })
    {
        const auto r = rectOf(z).toFloat();
        const bool hov = zone == z, dis = z == zMinus ? count <= 1 : count >= 10;
        g.setColour(juce::Colour(15, 16, 19));
        g.fillRoundedRectangle(r, 8.0f);
        g.setColour(dis ? juce::Colour(40, 43, 49) : (hov ? kAccent : juce::Colour(70, 75, 84)));
        g.drawRoundedRectangle(r.reduced(0.5f), 8.0f, hov ? 1.6f : 1.0f);
        g.setColour(dis ? juce::Colour(60, 64, 72) : (hov ? kAccent : kText));
        g.drawLine(r.getCentreX() - 9, r.getCentreY(), r.getCentreX() + 9, r.getCentreY(), 2.4f);
        if (z == zPlus) g.drawLine(r.getCentreX(), r.getCentreY() - 9, r.getCentreX(), r.getCentreY() + 9, 2.4f);
    }
    g.setColour(kText);
    g.setFont(font(30.0f));
    g.drawText(juce::String(count), 250, 170, 66, 46, juce::Justification::centred, false);
    g.setColour(kDim); g.setFont(font(9.0f, false));
    g.drawText("1 to 10", 378, 170, 100, 46, juce::Justification::centredLeft, false);

    label("3.  HOW DIFFERENT", 236);
    {
        const auto b = rectOf(zVar).toFloat();
        g.setColour(juce::Colour(15, 16, 19));
        g.fillRoundedRectangle(b, 6.0f);
        g.setColour(kPunch); g.setOpacity(0.45f);
        g.fillRoundedRectangle(b.withWidth(juce::jmax(8.0f, b.getWidth() * variation)), 6.0f);
        g.setColour(zone == zVar ? kAccent : juce::Colour(58, 62, 70));
        g.drawRoundedRectangle(b.reduced(0.5f), 6.0f, zone == zVar ? 1.6f : 1.0f);
        g.setColour(kText); g.setFont(font(10.0f));
        g.drawText(variation < 0.03f ? "NONE: all copies equal" : juce::String((int) std::lround(variation * 100.0f)), b.toNearestInt(), juce::Justification::centred, false);
        g.setColour(kDim); g.setFont(font(8.5f, false));
        g.drawText("similar", (int) b.getX(), (int) b.getBottom() + 1, 80, 11, juce::Justification::centredLeft, false);
        g.drawText("different", (int) b.getRight() - 80, (int) b.getBottom() + 1, 80, 11, juce::Justification::centredRight, false);
    }

    label("4.  SAVE INTO", 281);
    g.setColour(kDim); g.setFont(font(9.0f, false));
    g.drawFittedText(proc.getExportFolder().getFullPathName(), juce::Rectangle<int>(200, 276, 236, 26), juce::Justification::centredLeft, 1, 0.8f);
    {
        const auto r = rectOf(zFolder).toFloat();
        g.setColour(juce::Colour(15, 16, 19)); g.fillRoundedRectangle(r, 6.0f);
        g.setColour(zone == zFolder ? kAccent : juce::Colour(58, 62, 70)); g.drawRoundedRectangle(r.reduced(0.5f), 6.0f, 1.0f);
        g.setColour(zone == zFolder ? kAccent : kText); g.setFont(font(10.0f));
        g.drawText("CHANGE", r.toNearestInt(), juce::Justification::centred, false);
    }

    // the big button
    {
        const int st = proc.getSetState();
        const bool working = st == 1;
        const auto r = rectOf(zGo).toFloat();
        const bool doneOk = st == 2, none = st == 3;
        const juce::Colour c = doneOk ? kPunch : kAccent;
        g.setColour(doneOk ? c : juce::Colour(15, 16, 19));
        g.fillRoundedRectangle(r, 8.0f);
        g.setColour(zone == zGo || working || doneOk || none ? c : juce::Colour(90, 70, 60));
        g.drawRoundedRectangle(r.reduced(0.5f), 8.0f, zone == zGo ? 2.0f : 1.4f);
        g.setColour(doneOk ? juce::Colour(14, 15, 17) : (zone == zGo || working ? c : kText));
        g.setFont(font(13.0f));
        juce::String t = "EXPORT   " + juce::String(filesWanted()) + (filesWanted() == 1 ? " FILE" : " FILES");
        if (working) t = "MAKING   " + juce::String(proc.getSetDone()) + " / " + juce::String(juce::jmax(1, proc.getSetTotal()));
        else if (doneOk) t = "SAVED  " + juce::String(proc.getSetFiles()) + " FILES   -   CLICK TO SHOW THE FOLDER";
        else if (none) t = "NOTHING TO SAVE   (turn the knobs of those layers up)";
        g.drawText(t, r.toNearestInt(), juce::Justification::centred, false);
    }
}

void ExportSetPage::mouseMove(const juce::MouseEvent& e)
{
    const int z = zoneAt(e.getPosition());
    if (z != zone)
    {
        zone = z; repaint();
        if (onHover) onHover(z < 0 ? -1 : z >= zChip0 && z < zChip0 + 6 ? 1001 : z == zMinus || z == zPlus ? 1002 : z == zVar ? 1003 : z == zGo ? 1004 : z == zFolder ? 1005 : 1006);
    }
}

void ExportSetPage::setVariationFromX(int x)
{
    const auto b = rectOf(zVar);
    variation = juce::jlimit(0.0f, 1.0f, (float) (x - b.getX()) / (float) b.getWidth());
    if (variation < 0.03f) variation = 0.0f;
    proc.apvts.state.setProperty("setVar", (double) variation, nullptr);
    repaint();
}

void ExportSetPage::mouseDown(const juce::MouseEvent& e)
{
    const int z = zoneAt(e.getPosition());
    auto& st = proc.apvts.state;
    if (z == zClose) { if (onClose) onClose(); return; }
    if (z >= zChip0 && z < zChip0 + 6)
    {
        const int bit = chipBit(z - zChip0);
        const int next = mask ^ bit;
        if (next != 0) { mask = next; st.setProperty("setMask", mask, nullptr); } // at least one switch stays on
    }
    else if (z == zMinus) { count = juce::jmax(1, count - 1); st.setProperty("setCount", count, nullptr); }
    else if (z == zPlus) { count = juce::jmin(10, count + 1); st.setProperty("setCount", count, nullptr); }
    else if (z == zVar) setVariationFromX(e.x);
    else if (z == zFolder)
    {
        chooser = std::make_unique<juce::FileChooser>("Choose the folder for the exported WAV files", proc.getExportFolder(), "*");
        juce::Component::SafePointer<ExportSetPage> safe(this);
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                             [safe](const juce::FileChooser& fc)
                             {
                                 if (safe == nullptr || !fc.getResult().isDirectory()) return;
                                 safe->proc.setExportFolder(fc.getResult());
                                 safe->repaint();
                             });
    }
    else if (z == zGo)
    {
        const int s = proc.getSetState();
        if (s == 2) { const juce::File f(proc.getSetFolderText()); if (f.isDirectory()) f.revealToUser(); }
        else if (s != 1) proc.startExportSet(count, variation, mask);
        if (s == 2) proc.startExportSet(count, variation, mask); // a second click after showing: make it again
    }
    repaint();
}

void ExportSetPage::mouseDrag(const juce::MouseEvent& e)
{
    if (zone == zVar) setVariationFromX(e.x);
}

// =====================================================================================
MainPanel::MainPanel(ShotgunProcessor& p)
    : proc(p), screen(p)
{
    setLookAndFeel(&look);

    addAndMakeVisible(screen);

    auto hover = [this](int idx) { setHint(idx); };
    auto gr = [this]() { return grSmooth; };
    for (int k = 0; k < 7; ++k)
    {
        auto* c = new ModuleCard(p, (ModuleCard::Kind) k, hover, gr);
        cards.add(c);
        addAndMakeVisible(c);
    }

    mixSlider.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    mixSlider.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    mixSlider.setRotaryParameters(juce::degreesToRadians(225.0f), juce::degreesToRadians(495.0f), true);
    mixSlider.setColour(juce::Slider::rotarySliderFillColourId, kPunch);
    mixSlider.setDoubleClickReturnValue(true, 1.0);
    addAndMakeVisible(mixSlider);
    mixAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(p.apvts, paramDefs()[pMix].id, mixSlider);
    mixSlider.onValueChange = [this] { setHint(pMix); };

    setButton = std::make_unique<HeaderButton>("EXPORT SET");
    setButton->onHover = hover;
    addAndMakeVisible(*setButton);
    setPage = std::make_unique<ExportSetPage>(p);
    setPage->onHover = hover;
    addChildComponent(*setPage); // above everything, hidden until the button is clicked
    setPage->onClose = [this] { setPage->setVisible(false); setButton->active = false; setButton->repaint(); };
    setButton->onClick = [this]
    {
        const bool show = !setPage->isVisible();
        setPage->setVisible(show);
        if (show) setPage->toFront(false);
        setButton->active = show;
        setButton->repaint();
    };

    setHint(-1);
    setSize(kBaseW, kBaseH); // last, so resized() lays out every child
    resized();
    startTimerHz(30);
}

MainPanel::~MainPanel()
{
    stopTimer();
    setLookAndFeel(nullptr);
}

void MainPanel::setHint(int idx)
{
    const juce::Colour layerCol[sgi::NumLayers] = { kPunch, kKick, kCrack, kBody, kTail };
    if (idx >= 100 && idx < 100 + sgi::NumLayers)
    {
        const int ly = idx - 100;
        hintTitle = juce::String(layerName(ly)) + "  \xc2\xb7  SOUND";
        hintText = ly == sgi::LTail ? "Click to choose the place (field, forest, street, hangar...) or your own tail. Arrows: a new version of that place."
                                    : ly == sgi::LCrack ? "Click to choose the weapon and the action (reload, mag out, mag in, slide, bolt, pump, trigger, shell...) or your own sounds. Arrows: a new take of the same action."
                                    : "Click to choose your own sounds. Arrows: a new synth variant every time.";
        hintColour = layerCol[ly];
    }
    else if (idx >= 200 && idx < 200 + sgi::NumLayers)
    {
        const int ly = idx - 200;
        hintTitle = juce::String(layerName(ly)) + "  \xc2\xb7  EQ";
        hintText = "Drag the dots. Left dot cuts the lows, right dot cuts the highs, middle dot boosts or cuts around its place.";
        hintColour = layerCol[ly];
    }
    else if (idx >= 300 && idx < 300 + 2 * sgi::NumLayers)
    {
        const int ly = (idx - 300) / 2;
        const bool solo = ((idx - 300) % 2) == 0;
        hintTitle = juce::String(layerName(ly)) + (solo ? "  \xc2\xb7  SOLO" : "  \xc2\xb7  MUTE");
        hintText = solo ? "Listen to this layer alone (the original shot is silent too)." : "Switch this layer off.";
        hintColour = layerCol[ly];
    }
    else if (idx >= 400 && idx < 800)
    {
        const int ly = idx % 100;
        hintTitle = juce::String(layerName(ly)) + "  \xc2\xb7  SAVE AS WAV";
        hintColour = layerCol[ly];
        if (idx < 500) hintText = "Click: save as WAV where you choose. Drag onto a track of your project. Right-click: choose the export folder.";
        else if (idx < 600) hintText = "Nothing to save: turn the main knob of this layer up first.";
        else if (idx < 700) hintText = "Done. The file is in your export folder (right-click the button to change it).";
        else hintText = "Export folder set. Click and drag now save there.";
    }
    else if (idx >= 900 && idx < 900 + 2 * sgi::NumLayers)
    {
        const int ly = (idx - 900) / 2;
        const bool isEq = ((idx - 900) % 2) == 0;
        hintTitle = juce::String(layerName(ly)) + (isEq ? "  \xc2\xb7  EQ ON / OFF" : "  \xc2\xb7  DRIVE ON / OFF");
        hintColour = layerCol[ly];
        hintText = isEq ? "OFF takes the EQ out of the sound, also in the WAV file you drag out. The lines show what goes into the WAV."
                        : "OFF takes the DRIVE out of the sound, also in the WAV file you drag out. The lines show what goes into the WAV.";
    }
    else if (idx >= pFxBase && idx < NumParams)
    {
        const int ly = (idx - pFxBase) / NumFx;
        const bool isTime = ((idx - pFxBase) % NumFx) == fOffset;
        hintTitle = juce::String(layerName(ly)) + (isTime ? "  \xc2\xb7  TIME" : "  \xc2\xb7  DRIVE");
        hintText = isTime ? "When this layer starts compared with the shot. Left (minus): earlier, up to 45 ms before the shot. Right (plus): later, up to 16 ms. The middle is 0 = together with the shot. The setting is always the same for every shot."
                          : "Adds thickness and warmth to this layer. Turn right for a heavier, dirtier sound.";
        hintColour = layerCol[ly];
    }
    else if (idx >= 1000 && idx < 1010)
    {
        hintColour = kAccent;
        static const char* ttl[7] = { "EXPORT SET", "WHAT TO SAVE", "HOW MANY", "HOW DIFFERENT", "EXPORT", "SAVE INTO", "EXPORT SET" };
        static const char* txt[7] = {
            "Opens the page that saves the same sound several times, each copy a little different (for a random container in FMOD).",
            "Click to switch on or off. SHOT is all layers together. PUNCH, KICK, MECHANISM, BODY, TAIL are single layers. Switch on as many as you like.",
            "How many copies of every sound: 1 to 10. Copy 1 is the sound exactly as it is now.",
            "How different the copies are. Left: almost the same. Right: the same weapon, but clearly alive. Drag the bar.",
            "Makes the files in the background. You can keep working. The files go into a new folder inside your export folder.",
            "The folder where the new folder with the files is made.",
            "" };
        hintTitle = ttl[idx - 1000 < 7 ? idx - 1000 : 0];
        hintText = txt[idx - 1000 < 7 ? idx - 1000 : 0];
    }
    else if (idx < 0 || idx >= NumParams)
    {
        hintTitle = "TIP";
        hintText = "Hover over a knob to see what it does.  Double-click a knob to reset it.";
        hintColour = kAccent;
    }
    else
    {
        hintTitle = juce::String::fromUTF8(kHintTitle[idx]);
        hintText = kHintText[idx];
        hintColour = hintColourFor(idx);
    }
    repaint(24, 766, 1052, 34);
}

void MainPanel::resized()
{
    screen.setBounds(24, 92, 1052, 104);
    const float pw = (1052.0f - 60.0f) / 7.0f;
    for (int i = 0; i < cards.size(); ++i)
        cards[i]->setBounds(24 + (int) std::lround((double) i * (pw + 10.0)), 208, (int) pw, 552);
    mixSlider.setBounds(900, 30, 36, 36);
    if (setButton) setButton->setBounds(452, 34, 150, 34);
    if (setPage) setPage->setBounds((1100 - kPageW) / 2, 205, kPageW, kPageH);
}

void MainPanel::timerCallback()
{
    inLevel = juce::jmax(proc.inPeak.load(), inLevel * 0.86f);
    outLevel = juce::jmax(proc.outPeak.load(), outLevel * 0.86f);
    const float g = proc.getEngine().grDb.load(std::memory_order_relaxed);
    grSmooth += 0.25f * (g - grSmooth);
    repaint(630, 26, 280, 52);
    if (cards.size() == 7) cards[6]->repaint();
    repaint(960, 26, 120, 20);
}

void MainPanel::paint(juce::Graphics& g)
{
    g.fillAll(kBg);
    g.setColour(kPanel);
    g.fillRoundedRectangle(8.0f, 8.0f, 1084.0f, 792.0f, 14.0f);
    g.setColour(kLine);
    g.drawRoundedRectangle(8.5f, 8.5f, 1083.0f, 791.0f, 14.0f, 1.0f);

    // reticle
    const float rx = 48.0f, ry = 46.0f;
    g.setColour(kAccent);
    g.drawEllipse(rx - 16.0f, ry - 16.0f, 32.0f, 32.0f, 2.4f);
    g.drawLine(rx, ry - 22.0f, rx, ry - 9.0f, 2.4f);
    g.drawLine(rx, ry + 9.0f, rx, ry + 22.0f, 2.4f);
    g.drawLine(rx - 22.0f, ry, rx - 9.0f, ry, 2.4f);
    g.drawLine(rx + 9.0f, ry, rx + 22.0f, ry, 2.4f);
    g.fillEllipse(rx - 2.5f, ry - 2.5f, 5.0f, 5.0f);

    // title
    {
        juce::AttributedString as;
        const juce::Font f = font(30.0f).withExtraKerningFactor(0.06f);
        as.append("GUNSHOT ", f, kText);
        as.append("BUILDER", f, kAccent);
        as.draw(g, juce::Rectangle<float>(84.0f, 20.0f, 420.0f, 42.0f));
    }
    g.setColour(kDim);
    g.setFont(font(10.0f, false));
    g.drawText("Make any gunshot hit harder.", 86, 62, 300, 14, juce::Justification::centredLeft, false);

    // level meters
    const float levels[2] = { inLevel, outLevel };
    const char* names[2] = { "IN", "OUT" };
    for (int r = 0; r < 2; ++r)
    {
        const int y = 34 + r * 20;
        g.setColour(kDim);
        g.setFont(font(9.0f));
        g.drawText(names[r], 640, y, 26, 13, juce::Justification::centredLeft, false);
        const float db = 20.0f * std::log10(juce::jmax(levels[r], 1.0e-4f));
        const int lit = juce::jlimit(0, 24, (int) std::lround(24.0f * (db + 48.0f) / 48.0f));
        for (int k = 0; k < 24; ++k)
        {
            g.setColour(k < lit ? (k > 20 ? kAccent : kPunch) : juce::Colour(38, 41, 47));
            g.fillRect(670 + k * 8, y, 5, 13);
        }
    }
    g.setColour(kDim);
    g.setFont(font(9.0f));
    g.drawText("MIX", 898, 68, 40, 12, juce::Justification::centred, false);

    const double sr = juce::jmax(1.0, proc.getSampleRate());
    const int ms = (int) std::lround((double) proc.getLatencySamples() * 1000.0 / sr);
    g.setFont(font(10.0f));
    g.drawText("LATENCY  " + juce::String(ms) + " ms", 940, 28, 136, 14, juce::Justification::centredRight, false);
    g.drawText("BUILD 38", 940, 44, 136, 14, juce::Justification::centredRight, false);

    // hint bar
    const juce::Rectangle<float> hb(24.0f, 768.0f, 1052.0f, 28.0f);
    g.setColour(juce::Colour(11, 12, 14));
    g.fillRoundedRectangle(hb, 6.0f);
    g.setColour(kLine);
    g.drawRoundedRectangle(hb.reduced(0.5f), 6.0f, 1.0f);
    juce::AttributedString hs;
    hs.append(hintTitle + "     ", font(11.0f), hintColour);
    hs.append(hintText, font(11.0f, false), kDim);
    hs.setJustification(juce::Justification::centredLeft);
    hs.draw(g, juce::Rectangle<float>(38.0f, 768.0f, 1020.0f, 28.0f));
}

// =====================================================================================
ShotgunEditor::ShotgunEditor(ShotgunProcessor& p)
    : juce::AudioProcessorEditor(&p), panel(p)
{
    addAndMakeVisible(panel);
    setResizable(true, true);
    setResizeLimits(kBaseW * 6 / 10, kBaseH * 6 / 10, kBaseW * 3 / 2, kBaseH * 3 / 2);
    getConstrainer()->setFixedAspectRatio((double) kBaseW / (double) kBaseH);
    setSize(kBaseW * 80 / 100, kBaseH * 80 / 100);
}

void ShotgunEditor::resized()
{
    panel.setBounds(0, 0, kBaseW, kBaseH);
    panel.setTransform(juce::AffineTransform::scale((float) getWidth() / (float) kBaseW));
}
