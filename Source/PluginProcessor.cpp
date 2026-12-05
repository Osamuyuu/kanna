#include "PluginProcessor.h"
#include "PluginEditor.h"

using namespace kanna;

KannaAudioProcessor::KannaAudioProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, &undoManager, "KANNA", createParameterLayout())
{
    for (int b = 0; b < kNumBands; ++b)
    {
        rawFreq[b] = apvts.getRawParameterValue (freqId (b));
        rawCut[b] = apvts.getRawParameterValue (cutId (b));
        harmDb[b].store (-120.0f);
    }
    rawHarm = apvts.getRawParameterValue (pid::harm);
    rawOutput = apvts.getRawParameterValue (pid::output);
    rawBypass = apvts.getRawParameterValue (pid::bypass);
}

bool KannaAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto in = layouts.getMainInputChannelSet();
    const auto out = layouts.getMainOutputChannelSet();
    return in == out && (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo());
}

EngineParams KannaAudioProcessor::readParams() const noexcept
{
    EngineParams p;
    for (int b = 0; b < kNumBands; ++b)
    {
        p.freq[b] = juce::roundToInt (rawFreq[b]->load());
        p.cutDb[b] = (double) rawCut[b]->load();
    }
    p.harm = (double) rawHarm->load() / 100.0;
    p.outputDb = (double) rawOutput->load();
    p.bypass = rawBypass->load() > 0.5f;
    return p;
}

void KannaAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    numCh = juce::jlimit (1, kMaxChannels, getTotalNumOutputChannels());
    const int maxBlock = juce::jmax (64, samplesPerBlock);
    for (auto& w : work)
        w.assign ((size_t) maxBlock, 0.0);
    engine.prepare (sampleRate, numCh, maxBlock);
    engine.reset (readParams());
    resetPending.store (false);
    setLatencySamples (0);
    publishMeters();
}

// Hosts call this to say "what comes next has nothing to do with what came before" (AU Reset, VST3 when
// processing stops). The filters are emptied by the audio thread before its next block.
void KannaAudioProcessor::reset()
{
    resetPending.store (true);
}

void KannaAudioProcessor::publishMeters() noexcept
{
    for (int b = 0; b < kNumBands; ++b)
        harmDb[b].store (engine.getHarmDb (b));
    harmTotalDb.store (engine.getHarmTotalDb());
    outDb.store (engine.getOutDb());
}

template <typename Float>
void KannaAudioProcessor::processAny (juce::AudioBuffer<Float>& buffer)
{
    juce::ScopedNoDenormals noDenormals;

    const int n = buffer.getNumSamples();
    for (int c = getTotalNumInputChannels(); c < getTotalNumOutputChannels(); ++c)
        buffer.clear (c, 0, n);
    const int nCh = juce::jmin (numCh, buffer.getNumChannels());
    if (n <= 0 || nCh <= 0)
        return;
    if (work[0].empty())        // not prepared: the input goes through as it is
        return;

    if (resetPending.exchange (false))
        engine.reset (readParams());
    engine.setParams (readParams());

    if (engine.isTransparent())
    {
        // nothing is cut, Output is at 0 dB (or the plug-in is bypassed): the buffer is left alone, bit for bit
        double sum = 0.0;
        for (int c = 0; c < nCh; ++c)
        {
            const Float* x = buffer.getReadPointer (c);
            for (int i = 0; i < n; ++i)
                sum += (double) x[i] * (double) x[i];
        }
        engine.passedThrough (sum, n);
        publishMeters();
        blockCount.fetch_add (1);
        return;
    }

    // One NaN or infinity would stay in every filter for good: such samples are taken as silence, and
    // values beyond any real signal are held to +-1e6 (120 dB over full scale).
    auto clean = [] (Float v) noexcept
    {
        const double d = (double) v;
        return std::isfinite (d) ? juce::jlimit (-1.0e6, 1.0e6, d) : 0.0;
    };

    const int cap = (int) work[0].size();
    for (int pos = 0; pos < n; pos += cap)
    {
        const int len = juce::jmin (cap, n - pos);
        double* io[kMaxChannels] = { work[0].data(), work[1].data() };
        for (int c = 0; c < nCh; ++c)
        {
            const Float* src = buffer.getReadPointer (c) + pos;
            for (int k = 0; k < len; ++k)
                io[c][k] = clean (src[k]);
        }
        engine.process (io, len);
        for (int c = 0; c < nCh; ++c)
        {
            Float* dst = buffer.getWritePointer (c) + pos;
            for (int k = 0; k < len; ++k)
                dst[k] = (Float) io[c][k];
        }
    }
    publishMeters();
    blockCount.fetch_add (1);
}

void KannaAudioProcessor::processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer&)  { processAny (b); }
void KannaAudioProcessor::processBlock (juce::AudioBuffer<double>& b, juce::MidiBuffer&) { processAny (b); }

juce::AudioProcessorParameter* KannaAudioProcessor::getBypassParameter() const
{
    return apvts.getParameter (pid::bypass);
}

juce::AudioProcessorEditor* KannaAudioProcessor::createEditor()
{
    return new KannaAudioProcessorEditor (*this);
}

//==============================================================================
void KannaAudioProcessor::flushEdits()
{
    apvts.copyState();      // copying the state is JUCE's public way of writing pending parameter values into it
}

void KannaAudioProcessor::beginUserAction()
{
    flushEdits();
    undoManager.beginNewTransaction();
    ++userActions;
}

void KannaAudioProcessor::endUserAction() { flushEdits(); }

void KannaAudioProcessor::undo()
{
    flushEdits();
    undoManager.undo();
}

void KannaAudioProcessor::redo()
{
    flushEdits();
    undoManager.redo();
}

//==============================================================================
void KannaAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    juce::XmlElement root ("KannaState");
    root.setAttribute ("version", 1);
    if (auto xml = apvts.copyState().createXml())
        root.addChildElement (xml.release());
    copyXmlToBinary (root, destData);
}

void KannaAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    auto xml = getXmlFromBinary (data, sizeInBytes);
    if (xml == nullptr || ! xml->hasTagName ("KannaState"))
        return;
    if (auto* st = xml->getChildByName (apvts.state.getType()))
    {
        // a parameter the saved state does not have goes to its default; JUCE would otherwise leave whatever
        // value the instance had before
        auto tree = juce::ValueTree::fromXml (*st);
        for (auto* p : getParameters())
            if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (p))
                if (! tree.getChildWithProperty ("id", rp->paramID).isValid())
                {
                    juce::ValueTree v ("PARAM");
                    v.setProperty ("id", rp->paramID, nullptr);
                    v.setProperty ("value", rp->convertFrom0to1 (rp->getDefaultValue()), nullptr);
                    tree.appendChild (v, nullptr);
                }
        apvts.replaceState (tree);
        undoManager.clearUndoHistory();      // loading a project is not something to undo step by step
    }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new KannaAudioProcessor();
}
