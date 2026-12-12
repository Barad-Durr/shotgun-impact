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
    std::function<void()> onChange;
    std::function<juce::String(double)> format; // optional: how the value is written under the knob (default 0..100)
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
    void mouseDown(const juce::MouseEvent&) override;
    void mouseEnter(const juce::MouseEvent&) override { hover = true; repaint(); if (onHover) onHover(100 + layer); }
    void mouseExit(const juce::MouseEvent&) override { hover = false; repaint(); if (onHover) onHover(-1); }
    std::function<void(int)> onHover;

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

// Small graph with three dots: low cut, one bell, high cut. Drag the dots.
class EqBox : public juce::Component, private juce::Timer
{
public:
    EqBox(juce::AudioProcessorValueTreeState& a, int layerIndex, juce::Colour c);
    ~EqBox() override { stopTimer(); }
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    void mouseEnter(const juce::MouseEvent&) override { if (onHover) onHover(200 + layer); }
    void mouseExit(const juce::MouseEvent&) override { if (onHover) onHover(-1); }
    std::function<void(int)> onHover;

private:
    float get(int field) const;
    void set(int field, float v);
    float xOfHz(float hz) const;
    float hzOfX(float x) const;
    float yOfDb(float db) const;
    float dbOfY(float y) const;
    float curveDb(float hz) const;
    int nearestHandle(float x, float y) const; // 0 low cut, 1 bell, 2 high cut, -1 none
    void timerCallback() override;

    juce::AudioProcessorValueTreeState& apvts;
    int layer;
    juce::Colour col;
    int dragging = -1;
    float lastSum = -1.0f;
};

// S (solo) and M (mute) button of a layer.
class LayerButton : public juce::Component, private juce::Timer
{
public:
    LayerButton(juce::AudioProcessorValueTreeState& a, int layerIndex, bool isSolo);
    ~LayerButton() override { stopTimer(); }
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseEnter(const juce::MouseEvent&) override { hover = true; repaint(); if (onHover) onHover(300 + layer * 2 + (solo ? 0 : 1)); }
    void mouseExit(const juce::MouseEvent&) override { hover = false; repaint(); if (onHover) onHover(-1); }
    std::function<void(int)> onHover;

private:
    bool isOn() const;
    void timerCallback() override { repaint(); }
    juce::AudioProcessorValueTreeState& apvts;
    int layer;
    bool solo, hover = false;
};

// Save this layer as a WAV file: click = choose where, drag = drop it onto a track of the project.
class ExportButton : public juce::Component, private juce::Timer
{
public:
    ExportButton(ShotgunProcessor& p, int layerIndex, juce::Colour c) : proc(p), layer(layerIndex), col(c) {}
    ~ExportButton() override { stopTimer(); }
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override { dragStarted = false; }
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseEnter(const juce::MouseEvent&) override { hover = true; repaint(); if (onHover) onHover(400 + layer); }
    void mouseExit(const juce::MouseEvent&) override { hover = false; repaint(); if (onHover) onHover(-1); }
    std::function<void(int)> onHover;

private:
    void timerCallback() override { flash = false; stopTimer(); repaint(); }
    void done(bool ok);
    ShotgunProcessor& proc;
    int layer;
    juce::Colour col;
    bool hover = false, dragStarted = false, flash = false;
    std::unique_ptr<juce::FileChooser> chooser;
};

// ON / OFF switch of one "plugin" (EQ or DRIVE) of a layer. When it is off the plugin is out of the chain,
// for the sound you hear and for the WAV file.
class ChipToggle : public juce::Component, private juce::Timer
{
public:
    ChipToggle(juce::AudioProcessorValueTreeState& a, int layerIndex, int fieldIndex, const char* name, juce::Colour c);
    ~ChipToggle() override { stopTimer(); }
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseEnter(const juce::MouseEvent&) override { hover = true; repaint(); if (onHover) onHover(900 + layer * 2 + (field == fEqOn ? 0 : 1)); }
    void mouseExit(const juce::MouseEvent&) override { hover = false; repaint(); if (onHover) onHover(-1); }
    bool isOn() const;
    std::function<void(int)> onHover;
    std::function<void()> onChange;

private:
    void timerCallback() override;
    juce::AudioProcessorValueTreeState& apvts;
    int layer, field;
    juce::String text;
    juce::Colour col;
    bool hover = false, lastState = true;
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
    std::unique_ptr<KnobBox> drive, timeKnob;
    std::unique_ptr<EqBox> eq;
    std::unique_ptr<ExportButton> exportBtn;
    std::unique_ptr<ChipToggle> eqChip, driveChip;
    void updateChain();
    std::unique_ptr<LayerButton> soloBtn, muteBtn;
};

// The whole plugin picture, laid out at a fixed size (kBaseW x kBaseH); the editor scales it.
constexpr int kBaseW = 1100, kBaseH = 808;

// A plain button in the header.
class HeaderButton : public juce::Component
{
public:
    explicit HeaderButton(const juce::String& t) : text(t) {}
    void paint(juce::Graphics&) override;
    void mouseEnter(const juce::MouseEvent&) override { hover = true; repaint(); if (onHover) onHover(1000); }
    void mouseExit(const juce::MouseEvent&) override { hover = false; repaint(); if (onHover) onHover(-1); }
    void mouseUp(const juce::MouseEvent& e) override { if (getLocalBounds().contains(e.getPosition()) && onClick) onClick(); }
    std::function<void()> onClick;
    std::function<void(int)> onHover;
    bool active = false;

private:
    juce::String text;
    bool hover = false;
};

// EXPORT SET: the same sound several times, each copy a little different. One clear page: what to save (switches),
// how many (- and +), how different (a bar), where to (a folder), and one big button.
class ExportSetPage : public juce::Component, private juce::Timer
{
public:
    explicit ExportSetPage(ShotgunProcessor&);
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override { zone = -1; if (onHover) onHover(-1); repaint(); }
    std::function<void(int)> onHover;
    std::function<void()> onClose;

private:
    void timerCallback() override;
    int zoneAt(juce::Point<int>) const;
    juce::Rectangle<int> rectOf(int zone) const;
    void setVariationFromX(int x);
    int filesWanted() const;
    ShotgunProcessor& proc;
    int zone = -1, mask = 1, count = 5;
    float variation = 0.4f;
    std::unique_ptr<juce::FileChooser> chooser;
};

class MainPanel : public juce::Component, private juce::Timer
{
public:
    explicit MainPanel(ShotgunProcessor&);
    ~MainPanel() override;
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
    std::unique_ptr<HeaderButton> setButton;
    std::unique_ptr<ExportSetPage> setPage;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> mixAtt;
    float inLevel = 0.0f, outLevel = 0.0f, grSmooth = 0.0f;
    juce::String hintTitle, hintText;
    juce::Colour hintColour;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MainPanel)
};

// What the host sees: the same picture, can be made smaller or bigger.
class ShotgunEditor : public juce::AudioProcessorEditor
{
public:
    explicit ShotgunEditor(ShotgunProcessor&);
    void resized() override;

private:
    MainPanel panel;
};
