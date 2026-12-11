#pragma once
#include <functional>
#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"

namespace ui
{
const juce::Colour kBg(13, 14, 16), kPanel(21, 23, 26), kCard(17, 19, 22), kLine(40, 43, 49);
const juce::Colour kText(226, 226, 222), kDim(112, 118, 126), kAccent(255, 92, 40);
const juce::Colour kPunch(255, 170, 40), kKick(235, 72, 52), kCrack(255, 232, 140), kBody(222, 126, 58),
    kTail(104, 142, 172), kDist(150, 154, 164), kGlue(200, 200, 208);

inline juce::Font font(float size, bool bold = true)
{
    return juce::Font(juce::FontOptions(juce::Font::getDefaultSansSerifFontName(), size,
                                        bold ? juce::Font::bold : juce::Font::plain));
}
} // namespace ui

// Flat arc knobs in the colour of their layer.
class ShotLook : public juce::LookAndFeel_V4
{
public:
    ShotLook();
    void drawRotarySlider(juce::Graphics&, int x, int y, int width, int height, float sliderPos,
                          float startAngle, float endAngle, juce::Slider&) override;
    void drawPopupMenuBackground(juce::Graphics&, int width, int height) override;
    juce::Font getPopupMenuFont() override { return ui::font(13.0f, true); }
};

// One knob with its name and value under it.
class KnobBox : public juce::Component
{
public:
    KnobBox(juce::AudioProcessorValueTreeState& apvts, int paramIndex, const juce::String& label,
            juce::Colour colour, bool big);
    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseEnter(const juce::MouseEvent&) override { if (onHover) onHover(index); }
    void mouseExit(const juce::MouseEvent&) override { if (onHover) onHover(-1); }
    double value() const { return slider.getValue(); }

    std::function<void(int)> onHover;
    int index;
    static int widthFor(bool big) { return big ? 100 : 54; }
    static int heightFor(bool big) { return big ? 132 : 76; }

private:
    juce::Slider slider;
    juce::String text;
    juce::Colour col;
    bool isBig;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
};

// The little window that shows which sound a layer uses; click it to choose.
class SoundBox : public juce::Component
{
public:
    SoundBox(ShotgunProcessor& p, int layerIndex, juce::Colour c) : proc(p), layer(layerIndex), col(c) {}
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override { showMenu(); }
    void mouseEnter(const juce::MouseEvent&) override { hover = true; repaint(); }
    void mouseExit(const juce::MouseEvent&) override { hover = false; repaint(); }

private:
    void showMenu();
    void chooseFolder();
    ShotgunProcessor& proc;
    int layer;
    juce::Colour col;
    bool hover = false;
    std::unique_ptr<juce::FileChooser> chooser;
};

// The picture of the shot and its layers.
class ShotScreen : public juce::Component, private juce::Timer
{
public:
    explicit ShotScreen(ShotgunProcessor& p);
    ~ShotScreen() override { stopTimer(); }
    void paint(juce::Graphics&) override;

private:
    void timerCallback() override;
    ShotgunProcessor& proc;
    int lastCount = 0, framesLeft = 0;
};

// One module: title, sound window, knobs, small picture.
class ModuleCard : public juce::Component
{
public:
    enum Kind { Punch, Kick, Crack, Body, Tail, Distance, Glue };
    ModuleCard(ShotgunProcessor& p, Kind k, std::function<void(int)> hover, std::function<float()> grSource);
    void paint(juce::Graphics&) override;
    void resized() override;

private:
    ShotgunProcessor& proc;
    Kind kind;
    juce::Colour col;
    juce::String title, caption;
    std::function<float()> getGr;
    std::unique_ptr<SoundBox> sound;
    juce::OwnedArray<KnobBox> knobs; // first one is the big one
};

class ShotgunEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit ShotgunEditor(ShotgunProcessor&);
    ~ShotgunEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void setHint(int paramIndex);

    ShotLook look;
    ShotgunProcessor& proc;
    ShotScreen screen;
    juce::OwnedArray<ModuleCard> cards;
    juce::Slider mixSlider;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> mixAtt;
    float inLevel = 0.0f, outLevel = 0.0f, grSmooth = 0.0f;
    juce::String hintTitle, hintText;
    juce::Colour hintColour;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ShotgunEditor)
};
