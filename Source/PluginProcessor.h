#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>

#include "KannaDsp.h"
#include "Params.h"

class KannaAudioProcessor : public juce::AudioProcessor,
                            private juce::AudioProcessorListener
{
public:
    KannaAudioProcessor();
    ~KannaAudioProcessor() override;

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

    // Undo (message thread only): what is done in this window, and only that. Every control of the window moves its
    // parameter inside a gesture, and an action (the value before and after) is recorded when the gesture ends, so an
    // edit can be undone the moment it is made. What the host changes (automation, its bypass button, a controller) has
    // no gesture: it is not recorded, not undone, and costs no Redo.
    void beginUserAction();          // on mouse down, before a typed value or a run of wheel steps: a new undo step
    int getUserActionCount() const noexcept { return userActions; }   // goes up with every beginUserAction()
    // Before every step of the mouse wheel on a control of the window (control: only told from the others): begins an
    // undo step unless it goes on with a run on that control. Any other user action ends a run, and so does a pause
    static constexpr juce::uint32 kWheelPauseMs = 700;
    void beginWheelAction (const void* control);
    void undo();
    void redo();

    // Tests only: replaces the millisecond clock that tells audio that ran on from audio that had stopped (see
    // reset()) and one run of wheel steps from the next. Set it before the processor is used.
    void setClockForTesting (juce::uint32 (*clock)()) noexcept { testClock = clock; }

    juce::UndoManager undoManager;
    juce::AudioProcessorValueTreeState apvts;

    // for the editor
    std::atomic<float> harmDb[kanna::kNumBands];      // harmonics each band adds (RMS, dBFS; -120 = none)
    std::atomic<float> harmTotalDb { -120.0f };       // all added harmonics together
    std::atomic<float> outDb { -120.0f };             // output level (RMS, same averaging)
    std::atomic<juce::uint32> blockCount { 0 };       // bumped after every block: the displays only move on new audio

private:
    struct ParamAction;
    void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override {}
    void audioProcessorChanged (juce::AudioProcessor*, const juce::AudioProcessorListener::ChangeDetails&) override {}
    void audioProcessorParameterChangeGestureBegin (juce::AudioProcessor*, int parameterIndex) override;
    void audioProcessorParameterChangeGestureEnd (juce::AudioProcessor*, int parameterIndex) override;
    bool isUserGesture (int parameterIndex) const;
    std::vector<float> gestureStart;        // per parameter: its value when the gesture under way began ...
    std::vector<int> gestureDepth;          // ... and how many are open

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
    const void* wheelControl = nullptr;     // the run of wheel steps under way: where, ...
    int wheelAction = -1;                   // ... the user action it is, ...
    juce::uint32 wheelMs = 0;               // ... and when the last step came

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
