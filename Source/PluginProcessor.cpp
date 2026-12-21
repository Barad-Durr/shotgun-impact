#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
juce::String dirKey(int layer) { return "dir" + juce::String(layer); }
juce::String fileKey(int layer) { return "file" + juce::String(layer); }
juce::String varKey(int layer) { return "var" + juce::String(layer); }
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
void ShotgunProcessor::fillParams(sgi::Params& p) const
{
    p.punch = raw[pPunch]->load();
    p.kick = raw[pKick]->load();
    p.kickTune = raw[pKickTune]->load();
    p.crack = raw[pCrack]->load();
    p.crackBright = raw[pCrackBright]->load();
    p.crackWidth = raw[pCrackWidth]->load();
    p.crackLen = raw[pCrackLen]->load();
    p.body = raw[pBody]->load();
    p.bodyWidth = raw[pBodyWidth]->load();
    p.tail = raw[pTail]->load();
    p.tailSize = raw[pTailSize]->load();
    p.tailWidth = raw[pTailWidth]->load();
    p.tailLen = raw[pTailLen]->load();
    p.distance = raw[pDistance]->load();
    p.glue = raw[pGlue]->load();
    p.mix = raw[pMix]->load();
    for (int ly = 0; ly < sgi::NumLayers; ++ly)
    {
        p.var[ly] = variant[(size_t) ly].load();
        auto& f = p.fx[ly];
        f.low = raw[(size_t) fxIndex(ly, fLow)]->load();
        f.high = raw[(size_t) fxIndex(ly, fHigh)]->load();
        f.freq = raw[(size_t) fxIndex(ly, fFreq)]->load();
        f.gain = raw[(size_t) fxIndex(ly, fGain)]->load();
        f.drive = raw[(size_t) fxIndex(ly, fDrive)]->load();
        f.solo = raw[(size_t) fxIndex(ly, fSolo)]->load() > 0.5f;
        f.mute = raw[(size_t) fxIndex(ly, fMute)]->load() > 0.5f;
        f.eqOn = raw[(size_t) fxIndex(ly, fEqOn)]->load() > 0.5f;
        f.driveOn = raw[(size_t) fxIndex(ly, fDriveOn)]->load() > 0.5f;
        f.offset = raw[(size_t) fxIndex(ly, fOffset)]->load();
    }
    p.tailEnv = tailEnv.load();
    p.mechMode = mechMode.load();
    p.mechPart = mechPart.load();
}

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
    fillParams(p);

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

void ShotgunProcessor::stepVariant(int layer, int direction)
{
    const int v = std::max(0, std::min(99999, variant[(size_t) layer].load() + direction));
    variant[(size_t) layer].store(v);
    apvts.state.setProperty(varKey(layer), juce::String(v), nullptr);
}

void ShotgunProcessor::setTailEnv(int env)
{
    const int e = std::max(0, std::min(sgi::kNumEnv - 1, env));
    tailEnv.store(e);
    apvts.state.setProperty("env", juce::String(e), nullptr);
}

void ShotgunProcessor::setMechMode(int mode)
{
    const int m = std::max(0, std::min(sgi::mechModeCount() - 1, mode));
    mechMode.store(m);
    apvts.state.setProperty("mech", juce::String(m), nullptr);
    setMechPart(0); // a new weapon starts with its whole cycle
}

void ShotgunProcessor::setMechPart(int part)
{
    const int pt = std::max(0, std::min(sgi::mechPartCount(mechMode.load()) - 1, part));
    mechPart.store(pt);
    apvts.state.setProperty("mechPart", juce::String(pt), nullptr);
}

void ShotgunProcessor::readChoicesFromState()
{
    for (int ly = 0; ly < sgi::NumLayers; ++ly)
        variant[(size_t) ly].store(std::max(0, std::min(99999, apvts.state.getProperty(varKey(ly)).toString().getIntValue())));
    tailEnv.store(std::max(0, std::min(sgi::kNumEnv - 1, apvts.state.getProperty("env").toString().getIntValue())));
    mechMode.store(std::max(0, std::min(sgi::mechModeCount() - 1, apvts.state.getProperty("mech").toString().getIntValue())));
    mechPart.store(std::max(0, std::min(sgi::mechPartCount(mechMode.load()) - 1, apvts.state.getProperty("mechPart").toString().getIntValue())));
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
            readChoicesFromState();
            reloadAllSamples();
        }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new ShotgunProcessor();
}

// -------------------------------------------------------------------------------------
juce::File ShotgunProcessor::getExportFolder() const
{
    const juce::File chosen(apvts.state.getProperty("exportDir").toString());
    if (chosen.getFullPathName().isNotEmpty() && chosen.isDirectory())
        return chosen;
    return juce::File::getSpecialLocation(juce::File::userMusicDirectory).getChildFile("Gunshot Builder Exports");
}

void ShotgunProcessor::setExportFolder(const juce::File& folder)
{
    if (folder.isDirectory())
        apvts.state.setProperty("exportDir", folder.getFullPathName(), nullptr);
}

juce::File ShotgunProcessor::defaultExportFile(int layer) const
{
    juce::File dir = getExportFolder();
    dir.createDirectory();
    const juce::String own = getSoundName(layer);
    juce::String what = own.isEmpty() ? (layer == sgi::LCrack ? juce::String(sgi::mechModeName(getMechMode())).replace(" ", "") + juce::String("_") + juce::String(sgi::mechPartName(getMechMode(), getMechPart())).replace(" ", "").replace(".", "") + juce::String("_") : juce::String("synth")) + juce::String(getVariant(layer) + 1) : own;
    what = what.removeCharacters("\\/:*?\"<>|");
    if (own.isNotEmpty()) what = juce::File(what).getFileNameWithoutExtension();
    const juce::String base = juce::String("GunshotBuilder_") + layerName(layer) + "_" + what;
    juce::File f = dir.getChildFile(base + ".wav");
    for (int i = 2; f.exists() && i < 1000; ++i)
        f = dir.getChildFile(base + "_" + juce::String(i) + ".wav");
    return f;
}

bool ShotgunProcessor::exportLayerTo(int layer, const juce::File& target)
{
    sgi::Params p;
    fillParams(p);
    std::shared_ptr<const sgi::Sample> samples[sgi::NumLayers];
    {
        const juce::SpinLock::ScopedLockType lock(sampleLock);
        for (int ly = 0; ly < sgi::NumLayers; ++ly) samples[ly] = pendingSample[(size_t) ly];
    }
    std::vector<float> l, r;
    const double rate = hostRate > 8000.0 ? hostRate : 48000.0;
    if (!sgi::renderLayer(p, layer, samples, rate, l, r))
        return false;
    target.getParentDirectory().createDirectory();
    return sgi::writeWav24(target.getFullPathName().toStdString(), l, r, (int) std::lround(rate));
}

void ShotgunProcessor::startExportSet(int count, float variation, int what)
{
    if (setState.load() == 1) return; // already working
    if (setThread.joinable()) setThread.join();
    sgi::Params p;
    fillParams(p);
    std::array<std::shared_ptr<const sgi::Sample>, sgi::NumLayers> samples;
    {
        const juce::SpinLock::ScopedLockType lock(sampleLock);
        for (int ly = 0; ly < sgi::NumLayers; ++ly) samples[(size_t) ly] = pendingSample[(size_t) ly];
    }
    const double rate = hostRate > 8000.0 ? hostRate : 48000.0;
    juce::File dir = getExportFolder();
    dir.createDirectory();
    // the folder says what is inside: one sound = its name, several = "Set"
    int kindsOn = 0, only = -1;
    if (what & sgi::kSetShotBit) { ++kindsOn; only = sgi::kExportAll; }
    for (int ly = 0; ly < sgi::NumLayers; ++ly) if (what & sgi::kSetLayerBit(ly)) { ++kindsOn; only = ly; }
    juce::String token = kindsOn != 1 ? juce::String("Set") : only == sgi::kExportAll ? juce::String("Shot") : juce::String(sgi::layerNameOf(only));
    if (kindsOn == 1 && only == sgi::LCrack) token += "_" + juce::String(sgi::mechModeName(p.mechMode)).replace(" ", "") + "_" + juce::String(sgi::mechPartName(p.mechMode, p.mechPart)).replace(" ", "").replace(".", "");
    const bool placeMatters = kindsOn != 1 || only == sgi::kExportAll || only == sgi::LTail;
    const juce::String base = juce::String("GunshotBuilder_") + token + (placeMatters ? juce::String("_") + sgi::envName(p.tailEnv) : juce::String());
    juce::File folder = dir.getChildFile(base);
    for (int i = 2; folder.exists() && i < 1000; ++i)
        folder = dir.getChildFile(base + "_" + juce::String(i));
    setDone = 0; setTotal = 0; setFiles = 0; setState = 1;
    setThread = std::thread([this, p, samples, rate, folder, count, variation, what]()
    {
        std::shared_ptr<const sgi::Sample> sm[sgi::NumLayers];
        for (int ly = 0; ly < sgi::NumLayers; ++ly) sm[ly] = samples[(size_t) ly];
        folder.createDirectory();
        int rateInt = (int) std::lround(rate);
        const int written = sgi::renderSet(p, sm, rate, count, variation, what,
            [&](const std::string& name, const std::vector<float>& l, const std::vector<float>& r)
            {
                return sgi::writeWav24(folder.getChildFile(juce::String(name) + ".wav").getFullPathName().toStdString(), l, r, rateInt);
            },
            [this](int done, int total) { setDone = done; setTotal = total; });
        { const juce::ScopedLock l(setLock); setText = folder.getFullPathName(); }
        setFiles = written;
        setState = written > 0 ? 2 : 3;
    });
}
