// Test host: loads the built plug-in (VST3, or an Audio Unit on macOS) through JUCE's hosting classes, sets
// parameters by name, processes a WAV with fixed or random block sizes, writes a float WAV.
//
// usage: KannaHost plugin in.wav out.wav [options]
//        KannaHost plugin --batch jobs.txt        one job per line: in.wav <TAB> out.wav <TAB> option <TAB> option ...
// options:
//   Name=Value            parameter by its host name, through the plug-in's own text parser
//   Name=@0.25            ... or as a normalised value (the same in every plug-in format)
//   --block N             host block size (512)
//   --random              random block sizes 1..N
//   --double              64-bit processing
//   --change T Name=V     set a parameter T seconds into the file (on a block boundary)
//   --ramp Name A B T0 T1 automate a parameter from normalised A to B between T0 and T1 seconds (one step per block)
//   --host-bypass T       from T seconds on (on a block boundary) the host's own bypass: processBlockBypassed(). JUCE's
//                         VST3 hosting sets the plug-in's bypass parameter with it, its Audio Unit hosting the Audio
//                         Unit's bypass property
//   --state               save the state, load it into a second instance, compare the parameters
//   --save-state FILE     write the plug-in's state (as this host saves it) to FILE after the render
//   --load-state FILE     load a state written by --save-state (by any version) before the render, after the
//                         parameters given above; RESULT values= then shows what it set
//   --text Name=Input     what the plug-in makes of typed text: prints "TEXT Name|Input|result"
//   --choices             every position of every stepped parameter: its text read back must give that position
//   --editor              open the plug-in's editor off-screen for a moment with audio running
// Each job prints one line "RESULT key=value ..." that the measurement script reads (names= and values= list every
// parameter in the host's order, spaces as _).
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_processors/juce_audio_processors.h>

#include <pluginterfaces/vst/ivstcomponent.h>
#include <pluginterfaces/vst/ivstunits.h>

#include <cmath>
#include <iostream>
#include <random>
#include <string>
#include <vector>

using namespace juce;

static void say (const String& s) { std::cout << s.toStdString() << std::endl; }

#if JUCE_WINDOWS
std::vector<std::string> kannaToolArguments();   // tools/KannaToolArgs.cpp: the command line as UTF-8 (main()'s argv is in the system code page)
#endif

// The programs (presets) the plug-in offers a host, as "count:name|name...". An Audio Unit: its factory presets, which
// JUCE's Audio Unit hosting lists. A VST3: the program lists of its unit info, asked directly, because JUCE's VST3
// hosting lists programs only for a plug-in with a program-change parameter (JUCE's wrapper makes one for two programs
// or more).
static String programList (AudioPluginInstance& inst)
{
    StringArray names;
    if (auto* client = inst.getVST3Client())
    {
        Steinberg::Vst::IUnitInfo* units = nullptr;
        if (auto* component = client->getIComponentPtr())
            if (component->queryInterface (Steinberg::Vst::IUnitInfo_iid, (void**) &units) == Steinberg::kResultOk && units != nullptr)
            {
                for (Steinberg::int32 l = 0; l < units->getProgramListCount(); ++l)
                {
                    Steinberg::Vst::ProgramListInfo list {};
                    if (units->getProgramListInfo (l, list) != Steinberg::kResultOk)
                        continue;
                    for (Steinberg::int32 k = 0; k < list.programCount; ++k)
                    {
                        Steinberg::Vst::String128 name {};
                        if (units->getProgramName (list.id, k, name) == Steinberg::kResultOk)
                            names.add (String (CharPointer_UTF16 (reinterpret_cast<const CharPointer_UTF16::CharType*> (name))));
                    }
                }
                units->release();
            }
    }
    else
    {
        for (int i = 0; i < inst.getNumPrograms(); ++i)
            names.add (inst.getProgramName (i));
    }
    return String (names.size()) + ":" + names.joinIntoString ("|");
}

struct Change { double t = 0.0; String name, value; bool done = false; };
struct Ramp { String name; float a = 0.0f, b = 0.0f; double t0 = 0.0, t1 = 0.0; };

static void setParam (AudioPluginInstance& inst, const String& name, const String& v, bool report)
{
    for (auto* p : inst.getParameters())
        if (p->getName (100) == name)
        {
            p->setValueNotifyingHost (v.startsWithChar ('@') ? v.substring (1).getFloatValue() : p->getValueForText (v));
            if (report)
                say ("  set " + name + " -> " + p->getCurrentValueAsText());
            return;
        }
    say ("  NO SUCH PARAMETER: " + name);
}

static int runJob (AudioPluginFormatManager& pfm, const PluginDescription& type, AudioFormatManager& afm, const StringArray& a)
{
    if (a.size() < 2) { say ("job needs in.wav out.wav"); return 1; }
    const String inPath (a[0]), outPath (a[1]);
    int block = 512;
    bool randomBlocks = false, stateTest = false, useDouble = false, editorTest = false, choices = false;
    double hostBypassAt = -1.0;
    String saveStateTo, loadStateFrom;
    StringPairArray params;
    StringArray texts;
    Array<Change> changes;
    Array<Ramp> ramps;
    for (int i = 2; i < a.size(); ++i)
    {
        const String& s = a[i];
        if (s == "--block" && i + 1 < a.size())        block = a[++i].getIntValue();
        else if (s == "--random")                      randomBlocks = true;
        else if (s == "--double")                      useDouble = true;
        else if (s == "--state")                       stateTest = true;
        else if (s == "--editor")                      editorTest = true;
        else if (s == "--choices")                     choices = true;
        else if (s == "--text" && i + 1 < a.size())    texts.add (a[++i]);
        else if (s == "--host-bypass" && i + 1 < a.size()) hostBypassAt = a[++i].getDoubleValue();
        else if (s == "--save-state" && i + 1 < a.size())  saveStateTo = a[++i];
        else if (s == "--load-state" && i + 1 < a.size())  loadStateFrom = a[++i];
        else if (s == "--change" && i + 2 < a.size())
        {
            Change c;
            c.t = a[++i].getDoubleValue();
            const String kv (a[++i]);
            c.name = kv.upToFirstOccurrenceOf ("=", false, false);
            c.value = kv.fromFirstOccurrenceOf ("=", false, false);
            changes.add (c);
        }
        else if (s == "--ramp" && i + 5 < a.size())
        {
            Ramp r;
            r.name = a[++i];
            r.a = a[++i].getFloatValue();
            r.b = a[++i].getFloatValue();
            r.t0 = a[++i].getDoubleValue();
            r.t1 = a[++i].getDoubleValue();
            ramps.add (r);
        }
        else if (s.contains ("="))
            params.set (s.upToFirstOccurrenceOf ("=", false, false), s.fromFirstOccurrenceOf ("=", false, false));
    }

    std::unique_ptr<AudioFormatReader> reader (afm.createReaderFor (File (inPath)));
    if (reader == nullptr) { say ("cannot read " + inPath); return 2; }
    const int nCh = (int) reader->numChannels;
    const double sr = reader->sampleRate;
    const int len = (int) reader->lengthInSamples;
    AudioBuffer<float> in (nCh, len);
    reader->read (&in, 0, len, 0, true, true);

    String err;
    auto inst = pfm.createPluginInstance (type, sr, block, err);
    if (inst == nullptr) { say ("CREATE FAILED: " + err); return 4; }

    AudioProcessor::BusesLayout layout;
    const auto set = nCh == 1 ? AudioChannelSet::mono() : AudioChannelSet::stereo();
    layout.inputBuses.add (set);
    layout.outputBuses.add (set);
    if (! inst->setBusesLayout (layout)) { say ("LAYOUT FAILED for " + String (nCh) + " ch"); return 5; }
    if (useDouble && inst->supportsDoublePrecisionProcessing())
        inst->setProcessingPrecision (AudioProcessor::doublePrecision);
    const bool dbl = inst->isUsingDoublePrecision();
    if (useDouble && ! dbl) { say ("DOUBLE PRECISION NOT AVAILABLE"); return 5; }

    for (const auto& k : params.getAllKeys())
        setParam (*inst, k, params[k], true);
    if (loadStateFrom.isNotEmpty())
    {
        MemoryBlock mb;
        if (! File (loadStateFrom).loadFileAsData (mb) || mb.isEmpty()) { say ("cannot read state " + loadStateFrom); return 10; }
        inst->setStateInformation (mb.getData(), (int) mb.getSize());
        MessageManager::getInstance()->runDispatchLoopUntil (50);
        say ("  loaded state " + loadStateFrom + " (" + String ((int) mb.getSize()) + " bytes)");
    }

    for (const auto& t : texts)
    {
        const auto name = t.upToFirstOccurrenceOf ("=", false, false), input = t.fromFirstOccurrenceOf ("=", false, false);
        bool found = false;
        for (auto* p : inst->getParameters())
            if (p->getName (100) == name)
            {
                say ("TEXT " + name + "|" + input + "|" + p->getText (p->getValueForText (input), 100));
                found = true;
            }
        if (! found) { say ("  NO SUCH PARAMETER: " + name); return 9; }
    }
    int choiceMism = -1, choiceSteps = 0;
    if (choices)
    {
        choiceMism = 0;
        for (auto* p : inst->getParameters())
        {
            const int steps = p->getNumSteps();
            if (! p->isDiscrete() || steps < 2 || steps > 64)
                continue;
            for (int i = 0; i < steps; ++i)
            {
                const float v = (float) i / (float) (steps - 1);
                const auto text = p->getText (v, 100);
                const float back = p->getValueForText (text);
                ++choiceSteps;
                if (std::abs (back - v) > 1.0e-4f || p->getText (back, 100) != text)
                {
                    ++choiceMism;
                    say ("  choice text mismatch: " + p->getName (100) + " '" + text + "' -> " + String (back, 4));
                }
            }
        }
    }

    inst->setNonRealtime (true);
    inst->prepareToPlay (sr, block);
    {
        // VST3 parameter changes reach the processor with the next process call:
        // run one silent block, then prepare again so processing starts from the final settings
        // (releaseResources() first: JUCE's VST3 hosting ignores a prepareToPlay() with the same rate and block size
        //  while the plug-in is active, and the render would start with the ramps half way)
        MidiBuffer m;
        if (dbl) { AudioBuffer<double> s (nCh, block); s.clear(); inst->processBlock (s, m); }
        else     { AudioBuffer<float> s (nCh, block);  s.clear(); inst->processBlock (s, m); }
        inst->releaseResources();
        inst->prepareToPlay (sr, block);
    }

    AudioBuffer<float> out (nCh, len), bufF;
    AudioBuffer<double> bufD;
    MidiBuffer midi;
    std::mt19937 rng (1234);
    const double t0 = Time::getMillisecondCounterHiRes();
    for (int pos = 0; pos < len;)
    {
        for (auto& c : changes)
            if (! c.done && pos >= (int) std::lround (c.t * sr))
            {
                setParam (*inst, c.name, c.value, false);
                c.done = true;
            }
        for (const auto& r : ramps)
        {
            const double t = pos / sr;
            if (t >= r.t0 && t <= r.t1 + (double) block / sr)
            {
                const double k = jlimit (0.0, 1.0, (t - r.t0) / jmax (1.0e-9, r.t1 - r.t0));
                setParam (*inst, r.name, "@" + String (r.a + (r.b - r.a) * (float) k, 8), false);
            }
        }
        int n = randomBlocks ? (int) (rng() % (uint32) block) + 1 : block;
        for (const auto& c : changes)       // a change lands exactly on a block boundary
            if (! c.done)
                n = jmin (n, jmax (1, (int) std::lround (c.t * sr) - pos));
        const int hostBypassFrom = hostBypassAt >= 0.0 ? (int) std::lround (hostBypassAt * sr) : len;
        if (pos < hostBypassFrom)
            n = jmin (n, hostBypassFrom - pos);
        n = jmin (n, len - pos);
        const bool hostBypass = pos >= hostBypassFrom;
        if (dbl)
        {
            bufD.setSize (nCh, n, false, false, true);
            for (int c = 0; c < nCh; ++c)
                for (int i = 0; i < n; ++i)
                    bufD.setSample (c, i, (double) in.getSample (c, pos + i));
            if (hostBypass)
                inst->processBlockBypassed (bufD, midi);
            else
                inst->processBlock (bufD, midi);
            for (int c = 0; c < nCh; ++c)
                for (int i = 0; i < n; ++i)
                    out.setSample (c, pos + i, (float) bufD.getSample (c, i));
        }
        else
        {
            bufF.setSize (nCh, n, false, false, true);
            for (int c = 0; c < nCh; ++c)
                bufF.copyFrom (c, 0, in, c, pos, n);
            if (hostBypass)
                inst->processBlockBypassed (bufF, midi);
            else
                inst->processBlock (bufF, midi);
            for (int c = 0; c < nCh; ++c)
                out.copyFrom (c, pos, bufF, c, 0, n);
        }
        pos += n;
    }
    const double ms = jmax (1.0e-3, Time::getMillisecondCounterHiRes() - t0);

    int nonFinite = 0;
    for (int c = 0; c < nCh; ++c)
        for (int i = 0; i < len; ++i)
            if (! std::isfinite (out.getSample (c, i)))
                ++nonFinite;

    File outFile (outPath);
    outFile.deleteFile();
    {
        auto file = std::make_unique<FileOutputStream> (outFile);
        if (! file->openedOk()) { say ("cannot write " + outPath); return 6; }
        std::unique_ptr<OutputStream> os = std::move (file);
        WavAudioFormat wav;
        auto writer = wav.createWriterFor (os, AudioFormatWriterOptions{}.withSampleRate (sr)
                                                                         .withNumChannels (nCh)
                                                                         .withBitsPerSample (32)
                                                                         .withSampleFormat (AudioFormatWriterOptions::SampleFormat::floatingPoint));
        if (writer == nullptr) { say ("cannot write " + outPath); return 6; }
        if (! writer->writeFromAudioSampleBuffer (out, 0, len) || ! writer->flush()) { say ("cannot write " + outPath); return 6; }
    }

    if (editorTest)
    {
        // the plug-in's own editor inside a host window placed off-screen, audio running, then closed
        if (auto* ed = inst->createEditorIfNeeded())
        {
            auto* win = new DocumentWindow ("editor test", Colours::black, 0);
            win->setUsingNativeTitleBar (true);
            win->setContentOwned (ed, true);
            win->setTopLeftPosition (-6000, -6000);
            win->setVisible (true);
            AudioBuffer<float> b2 (nCh, block);
            MidiBuffer m2;
            const double tEnd = Time::getMillisecondCounterHiRes() + 1500.0;
            int pos2 = 0;
            if (dbl)
                inst->setProcessingPrecision (AudioProcessor::singlePrecision), inst->prepareToPlay (sr, block);
            while (Time::getMillisecondCounterHiRes() < tEnd)
            {
                for (int c = 0; c < nCh; ++c)
                    b2.copyFrom (c, 0, in, c, pos2, block);
                inst->processBlock (b2, m2);
                pos2 = (pos2 + block) % jmax (1, len - block);
                MessageManager::getInstance()->runDispatchLoopUntil (10);
            }
            say ("editor: opened " + String (ed->getWidth()) + "x" + String (ed->getHeight()) + ", ran 1.5 s with audio, closing");
            delete win;
            MessageManager::getInstance()->runDispatchLoopUntil (100);
            say ("editor: closed OK");
        }
        else
        {
            say ("editor: createEditorIfNeeded returned null");
            return 8;
        }
    }

    if (saveStateTo.isNotEmpty())
    {
        MemoryBlock mb;
        inst->getStateInformation (mb);
        if (mb.isEmpty() || ! File (saveStateTo).replaceWithData (mb.getData(), mb.getSize())) { say ("cannot write state " + saveStateTo); return 11; }
        say ("  saved state " + saveStateTo + " (" + String ((int) mb.getSize()) + " bytes)");
    }

    int mism = -1;
    if (stateTest)
    {
        MemoryBlock mb;
        inst->getStateInformation (mb);
        auto inst2 = pfm.createPluginInstance (type, sr, block, err);
        if (inst2 == nullptr) { say ("CREATE #2 FAILED: " + err); return 7; }
        inst2->setStateInformation (mb.getData(), (int) mb.getSize());
        MessageManager::getInstance()->runDispatchLoopUntil (50);
        mism = 0;
        const auto& pa = inst->getParameters();
        const auto& pb = inst2->getParameters();
        if (pa.size() != pb.size())
            ++mism;
        for (int i = 0; i < jmin (pa.size(), pb.size()); ++i)
            // (a value set as a raw normalised number need not sit on the parameter's step: compare as shown)
            if (std::abs (pa[i]->getValue() - pb[i]->getValue()) > 2.0e-3f
                || pa[i]->getCurrentValueAsText() != pb[i]->getCurrentValueAsText())
            {
                ++mism;
                say ("  state mismatch: " + pa[i]->getName (100) + " " + pa[i]->getCurrentValueAsText()
                     + " vs " + pb[i]->getCurrentValueAsText());
            }
    }

    String names, values;
    int labels = 0;      // parameters with a unit of their own (VST3: the units field), which their texts already end in
    for (auto* p : inst->getParameters())
    {
        if (p->getLabel().isNotEmpty())
            ++labels;
        names << p->getName (100) << "|";
        values << p->getCurrentValueAsText() << "|";
    }
    say ("RESULT latency=" + String (inst->getLatencySamples()) + " nonfinite=" + String (nonFinite)
         + " xrt=" + String (len / sr * 1000.0 / ms, 1) + " statemism=" + String (mism)
         + " nparams=" + String (inst->getParameters().size()) + " double=" + String (dbl ? 1 : 0)
         + " tail=" + String (inst->getTailLengthSeconds(), 3) + " labels=" + String (labels)
         + " choicemism=" + String (choiceMism) + " choicesteps=" + String (choiceSteps)
         + " programs=" + programList (*inst).replaceCharacter (' ', '_')
         + " names=" + names.replaceCharacter (' ', '_')
         + " values=" + values.replaceCharacter (' ', '_'));
    inst->releaseResources();
    return 0;
}

int main ([[maybe_unused]] int mainArgc, [[maybe_unused]] char* mainArgv[])
{
    ScopedJuceInitialiser_GUI init;
    StringArray argv;
   #if JUCE_WINDOWS
    for (const auto& s : kannaToolArguments())
        argv.add (String::fromUTF8 (s.c_str()));
   #else
    for (int i = 0; i < mainArgc; ++i)
        argv.add (String::fromUTF8 (mainArgv[i]));
   #endif
    const int argc = argv.size();
    if (argc < 4)
    {
        say ("usage: KannaHost plugin in.wav out.wav [options]   |   KannaHost plugin --batch jobs.txt");
        return 1;
    }
    const String pluginPath = argv[1];

    AudioFormatManager afm;
    afm.registerBasicFormats();
    AudioPluginFormatManager pfm;
    addDefaultFormatsToManager (pfm);
    OwnedArray<PluginDescription> types;
    for (auto* f : pfm.getFormats())   // VST3 (.vst3) or, on macOS, AudioUnit (.component)
        if (f->fileMightContainThisPluginType (pluginPath))
            f->findAllTypesForFile (types, pluginPath);
    if (types.isEmpty()) { say ("SCAN FAILED"); return 3; }
    say ("format: " + types[0]->pluginFormatName + " | " + types[0]->name + " | vendor " + types[0]->manufacturerName
         + " | version " + types[0]->version + " | category " + types[0]->category);

    if (argv[2] == "--batch")
    {
        StringArray lines;
        File (argv[3]).readLines (lines);
        int failed = 0, n = 0;
        for (const auto& line : lines)
        {
            if (line.trim().isEmpty())
                continue;
            StringArray a;
            a.addTokens (line, "\t", "");
            say ("JOB " + String (n++) + ": " + a.joinIntoString (" "));
            const int r = runJob (pfm, *types[0], afm, a);
            if (r != 0)
            {
                say ("RESULT failed=" + String (r));
                ++failed;
            }
        }
        say ("batch: " + String (n) + " jobs, " + String (failed) + " failed");
        return failed == 0 ? 0 : 9;
    }

    StringArray a;
    for (int i = 2; i < argc; ++i)
        a.add (argv[i]);
    return runJob (pfm, *types[0], afm, a);
}
