#include "PluginEditor.h"

using namespace ui;

namespace
{
const char* kHintTitle[NumParams] = {
    "PUNCH", "KICK", "KICK  \xc2\xb7  TUNE", "CRACK", "CRACK  \xc2\xb7  BRIGHT", "CRACK  \xc2\xb7  WIDTH",
    "BODY", "BODY  \xc2\xb7  WIDTH", "TAIL", "TAIL  \xc2\xb7  SIZE", "TAIL  \xc2\xb7  WIDTH", "DISTANCE", "GLUE", "MIX"
};
const char* kHintText[NumParams] = {
    "Makes the hit of your shot harder and sharper.",
    "Adds a deep low boom under the shot. Turn right for more.",
    "Lower = deeper, slower thump.  Higher = tighter, punchier.",
    "Adds a sharp high crack right at the start of the shot.",
    "Left = darker crack.  Right = brighter, sharper crack.",
    "Left = narrow (mono).  Middle = natural.  Right = extra wide.",
    "Adds meat in the middle, so thin shots sound fuller.",
    "Left = narrow (mono).  Middle = natural.  Right = extra wide.",
    "Adds the echo and room that follows the shot.",
    "Small = tight room.  Large = big open space with a long echo.",
    "Left = narrow (mono).  Middle = natural.  Right = extra wide.",
    "Moves the shot away from you: quieter, duller, later, more echo.",
    "Squeezes all layers into one solid shot. Higher = tighter and louder.",
    "Blend between your original shot (left) and the processed sound (right)."
};

juce::Colour hintColourFor(int idx)
{
    if (idx <= pPunch) return kPunch;
    if (idx <= pKickTune) return kKick;
    if (idx <= pCrackWidth) return kCrack;
    if (idx <= pBodyWidth) return kBody;
    if (idx <= pTailWidth) return kTail;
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
    slider.onValueChange = [this] { repaint(); };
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
        g.drawText(juce::String(v), 0, 54, getWidth(), 13, juce::Justification::centred, false);
    }
}

// =====================================================================================
void SoundBox::paint(juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat().reduced(0.5f);
    g.setColour(juce::Colour(11, 12, 14));
    g.fillRoundedRectangle(b, 6.0f);
    g.setColour(hover ? col : juce::Colour(58, 62, 70));
    g.drawRoundedRectangle(b, 6.0f, hover ? 1.4f : 1.0f);

    const juce::String name = proc.getSoundName(layer);
    const bool synth = name.isEmpty();
    const juce::String label = synth ? juce::String("SYNTH ") + layerName(layer) : name;
    g.setColour(synth ? col : kText);
    g.setFont(font(11.0f));
    g.drawFittedText(label, getLocalBounds().reduced(9, 0).withTrimmedRight(18), juce::Justification::centredLeft, 1);

    juce::Path tri;
    const float cx = (float) getWidth() - 15.0f, cy = (float) getHeight() * 0.5f;
    tri.addTriangle(cx - 4.0f, cy - 2.0f, cx + 4.0f, cy - 2.0f, cx, cy + 3.0f);
    g.setColour(kDim);
    g.fillPath(tri);
}

void SoundBox::showMenu()
{
    juce::PopupMenu m;
    const juce::String current = proc.getSoundName(layer);
    const juce::StringArray names = proc.listSounds(layer);
    m.addItem(1, juce::String("SYNTH ") + layerName(layer), true, current.isEmpty());
    m.addSeparator();
    for (int i = 0; i < names.size(); ++i)
        m.addItem(100 + i, names[i], true, names[i] == current);
    if (names.isEmpty())
        m.addItem(9001, "(no sounds in the folder yet)", false, false);
    m.addSeparator();
    m.addItem(9000, "+  Add my sounds...");

    juce::Component::SafePointer<SoundBox> safe(this);
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withMinimumWidth(juce::jmax(160, getWidth())),
                    [safe, names](int result)
                    {
                        if (safe == nullptr || result == 0)
                            return;
                        if (result == 1) safe->proc.selectSound(safe->layer, juce::String());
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
    const char* nm[5] = { "PUNCH", "KICK", "CRACK", "BODY", "TAIL" };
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
ModuleCard::ModuleCard(ShotgunProcessor& p, Kind k, std::function<void(int)> hover, std::function<float()> grSource)
    : proc(p), kind(k), getGr(std::move(grSource))
{
    auto& ap = p.apvts;
    auto add = [&](int idx, const char* label, bool big)
    {
        auto* kb = new KnobBox(ap, idx, label, col, big);
        kb->onHover = hover;
        knobs.add(kb);
        addAndMakeVisible(kb);
    };
    switch (kind)
    {
        case Punch: col = kPunch; title = "PUNCH"; break;
        case Kick: col = kKick; title = "KICK"; break;
        case Crack: col = kCrack; title = "CRACK"; break;
        case Body: col = kBody; title = "BODY"; break;
        case Tail: col = kTail; title = "TAIL"; break;
        case Distance: col = kDist; title = "DISTANCE"; caption = "Moves the shot away"; break;
        case Glue: col = kGlue; title = "GLUE"; caption = "Joins layers, no clipping"; break;
    }
    if (kind <= Tail)
    {
        sound = std::make_unique<SoundBox>(p, (int) kind, col);
        addAndMakeVisible(*sound);
    }
    switch (kind)
    {
        case Punch: add(pPunch, "PUNCH", true); break;
        case Kick: add(pKick, "KICK", true); add(pKickTune, "TUNE", false); break;
        case Crack: add(pCrack, "CRACK", true); add(pCrackBright, "BRIGHT", false); add(pCrackWidth, "WIDTH", false); break;
        case Body: add(pBody, "BODY", true); add(pBodyWidth, "WIDTH", false); break;
        case Tail: add(pTail, "TAIL", true); add(pTailSize, "SIZE", false); add(pTailWidth, "WIDTH", false); break;
        case Distance: add(pDistance, "DISTANCE", true); break;
        case Glue: add(pGlue, "GLUE", true); break;
    }
}

void ModuleCard::resized()
{
    const int w = getWidth();
    if (sound) sound->setBounds(12, 56, w - 24, 28);
    if (knobs.isEmpty()) return;
    knobs[0]->setBounds((w - KnobBox::widthFor(true)) / 2, 112, KnobBox::widthFor(true), KnobBox::heightFor(true));
    const int n = knobs.size() - 1;
    for (int j = 0; j < n; ++j)
    {
        const int bw = KnobBox::widthFor(false);
        const int x = (int) std::lround((double) w * 0.5 + ((double) j - (double) (n - 1) * 0.5) * (double) bw) - bw / 2;
        knobs[j + 1]->setBounds(x, 270, bw, KnobBox::heightFor(false));
    }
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
    g.drawText(title, 32, 16, getWidth() - 40, 24, juce::Justification::centredLeft, false);

    if (caption.isNotEmpty())
    {
        g.setColour(kDim);
        g.setFont(font(10.0f, false));
        g.drawText(caption, 6, 58, getWidth() - 12, 24, juce::Justification::centred, false);
    }

    const float cx = w * 0.5f, gy = 300.0f;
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
ShotgunEditor::ShotgunEditor(ShotgunProcessor& p)
    : juce::AudioProcessorEditor(&p), proc(p), screen(p)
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

    setHint(-1);
    setResizable(false, false);
    setSize(1100, 700); // last, so resized() lays out every child
    resized();
    startTimerHz(30);
}

ShotgunEditor::~ShotgunEditor()
{
    stopTimer();
    setLookAndFeel(nullptr);
}

void ShotgunEditor::setHint(int idx)
{
    if (idx < 0 || idx >= NumParams)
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
    repaint(24, 650, 1052, 32);
}

void ShotgunEditor::resized()
{
    screen.setBounds(24, 92, 1052, 158);
    const float pw = (1052.0f - 60.0f) / 7.0f;
    for (int i = 0; i < cards.size(); ++i)
        cards[i]->setBounds(24 + (int) std::lround((double) i * (pw + 10.0)), 266, (int) pw, 374);
    mixSlider.setBounds(900, 30, 36, 36);
}

void ShotgunEditor::timerCallback()
{
    inLevel = juce::jmax(proc.inPeak.load(), inLevel * 0.86f);
    outLevel = juce::jmax(proc.outPeak.load(), outLevel * 0.86f);
    const float g = proc.getEngine().grDb.load(std::memory_order_relaxed);
    grSmooth += 0.25f * (g - grSmooth);
    repaint(630, 26, 280, 52);
    if (cards.size() == 7) cards[6]->repaint();
    repaint(960, 26, 120, 20);
}

void ShotgunEditor::paint(juce::Graphics& g)
{
    g.fillAll(kBg);
    g.setColour(kPanel);
    g.fillRoundedRectangle(8.0f, 8.0f, 1084.0f, 684.0f, 14.0f);
    g.setColour(kLine);
    g.drawRoundedRectangle(8.5f, 8.5f, 1083.0f, 683.0f, 14.0f, 1.0f);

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
        as.append("SHOTGUN ", f, kText);
        as.append("IMPACT", f, kAccent);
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
    g.drawText("BUILD 2", 940, 44, 136, 14, juce::Justification::centredRight, false);

    // hint bar
    const juce::Rectangle<float> hb(24.0f, 652.0f, 1052.0f, 28.0f);
    g.setColour(juce::Colour(11, 12, 14));
    g.fillRoundedRectangle(hb, 6.0f);
    g.setColour(kLine);
    g.drawRoundedRectangle(hb.reduced(0.5f), 6.0f, 1.0f);
    juce::AttributedString hs;
    hs.append(hintTitle + "     ", font(11.0f), hintColour);
    hs.append(hintText, font(11.0f, false), kDim);
    hs.setJustification(juce::Justification::centredLeft);
    hs.draw(g, juce::Rectangle<float>(38.0f, 652.0f, 1020.0f, 28.0f));
}
