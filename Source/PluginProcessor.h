#pragma once
#include <array>
#include <atomic>
#include <memory>
#include <thread>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include "Params.h"
#include "Exporter.h"
#include "Engine.h"

class ShotgunProcessor : public juce::AudioProcessor
{
public:
    ShotgunProcessor();
    ~ShotgunProcessor() override { if (setThread.joinable()) setThread.join(); }

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Gunshot Builder"; }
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

    // ---- built-in synth: variant number per layer, and the place for the tail ----
    int getVariant(int layer) const { return variant[(size_t) layer].load(); }
    void stepVariant(int layer, int direction);           // next / previous synth variant (never below 0)
    int getTailEnv() const { return tailEnv.load(); }

    // ---- save one layer as a WAV file (to drag onto a track, or to keep) ----
    juce::File getExportFolder() const;                  // where files go (remembered); default Music/Gunshot Builder Exports
    void setExportFolder(const juce::File& folder);
    juce::File defaultExportFile(int layer) const;        // a new name in Music/Gunshot Builder Exports
    bool exportLayerTo(int layer, const juce::File& target); // false = nothing to save (e.g. the knob is at zero)
    // ---- save a SET: the same sound several times, a little different each time (works in the background) ----
    void startExportSet(int count, float variation, int what);  // what: switches, see Exporter.h (full shot, each layer)
    int getSetState() const { return setState.load(); }          // 0 nothing yet, 1 working, 2 done, 3 nothing to save
    int getSetDone() const { return setDone.load(); }
    int getSetTotal() const { return setTotal.load(); }
    int getSetFiles() const { return setFiles.load(); }
    juce::String getSetFolderText() const { const juce::ScopedLock l(setLock); return setText; }
    void setTailEnv(int env);
    int getMechMode() const { return mechMode.load(); }
    void setMechMode(int mode);
    int getMechPart() const { return mechPart.load(); }
    void setMechPart(int part);

    // ---- live data for the editor ----
    sgi::Engine& getEngine() { return engine; }
    std::atomic<float> inPeak { 0.0f }, outPeak { 0.0f };

private:
    void loadSampleFor(int layer);
    void reloadAllSamples();

    sgi::Engine engine;
    std::array<std::atomic<int>, sgi::NumLayers> variant {};
    std::atomic<int> tailEnv { 0 };
    std::atomic<int> mechMode { 0 };
    std::atomic<int> mechPart { 0 };
    void readChoicesFromState();
    void fillParams(sgi::Params& p) const;
    std::array<std::atomic<float>*, NumParams> raw {};
    juce::AudioFormatManager formats;
    double hostRate = 48000.0;

    juce::SpinLock sampleLock;
    std::array<std::shared_ptr<const sgi::Sample>, sgi::NumLayers> pendingSample;
    std::array<bool, sgi::NumLayers> pendingFlag {};

    std::vector<float> monoTmp;

    std::thread setThread;
    std::atomic<int> setState { 0 }, setDone { 0 }, setTotal { 0 }, setFiles { 0 };
    juce::CriticalSection setLock;
    juce::String setText;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ShotgunProcessor)
};
