#include "PluginProcessor.h"
#include "PluginEditor.h"

using namespace kanna;

/** One gesture on one parameter. */
struct KannaAudioProcessor::ParamAction : juce::UndoableAction
{
    ParamAction (KannaAudioProcessor& p, int parameterIndex, float from, float to)
        : owner (p), index (parameterIndex), before (from), after (to) {}

    bool perform() override
    {
        if (done)
            return set (after);
        done = true;        // the control has made the change already
        return true;
    }
    bool undo() override { return set (before); }

private:
    bool set (float v)
    {
        auto* p = owner.getParameters()[index];
        if (p->getValue() != v)
            p->setValueNotifyingHost (v);
        return true;
    }

    KannaAudioProcessor& owner;
    const int index;
    const float before, after;
    bool done = false;
};

KannaAudioProcessor::KannaAudioProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "KANNA", createParameterLayout())      // (given an UndoManager it would record the host's changes too)
{
    for (int b = 0; b < kNumBands; ++b)
    {
        rawFreq[b] = apvts.getRawParameterValue (freqId (b));
        rawCut[b] = apvts.getRawParameterValue (cutId (b));
        rawBoost[b] = apvts.getRawParameterValue (boostId (b));
        harmDb[b].store (-120.0f);
    }
    rawHarm = apvts.getRawParameterValue (pid::harm);
    rawOutput = apvts.getRawParameterValue (pid::output);
    rawBypass = apvts.getRawParameterValue (pid::bypass);
    rawTube = apvts.getRawParameterValue (pid::tube);
    gestureStart.assign ((size_t) getParameters().size(), 0.0f);
    gestureDepth.assign ((size_t) getParameters().size(), 0);
    addListener (this);
}

KannaAudioProcessor::~KannaAudioProcessor() { removeListener (this); }

bool KannaAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto in = layouts.getMainInputChannelSet();
    const auto out = layouts.getMainOutputChannelSet();
    return in == out && (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo());
}

EngineParams KannaAudioProcessor::readParams() const noexcept
{
    // a host that sets NaN gets the default: in the filters it would stay for good
    auto finite = [] (const std::atomic<float>* raw, float otherwise) { const float v = raw->load(); return std::isfinite (v) ? v : otherwise; };
    EngineParams p;
    for (int b = 0; b < kNumBands; ++b)
    {
        p.freq[b] = juce::roundToInt (finite (rawFreq[b], (float) kDefaultFreq[b]));
        p.cutDb[b] = (double) finite (rawCut[b], 0.0f);
        p.boostDb[b] = (double) finite (rawBoost[b], 0.0f);
    }
    p.harm = (double) finite (rawHarm, 100.0f) / 100.0;
    p.outputDb = (double) finite (rawOutput, 0.0f);
    p.bypass = rawBypass->load() > 0.5f;
    p.tube = rawTube->load() > 0.5f;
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
    resetRequests.store (0);
    audioSinceReset = false;
    // half a second more than the longest block the host said it would send (see processAny)
    stoppedAfterMs = 500 + (juce::uint32) std::ceil (1000.0 * maxBlock / sampleRate);
    setLatencySamples (0);
    publishMeters();
}

// Hosts call this to say "what comes next has nothing to do with what came before" (AU Reset, VST3 when
// processing stops). The filters are emptied by the audio thread before its next block. What Bypass is at the
// moment of the call goes with the request: a reset() made with Bypass already on is the one exception (see
// processAny), one made with Bypass off is always carried out.
void KannaAudioProcessor::reset()
{
    resetRequests.fetch_or (rawBypass->load() > 0.5f ? kResetWithBypassOn : kResetWithBypassOff);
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

    if (const int requests = resetRequests.exchange (0); requests != 0)
    {
        // JUCE's Audio Unit wrapper also calls reset() when the host switches Bypass on through the Audio Unit's
        // bypass property: it sets the parameter first, then calls reset(), whether or not audio is running at that
        // moment. While it runs, emptying the filters and jumping to the input would replace the 20 ms fade with a
        // step. So when every reset() since the last block was made with Bypass already on, and Bypass is still on,
        // its fade not over and audio processed since the filters were last emptied, a block that follows the last
        // one without a pause (the audio ran on) changes nothing, and the fade goes on as it does for the
        // parameter. After a pause of stoppedAfterMs or more the audio had stopped, and everything is emptied as
        // usual. A reset() made with Bypass off is always carried out, even when Bypass has been switched on since
        // (JUCE's VST3 wrapper calls reset() from setProcessing (false); Bypass may go on before processing starts
        // again).
        const auto p = readParams();
        const bool ranOn = audioSinceReset && nowMs() - lastBlockMs < stoppedAfterMs;
        const bool keepFade = requests == kResetWithBypassOn && p.bypass && ! engine.isFullyBypassed() && ranOn;
        if (! keepFade)
        {
            engine.reset (p);
            audioSinceReset = false;
        }
    }
    const auto params = readParams();
    if (! audioSinceReset)
        engine.snapTube (params.tube);      // nothing has run since the filters were emptied: no fade to make
    engine.setParams (params);

    if (engine.isTransparent())
    {
        // nothing is cut or boosted, TUBE is off, Output is at 0 dB: the buffer is left alone, bit for bit
        double sum = 0.0;
        for (int c = 0; c < nCh; ++c)
        {
            const Float* x = buffer.getReadPointer (c);
            for (int i = 0; i < n; ++i)
                sum += (double) x[i] * (double) x[i];
        }
        engine.passedThrough (sum, n);
        blockDone();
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
    blockDone();
}

void KannaAudioProcessor::blockDone() noexcept
{
    publishMeters();
    lastBlockMs = nowMs();
    audioSinceReset = true;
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
bool KannaAudioProcessor::isUserGesture (int parameterIndex) const
{
    return juce::MessageManager::existsAndIsCurrentThread() && juce::isPositiveAndBelow (parameterIndex, (int) gestureDepth.size())
        && ! undoManager.isPerformingUndoRedo();
}

void KannaAudioProcessor::audioProcessorParameterChangeGestureBegin (juce::AudioProcessor*, int parameterIndex)
{
    if (isUserGesture (parameterIndex) && gestureDepth[(size_t) parameterIndex]++ == 0)
        gestureStart[(size_t) parameterIndex] = getParameters()[parameterIndex]->getValue();
}

void KannaAudioProcessor::audioProcessorParameterChangeGestureEnd (juce::AudioProcessor*, int parameterIndex)
{
    if (! isUserGesture (parameterIndex) || gestureDepth[(size_t) parameterIndex] == 0 || --gestureDepth[(size_t) parameterIndex] > 0)
        return;
    const float before = gestureStart[(size_t) parameterIndex], after = getParameters()[parameterIndex]->getValue();
    if (before != after)
        undoManager.perform (new ParamAction (*this, parameterIndex, before, after));
}

void KannaAudioProcessor::beginUserAction()
{
    undoManager.beginNewTransaction();
    ++userActions;
}

void KannaAudioProcessor::beginWheelAction (const void* control)
{
    const auto now = nowMs();
    if (control != wheelControl || userActions != wheelAction || now - wheelMs >= kWheelPauseMs)
    {
        beginUserAction();
        wheelControl = control;
        wheelAction = userActions;
    }
    wheelMs = now;
}

void KannaAudioProcessor::undo() { undoManager.undo(); }
void KannaAudioProcessor::redo() { undoManager.redo(); }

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
        // a parameter the saved state does not have goes to its default (whatever value the instance had before),
        // except TUBE: a state without it was saved by Kanna 1.0 or 1.1, which had no tube stage, so it goes off
        // and the session sounds as it did. (Every state 1.2 saves has it: the parameter tree holds all of them.)
        auto tree = juce::ValueTree::fromXml (*st);
        for (auto* p : getParameters())
            if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (p))
                if (! tree.getChildWithProperty ("id", rp->paramID).isValid())
                {
                    juce::ValueTree v ("PARAM");
                    v.setProperty ("id", rp->paramID, nullptr);
                    v.setProperty ("value", rp->paramID == pid::tube ? 0.0f : rp->convertFrom0to1 (rp->getDefaultValue()), nullptr);
                    tree.appendChild (v, nullptr);
                }
        // ... and so does one whose saved value is no number: NaN would silence the plug-in and be saved again
        for (auto v : tree)
            if (auto* rp = apvts.getParameter (v.getProperty ("id").toString()))
                if (! std::isfinite ((float) v.getProperty ("value")))
                    v.setProperty ("value", rp->paramID == pid::tube ? 0.0f : rp->convertFrom0to1 (rp->getDefaultValue()), nullptr);
        apvts.replaceState (tree);
        undoManager.clearUndoHistory();      // loading a project is not something to undo step by step
        for (size_t k = 0; k < gestureDepth.size(); ++k)     // ... nor is it part of the move of a knob held down meanwhile
            if (gestureDepth[k] > 0)
                gestureStart[k] = getParameters()[(int) k]->getValue();
    }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new KannaAudioProcessor();
}
