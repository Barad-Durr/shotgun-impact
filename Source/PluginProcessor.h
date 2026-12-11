#pragma once
#include <array>
#include <atomic>
#include <memory>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include "Params.h"
#include "Engine.h"

class ShotgunProcessor : public juce::AudioProcessor
{
public:
    ShotgunProcessor();
    ~ShotgunProcessor() override = default;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Shotgun Impact"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 4.5; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    juce::AudioProcessorValueTreeState apvts;

    // ---- the user's own sounds (message thread only) ----
    juce::File getSoundFolder(int layer) const;
    juce::String getSoundName(int layer) const;          // empty = built-in synth
    juce::StringArray listSounds(int layer) const;       // file names in the folder
    void setSoundFolder(int layer, const juce::File& folder);
    void selectSound(int layer, const juce::String& fileName); // "" = synth
    void stepSound(int layer, int direction);             // next / previous in the list

    // ---- live data for the editor ----
    sgi::Engine& getEngine() { return engine; }
    std::atomic<float> inPeak { 0.0f }, outPeak { 0.0f };

private:
    void loadSampleFor(int layer);
    void reloadAllSamples();

    sgi::Engine engine;
    std::array<std::atomic<float>*, NumParams> raw {};
    juce::AudioFormatManager formats;
    double hostRate = 48000.0;

    juce::SpinLock sampleLock;
    std::array<std::shared_ptr<const sgi::Sample>, sgi::NumLayers> pendingSample;
    std::array<bool, sgi::NumLayers> pendingFlag {};

    std::vector<float> monoTmp;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ShotgunProcessor)
};
