#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
juce::String dirKey(int layer) { return "dir" + juce::String(layer); }
juce::String fileKey(int layer) { return "file" + juce::String(layer); }
bool isSoundFile(const juce::File& f)
{
    const auto e = f.getFileExtension().toLowerCase();
    return e == ".wav" || e == ".aif" || e == ".aiff" || e == ".flac";
}
} // namespace

juce::AudioProcessorValueTreeState::ParameterLayout ShotgunProcessor::createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    const ParamDef* defs = paramDefs();
    for (int i = 0; i < NumParams; ++i)
        layout.add(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID { defs[i].id, 1 }, defs[i].name,
            juce::NormalisableRange<float>(0.0f, 1.0f, 0.0f), defs[i].def));
    return layout;
}

ShotgunProcessor::ShotgunProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "STATE", createLayout())
{
    for (int i = 0; i < NumParams; ++i)
        raw[(size_t) i] = apvts.getRawParameterValue(paramDefs()[i].id);
    formats.registerBasicFormats();
}

bool ShotgunProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto& o = layouts.getMainOutputChannelSet();
    if (o != juce::AudioChannelSet::mono() && o != juce::AudioChannelSet::stereo())
        return false;
    return o == layouts.getMainInputChannelSet();
}

void ShotgunProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    hostRate = sampleRate;
    engine.prepare(sampleRate);
    setLatencySamples(engine.latency());
    monoTmp.assign((size_t) std::max(1, samplesPerBlock) + 8, 0.0f);
    reloadAllSamples(); // sounds are stored at the host rate
}

// -------------------------------------------------------------------------------------
void ShotgunProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    const int chans = buffer.getNumChannels();
    if (n == 0 || chans < 1)
        return;

    // take over freshly loaded sounds (never wait for them)
    {
        const juce::SpinLock::ScopedTryLockType tl(sampleLock);
        if (tl.isLocked())
            for (int ly = 0; ly < sgi::NumLayers; ++ly)
                if (pendingFlag[(size_t) ly])
                {
                    engine.setSample(ly, pendingSample[(size_t) ly]);
                    pendingFlag[(size_t) ly] = false;
                }
    }

    sgi::Params p;
    p.punch = raw[pPunch]->load();
    p.kick = raw[pKick]->load();
    p.kickTune = raw[pKickTune]->load();
    p.crack = raw[pCrack]->load();
    p.crackBright = raw[pCrackBright]->load();
    p.crackWidth = raw[pCrackWidth]->load();
    p.body = raw[pBody]->load();
    p.bodyWidth = raw[pBodyWidth]->load();
    p.tail = raw[pTail]->load();
    p.tailSize = raw[pTailSize]->load();
    p.tailWidth = raw[pTailWidth]->load();
    p.distance = raw[pDistance]->load();
    p.glue = raw[pGlue]->load();
    p.mix = raw[pMix]->load();

    float inP = 0.0f, outP = 0.0f;
    float* left = buffer.getWritePointer(0);
    if (chans >= 2)
    {
        float* right = buffer.getWritePointer(1);
        for (int i = 0; i < n; ++i) inP = std::max(inP, std::max(std::abs(left[i]), std::abs(right[i])));
        engine.process(left, right, n, p);
        for (int i = 0; i < n; ++i) outP = std::max(outP, std::max(std::abs(left[i]), std::abs(right[i])));
    }
    else
    {
        if ((int) monoTmp.size() < n) monoTmp.assign((size_t) n, 0.0f);
        for (int i = 0; i < n; ++i) { monoTmp[(size_t) i] = left[i]; inP = std::max(inP, std::abs(left[i])); }
        engine.process(left, monoTmp.data(), n, p);
        for (int i = 0; i < n; ++i) outP = std::max(outP, std::abs(left[i]));
    }
    inPeak.store(inP);
    outPeak.store(outP);
}

// -------------------------------------------------------------------------------------
juce::File ShotgunProcessor::getSoundFolder(int layer) const
{
    const juce::String s = apvts.state.getProperty(dirKey(layer)).toString();
    return s.isEmpty() ? juce::File() : juce::File(s);
}

juce::String ShotgunProcessor::getSoundName(int layer) const
{
    return apvts.state.getProperty(fileKey(layer)).toString();
}

juce::StringArray ShotgunProcessor::listSounds(int layer) const
{
    juce::StringArray names;
    const juce::File dir = getSoundFolder(layer);
    if (dir.isDirectory())
    {
        const auto files = dir.findChildFiles(juce::File::findFiles, false);
        for (const auto& f : files)
            if (isSoundFile(f) && ! f.getFileName().startsWithChar('.'))
                names.add(f.getFileName());
        names.sortNatural();
    }
    return names;
}

void ShotgunProcessor::setSoundFolder(int layer, const juce::File& folder)
{
    apvts.state.setProperty(dirKey(layer), folder.getFullPathName(), nullptr);
}

void ShotgunProcessor::selectSound(int layer, const juce::String& fileName)
{
    apvts.state.setProperty(fileKey(layer), fileName, nullptr);
    loadSampleFor(layer);
}

void ShotgunProcessor::stepSound(int layer, int direction)
{
    const auto names = listSounds(layer);
    if (names.isEmpty())
        return;
    int idx = names.indexOf(getSoundName(layer));
    if (idx < 0) idx = direction > 0 ? -1 : 0;
    idx = (idx + direction + names.size()) % names.size();
    selectSound(layer, names[idx]);
}

void ShotgunProcessor::loadSampleFor(int layer)
{
    std::shared_ptr<const sgi::Sample> result; // stays empty = built-in synth
    const juce::String name = getSoundName(layer);
    const juce::File dir = getSoundFolder(layer);
    if (name.isNotEmpty() && dir.isDirectory())
    {
        const juce::File file = dir.getChildFile(name);
        std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
        if (reader != nullptr && reader->lengthInSamples > 16 && reader->numChannels >= 1)
        {
            const int maxLen = (int) std::min<juce::int64>(reader->lengthInSamples, (juce::int64) (reader->sampleRate * 12.0));
            juce::AudioBuffer<float> in((int) std::min<unsigned int>(2u, reader->numChannels), maxLen);
            reader->read(&in, 0, maxLen, 0, true, in.getNumChannels() > 1);
            const bool stereo = in.getNumChannels() > 1;
            const double ratio = reader->sampleRate / hostRate; // input samples per output sample
            const int outLen = std::max(8, (int) std::floor((double) maxLen / ratio));
            auto s = std::make_shared<sgi::Sample>();
            s->stereo = stereo;
            s->l.assign((size_t) outLen, 0.0f);
            if (stereo) s->r.assign((size_t) outLen, 0.0f);
            for (int c = 0; c < (stereo ? 2 : 1); ++c)
            {
                const float* src = in.getReadPointer(c);
                auto& dst = c == 0 ? s->l : s->r;
                for (int i = 0; i < outLen; ++i)
                {
                    const double pos = (double) i * ratio;
                    const int i0 = (int) pos;
                    const int i1 = std::min(i0 + 1, maxLen - 1);
                    const float f = (float) (pos - (double) i0);
                    dst[(size_t) i] = src[std::min(i0, maxLen - 1)] * (1.0f - f) + src[i1] * f;
                }
            }
            float pk = 0.0f;
            for (float v : s->l) pk = std::max(pk, std::abs(v));
            for (float v : s->r) pk = std::max(pk, std::abs(v));
            if (pk > 1.0e-5f)
            {
                const float g = 1.0f / pk;
                for (auto& v : s->l) v *= g;
                for (auto& v : s->r) v *= g;
                int onset = 0;
                for (int i = 0; i < outLen; ++i)
                    if (std::abs(s->l[(size_t) i]) > 0.1f || (stereo && std::abs(s->r[(size_t) i]) > 0.1f)) { onset = i; break; }
                s->onset = std::max(0, onset - 8);
                result = s;
            }
        }
        else
        {
            // file missing or unreadable: go back to the built-in sound
            apvts.state.setProperty(fileKey(layer), juce::String(), nullptr);
        }
    }
    const juce::SpinLock::ScopedLockType lock(sampleLock);
    pendingSample[(size_t) layer] = result;
    pendingFlag[(size_t) layer] = true;
}

void ShotgunProcessor::reloadAllSamples()
{
    for (int ly = 0; ly < sgi::NumLayers; ++ly)
        loadSampleFor(ly);
}

// -------------------------------------------------------------------------------------
juce::AudioProcessorEditor* ShotgunProcessor::createEditor()
{
    return new ShotgunEditor(*this);
}

void ShotgunProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary(*xml, destData);
}

void ShotgunProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary(data, sizeInBytes))
        if (xml->hasTagName(apvts.state.getType()))
        {
            apvts.replaceState(juce::ValueTree::fromXml(*xml));
            reloadAllSamples();
        }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new ShotgunProcessor();
}
