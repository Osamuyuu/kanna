#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>

#include "KannaDsp.h"
#include "Params.h"

class KannaAudioProcessor : public juce::AudioProcessor
{
public:
    KannaAudioProcessor();
    ~KannaAudioProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    void reset() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlock (juce::AudioBuffer<double>&, juce::MidiBuffer&) override;
    bool supportsDoublePrecisionProcessing() const override { return true; }

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.05; }

    // No presets. Hosts are given one program, and it has a name: an Audio Unit lists it as a factory preset, and
    // JUCE's Audio Unit wrapper would show an empty name as "Untitled".
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return "None"; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;
    juce::AudioProcessorParameter* getBypassParameter() const override;

    // Undo. The parameter values reach the undo history through a timer of JUCE's; these write them down
    // at once, so an edit can be undone the moment it ends (message thread only).
    void flushEdits();
    void beginUserAction();          // on mouse down: finish what is pending, start a new undo step
    void endUserAction();            // on mouse up: the edit just made is now undoable
    int getUserActionCount() const noexcept { return userActions; }   // goes up with every beginUserAction()
    void undo();
    void redo();

    // Tests only: replaces the millisecond clock that tells audio that ran on from audio that had stopped
    // (see reset()). Set it before the processor is used.
    void setClockForTesting (juce::uint32 (*clock)()) noexcept { testClock = clock; }

    juce::UndoManager undoManager;
    juce::AudioProcessorValueTreeState apvts;

    // for the editor
    std::atomic<float> harmDb[kanna::kNumBands];      // harmonics each band adds (RMS, dBFS; -120 = none)
    std::atomic<float> harmTotalDb { -120.0f };       // all added harmonics together
    std::atomic<float> outDb { -120.0f };             // output level (RMS, same averaging)
    std::atomic<juce::uint32> blockCount { 0 };       // bumped after every block: the displays only move on new audio

private:
    template <typename Float> void processAny (juce::AudioBuffer<Float>&);
    kanna::EngineParams readParams() const noexcept;
    void publishMeters() noexcept;
    void blockDone() noexcept;          // the end of every block that reached the engine

    kanna::Engine engine;
    std::vector<double> work[kanna::kMaxChannels];
    int numCh = 2;
    // reset() calls not yet carried out, by what Bypass was at the call (see reset() and processAny)
    static constexpr int kResetWithBypassOn = 1, kResetWithBypassOff = 2;
    std::atomic<int> resetRequests { 0 };
    int userActions = 0;

    // reset() during the fade to Bypass (see processAny); audio thread and prepareToPlay() only
    juce::uint32 nowMs() const noexcept { return testClock != nullptr ? testClock() : juce::Time::getMillisecondCounter(); }
    juce::uint32 (*testClock)() = nullptr;
    juce::uint32 lastBlockMs = 0;           // when the last block ended
    juce::uint32 stoppedAfterMs = 500;      // a pause this long or longer between two blocks: the audio had stopped
    bool audioSinceReset = false;           // a block has been processed since the filters were last emptied

    std::atomic<float>* rawFreq[kanna::kNumBands] {};
    std::atomic<float>* rawCut[kanna::kNumBands] {};
    std::atomic<float>* rawBoost[kanna::kNumBands] {};
    std::atomic<float>* rawHarm = nullptr;
    std::atomic<float>* rawOutput = nullptr;
    std::atomic<float>* rawBypass = nullptr;
    std::atomic<float>* rawTube = nullptr;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (KannaAudioProcessor)
};
