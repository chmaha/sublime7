// Sublime7 - true stereo convolution reverb
// Copyright (C) 2026 chmaha, GPL-3.0-or-later

#include <juce_core/juce_core.h>
#include <juce_events/juce_events.h>
#include <atomic>
#include <chrono>
#include <iostream>
#include <mutex>
#include <thread>
#include "sublime/FactoryTable.h"
#include "dsp/ConvolutionEngine.h"
#include "dsp/IRDesigner.h"
#include "sublime/Library.h"
#include "sublime/PackBuilder.h"
#include "Processor.h"
#include "Editor.h"
#include <map>
#include <random>
#if defined (__GLIBC__)
 #include <malloc.h>
#endif

using namespace juce;
using namespace concert7;
using sublime::Library;
using sublime::Program;

namespace
{
double seconds (std::chrono::steady_clock::time_point a)
{
    return std::chrono::duration<double> (std::chrono::steady_clock::now() - a).count();
}

double db (double x) { return x > 0.0 ? 20.0 * std::log10 (x) : -400.0; }

const char* const kLargeHall = "LS/Halls1/01 Large Hall";

std::vector<float> wholeResponse (const concert7::BuiltIR& ir, int c)
{
    auto out = ir.ch[(size_t) c];
    const auto& late = ir.late[(size_t) c];
    out.resize (std::max (out.size(), late.size()), 0.0f);
    for (size_t i = 0; i < late.size(); ++i) out[i] += late[i];
    return out;
}

}

namespace
{
struct Rendered
{
    std::vector<float> l, r;
};

Rendered renderImpulse (sublime::SublimeProcessor& proc, int block, double rate, double seconds, int side)
{
    const int total = (int) (seconds * rate) / block * block;
    AudioBuffer<float> buf (2, block);
    MidiBuffer midi;
    Rendered out;
    out.l.resize ((size_t) total);
    out.r.resize ((size_t) total);
    for (int pos = 0; pos < total; pos += block)
    {
        buf.clear();
        if (pos == 0) buf.setSample (side, 0, 1.0f);
        proc.processBlock (buf, midi);
        std::copy (buf.getReadPointer (0), buf.getReadPointer (0) + block, out.l.begin() + pos);
        std::copy (buf.getReadPointer (1), buf.getReadPointer (1) + block, out.r.begin() + pos);
    }
    return out;
}

void settle (sublime::SublimeProcessor& proc, int block, double rate)
{
    proc.waitUntilIdle (20000);
    AudioBuffer<float> buf (std::max (proc.getTotalNumInputChannels(), proc.getTotalNumOutputChannels()), block);
    MidiBuffer midi;
    for (int i = 0; i < (int) (0.3 * rate) / block; ++i)
    {
        buf.clear();
        proc.processBlock (buf, midi);
    }
    proc.waitUntilIdle (20000);
    for (int i = 0; i < (int) (0.3 * rate) / block; ++i)
    {
        buf.clear();
        proc.processBlock (buf, midi);
    }
}

// silence until the previous response has died away: a render of a few seconds leaves the tail of a longer response,
// which the next render would carry (about -60 dB with a 4 s response, 2 s renders and settle's 0.6 s)
void quiet (sublime::SublimeProcessor& proc, int block, double rate)
{
    const auto ir = proc.getCurrentIR();
    const double seconds = (ir != nullptr ? ir->length() / std::max (1.0, ir->sampleRate) : 4.0) + 0.5;
    AudioBuffer<float> buf (std::max (proc.getTotalNumInputChannels(), proc.getTotalNumOutputChannels()), block);
    MidiBuffer midi;
    for (int i = 0; i < (int) (seconds * rate) / block + 1; ++i)
    {
        buf.clear();
        proc.processBlock (buf, midi);
    }
}

void setParam (sublime::SublimeProcessor& proc, const char* id, float value)
{
    auto* p = proc.getAPVTS().getParameter (id);
    p->setValueNotifyingHost (p->convertTo0to1 (value));
}

double energyDb (const std::vector<float>& x, size_t from, size_t to)
{
    double e = 0.0;
    for (size_t i = from; i < std::min (to, x.size()); ++i) e += (double) x[i] * x[i];
    return 10.0 * std::log10 (std::max (e, 1e-30));
}

size_t lastAbove (const std::vector<float>& x, float thr)
{
    for (size_t i = x.size(); i-- > 0;)
        if (std::abs (x[i]) > thr) return i;
    return 0;
}

double residualDb (const std::vector<float>& a, const std::vector<float>& b)
{
    double e = 0, s = 0;
    for (size_t i = 0; i < std::min (a.size(), b.size()); ++i)
    {
        e += ((double) a[i] - b[i]) * ((double) a[i] - b[i]);
        s += (double) b[i] * b[i];
    }
    return 10.0 * std::log10 (std::max (e, 1e-300) / std::max (s, 1e-300));
}

int cmdPlugin (double rate, int block)
{
    MessageManager::getInstance();
    int failures = 0;
    auto fail = [&] (const String& m) { ++failures; std::cout << "FAIL " << m << std::endl; };

    sublime::SublimeProcessor proc;
    proc.setPlayConfigDetails (2, 2, rate, block);
    proc.prepareToPlay (rate, block);
    std::cout << "IR source: " << (proc.getShared().hasPrograms() ? String ("Vapor7") : proc.getShared().getVaporError()) << ", "
              << proc.library().getPrograms().size() << " programs, host programs " << proc.getNumPrograms() << std::endl;
    settle (proc, block, rate);
    const auto st = proc.getStatus();
    std::cout << "default: " << st.category << " " << st.number << " " << st.presetName << ", decay param "
              << proc.getAPVTS().getParameter (ParamID::decay)->getCurrentValueAsText() << " (native " << st.nativeRT << ")" << std::endl;
    std::cout << "Weave off here: these checks compare with the static response" << std::endl;
    proc.setWeaveForChecks (false);
    settle (proc, block, rate);

    {
        setParam (proc, ParamID::mix, 100.0f);
        settle (proc, block, rate);
        auto ir = proc.getCurrentIR();
        for (int side = 0; side < 2; ++side)
        {
            auto out = renderImpulse (proc, block, rate, ir->length() / rate + 0.5, side);
            const auto refL = wholeResponse (*ir, side == 0 ? 0 : 2), refR = wholeResponse (*ir, side == 0 ? 1 : 3);
            double e = 0, s = 0;
            for (size_t i = 0; i < out.l.size(); ++i)
            {
                const double a = i < refL.size() ? refL[i] : 0.0, b = i < refR.size() ? refR[i] : 0.0;
                e += (out.l[i] - a) * (out.l[i] - a) + (out.r[i] - b) * (out.r[i] - b);
                s += a * a + b * b;
            }
            const double resid = 10.0 * std::log10 (std::max (e, 1e-300) / s);
            std::cout << "mix 100 %, impulse " << (side == 0 ? "L" : "R") << ": plugin output vs designed response "
                      << String (resid, 1) << " dB" << std::endl;
            if (resid > -75.0) fail ("plugin output differs from the response");
        }
        setParam (proc, ParamID::mix, 35.0f);
    }

    {
        const auto& programs = proc.library().getPrograms();
        double minDb = 1e9, maxDb = -1e9;
        String minName, maxName;
        int silent = 0, nonFinite = 0;
        for (int i = 0; i < (int) programs.size(); ++i)
        {
            proc.setCurrentProgram (i);
            settle (proc, block, rate);
            setParam (proc, ParamID::mix, 100.0f);
            settle (proc, block, rate);
            auto out = renderImpulse (proc, block, rate, 1.0, 0);
            bool finite = true;
            for (size_t k = 0; k < out.l.size(); ++k) finite = finite && std::isfinite (out.l[k]) && std::isfinite (out.r[k]);
            const double db = 10.0 * std::log10 (std::pow (10.0, energyDb (out.l, 0, out.l.size()) / 10.0)
                                                 + std::pow (10.0, energyDb (out.r, 0, out.r.size()) / 10.0));
            const auto s = proc.getStatus();
            const String name = s.category + "/" + s.presetName;
            if (! finite) { ++nonFinite; fail (name + " not finite"); }
            if (db < -60.0) { ++silent; fail (name + " silent"); }
            if (s.category != programs[(size_t) i].category || s.presetName != programs[(size_t) i].name) fail (name + " wrong program loaded");
            if (db < minDb) { minDb = db; minName = name; }
            if (db > maxDb) { maxDb = db; maxName = name; }
        }
        std::cout << "all " << programs.size() << " programs sound: first second of wet energy " << String (minDb, 1) << " dB ("
                  << minName << ") .. " << String (maxDb, 1) << " dB (" << maxName << "), " << silent << " silent, "
                  << nonFinite << " non-finite" << std::endl;
    }

    {
        proc.selectPreset (kLargeHall, true);
        settle (proc, block, rate);
        setParam (proc, ParamID::mix, 100.0f);
        const float native = proc.getStatus().nativeRT;
        for (float factor : { 0.5f, 1.0f, 2.0f })
        {
            setParam (proc, ParamID::decay, native * factor);
            settle (proc, block, rate);
            auto ir = proc.getCurrentIR();
            auto out = renderImpulse (proc, block, rate, 20.0, 0);
            const double peak = std::max (*std::max_element (out.l.begin(), out.l.end()), -*std::min_element (out.l.begin(), out.l.end()));
            const double t60 = lastAbove (out.l, (float) (peak * 1e-3)) / rate;
            std::cout << "Large Hall decay x" << factor << ": param " << proc.getAPVTS().getParameter (ParamID::decay)->getCurrentValueAsText()
                      << ", built response " << String (ir->length() / rate, 2) << " s, -60 dB of peak reached at " << String (t60, 2) << " s" << std::endl;
        }
        setParam (proc, ParamID::decay, native);

        auto ir = proc.getCurrentIR();
        const size_t split = (size_t) (ir->splitSeconds * rate);
        auto windows = [&] (const Rendered& o) {
            return std::pair<double, double> { energyDb (o.l, 0, split), energyDb (o.l, split, split + (size_t) (0.4 * rate)) };
        };
        settle (proc, block, rate);
        quiet (proc, block, rate);
        const auto unducked = renderImpulse (proc, block, rate, 2.0, 0);
        const auto off = windows (unducked);
        setParam (proc, ParamID::duckThreshold, 0.0f);
        setParam (proc, sublime::SkyID::duckRatio, 1.0f);
        setParam (proc, sublime::SkyID::duckOn, 1.0f);
        settle (proc, block, rate);
        quiet (proc, block, rate);
        {
            const double idle = residualDb (renderImpulse (proc, block, rate, 2.0, 0).l, unducked.l);
            std::cout << "Late ducker on, nothing to duck: difference from off " << String (idle, 1) << " dB, split "
                      << (int) proc.getCurrentIR()->hasLate() << std::endl;
            if (! proc.getCurrentIR()->hasLate()) fail ("Late duck did not split the response");
            if (idle > -60.0) fail ("an idle ducker changes the reverb");
        }
        double earlyOnly = 0;
        {
            const auto parts = proc.getCurrentIR();
            const auto whole = wholeResponse (*parts, 0);
            earlyOnly = energyDb (parts->ch[0], 0, split) - energyDb (whole, 0, split);
        }
        setParam (proc, ParamID::duckThreshold, -60.0f);
        setParam (proc, ParamID::duckRelease, 1000.0f);
        setParam (proc, sublime::SkyID::duckRatio, 4.0f);
        std::pair<double, double> modes[2];
        for (int m = 0; m < 2; ++m)
        {
            setParam (proc, sublime::SkyID::duckMode, (float) m);
            settle (proc, block, rate);
            modes[m] = windows (renderImpulse (proc, block, rate, 2.0, 0));
        }
        std::cout << "duck 4:1 from -60 dB, split at " << String (1000.0 * ir->splitSeconds, 1) << " ms: early / late window change, Late mode "
                  << String (modes[0].first - off.first, 2) << " / " << String (modes[0].second - off.second, 2) << " dB, Wet mode "
                  << String (modes[1].first - off.first, 2) << " / " << String (modes[1].second - off.second, 2) << " dB" << std::endl;
        std::cout << "  the early part alone is " << String (earlyOnly, 2) << " dB of the early window" << std::endl;
        if (modes[0].first - off.first < std::min (0.0, earlyOnly) - 0.5 || modes[0].first - off.first > 1.0) fail ("Late duck touched the early reflections");
        if (modes[0].second - off.second > -6.0) fail ("Late duck did not duck the tail");
        if (modes[1].first - off.first > -3.0) fail ("Wet duck did not duck the early reflections");
        {
            setParam (proc, sublime::SkyID::duckMode, 0.0f);
            setParam (proc, sublime::SkyID::duckOn, 0.0f);
            setParam (proc, sublime::SkyID::vlfLevel, 0.0f);
            settle (proc, block, rate);
            const auto vlfOff = renderImpulse (proc, block, rate, 2.0, 0);
            setParam (proc, sublime::SkyID::duckOn, 1.0f);
            settle (proc, block, rate);
            const auto vlfDucked = renderImpulse (proc, block, rate, 2.0, 0);
            std::vector<float> dl (vlfOff.l.size());
            for (size_t i = 0; i < dl.size(); ++i) dl[i] = vlfOff.l[i] - vlfDucked.l[i];
            const double removed = energyDb (dl, 0, split) - energyDb (vlfOff.l, 0, split);
            std::cout << "Late duck with VLF 0 dB: early window " << String (energyDb (vlfDucked.l, 0, split) - energyDb (vlfOff.l, 0, split), 2)
                      << " dB (the VLF layer ducks; removed part " << String (removed, 1) << " dB of the window)" << std::endl;
        }
        setParam (proc, sublime::SkyID::duckOn, 0.0f);
        setParam (proc, sublime::SkyID::duckMode, 0.0f);
        setParam (proc, sublime::SkyID::vlfLevel, sublime::kVlfOffDb);

        setParam (proc, ParamID::mix, 35.0f);
        settle (proc, block, rate);
        const auto plain = renderImpulse (proc, block, rate, 2.0, 0);
        std::cout << "mix 35 %: dry " << String (plain.l[0], 4) << " (Smooth law)" << std::endl;
        if (std::abs (plain.l[0] - 1.0f) > 0.01f) fail ("Smooth law dry gain at 35 % is not unity");
    }

    {
        std::mt19937 rng (7);
        std::uniform_real_distribution<float> u (0.0f, 1.0f);
        auto& params = proc.getParameters();
        AudioBuffer<float> buf (2, block);
        MidiBuffer midi;
        std::normal_distribution<float> noise (0.0f, 0.1f);
        double peak = 0.0;
        bool finite = true;
        for (int round = 0; round < 40; ++round)
        {
            for (int k = 0; k < 6; ++k)
            {
                auto* prm = params[(int) (u (rng) * params.size()) % params.size()];
                prm->setValueNotifyingHost (u (rng));
            }
            for (int b = 0; b < (int) (0.25 * rate) / block; ++b)
            {
                for (int c = 0; c < 2; ++c)
                    for (int i = 0; i < block; ++i) buf.setSample (c, i, noise (rng));
                proc.processBlock (buf, midi);
                for (int c = 0; c < 2; ++c)
                    for (int i = 0; i < block; ++i)
                    {
                        const float v = buf.getSample (c, i);
                        finite = finite && std::isfinite (v);
                        peak = std::max (peak, (double) std::abs (v));
                    }
            }
        }
        proc.waitUntilIdle (20000);
        std::cout << "random parameter changes with noise in, 40 rounds: output " << (finite ? "finite" : "NOT FINITE")
                  << ", peak " << String (Decibels::gainToDecibels (peak), 1) << " dBFS" << std::endl;
        if (! finite) fail ("non-finite output under parameter changes");
    }

    {
        for (auto* prm : proc.getParameters()) prm->setValueNotifyingHost (prm->getDefaultValue());
        proc.selectPreset (kLargeHall, true);
        settle (proc, block, rate);
        MemoryBlock state;
        proc.getStateInformation (state);
        sublime::SublimeProcessor other;
        other.setPlayConfigDetails (2, 2, rate, block);
        other.prepareToPlay (rate, block);
        setParam (proc, ParamID::decay, 5.0f);
        setParam (proc, sublime::SkyID::eqOn, 1.0f);
        proc.selectPreset ("LS/Plates1/06 Vocal Plate", false);
        settle (proc, block, rate);
        proc.getStateInformation (state);
        other.setStateInformation (state.getData(), (int) state.getSize());
        settle (other, block, rate);
        const bool same = other.getPresetId() == proc.getPresetId()
                       && std::abs (other.getAPVTS().getRawParameterValue (ParamID::decay)->load() - 5.0f) < 1e-3f
                       && other.getAPVTS().getRawParameterValue (sublime::SkyID::eqOn)->load() > 0.5f;
        std::cout << "state round trip: " << (same ? "ok" : "MISMATCH") << " (" << other.getPresetId() << ", decay "
                  << other.getAPVTS().getParameter (ParamID::decay)->getCurrentValueAsText() << ")" << std::endl;
        if (! same) fail ("state round trip");
    }

    {
        // the factory delay: shown on a program that has it, in the response already, so the factory setting and
        // a lower level play the response; a higher level adds to it
        for (auto* prm : proc.getParameters()) prm->setValueNotifyingHost (prm->getDefaultValue());
        proc.selectPreset ("LS/Chambers1/19 Stone Chamber", true);
        settle (proc, block, rate);
        auto shown = [&] (const char* id) { return proc.getAPVTS().getRawParameterValue (id)->load(); };
        const float level = shown (ParamID::delayLevel), time = shown (ParamID::delayTime);
        quiet (proc, block, rate);
        const auto atFactory = renderImpulse (proc, block, rate, 2.0, 0);
        setParam (proc, ParamID::delayLevel, concert7::kDelayOffDb);
        settle (proc, block, rate);
        quiet (proc, block, rate);
        const auto off = renderImpulse (proc, block, rate, 2.0, 0);
        setParam (proc, ParamID::delayLevel, -6.0f);
        settle (proc, block, rate);
        quiet (proc, block, rate);
        const auto louder = renderImpulse (proc, block, rate, 2.0, 0);
        const double dOff = residualDb (off.l, atFactory.l), dLouder = residualDb (louder.l, atFactory.l);
        std::cout << "Stone Chamber factory delay " << String (level, 1) << " dB / " << String (time, 0) << " ms; off vs factory "
                  << String (dOff, 1) << " dB, -6 dB vs factory " << String (dLouder, 1) << " dB" << std::endl;
        if (std::abs (level + 10.0f) > 0.05f || std::abs (time - 236.0f) > 0.5f) fail ("the factory delay is not shown");
        if (dOff > -90.0) fail ("a delay below the factory level changed the response");
        if (dLouder < -40.0) fail ("a delay above the factory level did not add to the response");
        proc.selectPreset (kLargeHall, true);
        settle (proc, block, rate);
        if (shown (ParamID::delayLevel) > concert7::kDelayOffDb + 0.01f) fail ("a program without a delay kept one");
    }

    {
        for (auto* prm : proc.getParameters()) prm->setValueNotifyingHost (prm->getDefaultValue());
        proc.selectPreset (kLargeHall, true);
        settle (proc, block, rate);
        AudioBuffer<float> buf (2, block);
        MidiBuffer midi;
        std::mt19937 rng (3);
        std::normal_distribution<float> noise (0.0f, 0.1f);
        const int blocks = (int) (10.0 * rate) / block;
        double busy = 0.0;
        for (int b = 0; b < blocks; ++b)
        {
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < block; ++i) buf.setSample (c, i, noise (rng));
            const auto t0 = std::chrono::steady_clock::now();
            proc.processBlock (buf, midi);
            busy += seconds (t0);
        }
        std::cout << "CPU, Large Hall true stereo, block " << block << ": " << String (100.0 * busy / 10.0, 2)
                  << " % of real time on the audio thread (convolver tail threads not counted)" << std::endl;
    }

    std::cout << (failures == 0 ? "plugin checks passed" : String (failures) + " failures") << std::endl;
    return failures == 0 ? 0 : 1;
}
}

namespace
{
double waitForReverb (AudioProcessor& proc, double rate, int block, double limitSeconds)
{
    AudioBuffer<float> b (std::max (proc.getTotalNumInputChannels(), proc.getTotalNumOutputChannels()), block);
    MidiBuffer midi;
    const double start = Time::getMillisecondCounterHiRes();
    const int round = (int) (0.3 * rate) / block;
    bool heard = false;
    while (! heard && Time::getMillisecondCounterHiRes() - start < limitSeconds * 1000.0)
    {
        for (int k = 0; k < round; ++k)
        {
            b.clear();
            if (k == 0) b.setSample (0, 0, 1.0f);
            proc.processBlock (b, midi);
            if (k > round / 4 && b.getMagnitude (0, 0, block) > 1e-6f) heard = true;
        }
        Thread::sleep (50);
    }
    const double taken = (Time::getMillisecondCounterHiRes() - start) / 1000.0;
    for (int pos = 0; pos < (int) (8.0 * rate); pos += block) { b.clear(); proc.processBlock (b, midi); }
    return heard ? taken : -1.0;
}

int cmdVst3 (const String& path, double rate, int block)
{
    int failures = 0;
    AudioPluginFormatManager fm;
    fm.addFormat (std::make_unique<VST3PluginFormat>());
    OwnedArray<PluginDescription> found;
    VST3PluginFormat vst3;
    vst3.findAllTypesForFile (found, path);
    if (found.isEmpty()) { std::cout << "no VST3 plugin in " << path << std::endl; return 1; }
    String err;
    auto inst = fm.createPluginInstance (*found[0], rate, block, err);
    if (inst == nullptr) { std::cout << "cannot load: " << err << std::endl; return 1; }
    std::cout << "loaded " << inst->getName() << ", " << inst->getParameters().size() << " parameters, " << inst->getNumPrograms()
              << " programs, program 0 = " << inst->getProgramName (0) << std::endl;
    inst->setPlayConfigDetails (2, 2, rate, block);
    inst->prepareToPlay (rate, block);
    Thread::sleep (1500);
    const double first = waitForReverb (*inst, rate, block, 40.0);
    std::cout << (first < 0.0 ? "FAIL no reverb" : "reverb heard") << ", waited " << String (first, 1) << " s more" << std::endl;
    if (first < 0.0) ++failures;
    AudioBuffer<float> buf (2, block);
    MidiBuffer midi;
    std::vector<float> l;
    for (int pos = 0; pos < (int) (4.0 * rate); pos += block)
    {
        buf.clear();
        if (pos == 0) buf.setSample (0, 0, 1.0f);
        inst->processBlock (buf, midi);
        l.insert (l.end(), buf.getReadPointer (0), buf.getReadPointer (0) + block);
    }
    bool finite = true;
    for (float v : l) finite = finite && std::isfinite (v);
    for (double t : { 0.1, 0.5, 1.0, 2.0, 3.0 })
    {
        const size_t a = (size_t) (t * rate);
        std::cout << "  " << t << " s: " << String (energyDb (l, a, a + 4800) - 10.0 * std::log10 (4800.0), 1) << " dB rms" << std::endl;
    }
    std::cout << "output " << (finite ? "finite" : "NOT FINITE") << std::endl;
    for (const auto& set : { AudioChannelSet::quadraphonic(), AudioChannelSet::create5point1(), AudioChannelSet::create7point1(),
                             AudioChannelSet::create7point1point2(), AudioChannelSet::create7point1point4() })
    {
        auto sur = fm.createPluginInstance (*found[0], rate, block, err);
        AudioProcessor::BusesLayout layout = sur->getBusesLayout();
        layout.getChannelSet (true, 0) = set;
        layout.getChannelSet (false, 0) = set;
        if (layout.inputBuses.size() > 1) layout.getChannelSet (true, 1) = set;
        const bool ok = sur->setBusesLayout (layout);
        std::cout << "  sidechain " << sur->getBusesLayout().getChannelSet (true, 1).getDescription() << std::endl;
        const int n = set.size();
        String levels;
        int silent = 0;
        if (ok)
        {
            sur->prepareToPlay (rate, block);
            Thread::sleep (2500);
            if (waitForReverb (*sur, rate, block, 40.0) < 0.0) { ++failures; std::cout << "FAIL no reverb" << std::endl; }
            AudioBuffer<float> b (std::max (sur->getTotalNumInputChannels(), sur->getTotalNumOutputChannels()), block);
            std::vector<double> e ((size_t) n, 0.0);
            for (int pos = 0; pos < (int) (2.0 * rate); pos += block)
            {
                b.clear();
                if (pos == 0) b.setSample (0, 0, 1.0f);
                sur->processBlock (b, midi);
                for (int c = 0; c < n; ++c)
                    for (int i = 0; i < block; ++i) e[(size_t) c] += (double) b.getSample (c, i) * b.getSample (c, i);
            }
            const int lfe = set.getChannelIndexForType (AudioChannelSet::ChannelType::LFE);
            for (int c = 0; c < n; ++c)
            {
                levels << String (10.0 * std::log10 (e[(size_t) c] + 1e-30), 0) << " ";
                if (c != lfe && e[(size_t) c] < 1e-6) ++silent;
            }
        }
        std::cout << "surround " << set.getDescription() << ": " << (ok ? "accepted" : "REFUSED") << ", " << levels << "dB, "
                  << silent << " silent" << std::endl;
    }
    MemoryBlock state;
    if (std::unique_ptr<AudioProcessorEditor> ed { inst->createEditorIfNeeded() })
    {
        for (int i = 0; i < 10; ++i) MessageManager::getInstance()->runDispatchLoopUntil (30);
        std::cout << "editor opened, " << ed->getWidth() << "x" << ed->getHeight() << std::endl;
        inst->editorBeingDeleted (ed.get());
    }
    else std::cout << "no editor" << std::endl;
    inst->getStateInformation (state);
    std::cout << "state " << state.getSize() << " bytes" << std::endl;
    inst->releaseResources();
    return finite && failures == 0 ? 0 : 1;
}
}

namespace
{
double builtC80 (const sublime::SublimeProcessor& proc)
{
    const auto ir = proc.getCurrentIR();
    if (ir == nullptr) return 0.0;
    std::vector<double> x (ir->ch[0].begin(), ir->ch[0].end());
    if (ir->hasLate())
    {
        if (ir->late[0].size() > x.size()) x.resize (ir->late[0].size(), 0.0);
        for (size_t i = 0; i < ir->late[0].size(); ++i) x[i] += ir->late[0][i];
    }
    double peak = 0.0;
    for (double v : x) peak = std::max (peak, std::abs (v));
    size_t on = 0;
    while (on < x.size() && std::abs (x[on]) < 0.05 * peak) ++on;
    const size_t k = on + (size_t) (0.08 * ir->sampleRate);
    double a = 0.0, b = 0.0;
    for (size_t i = on; i < x.size(); ++i) (i < k ? a : b) += x[i] * x[i];
    return 10.0 * std::log10 (a / std::max (b, 1e-30));
}

double sourceC80 (const concert7::SourceIR& src)
{
    const auto& x = src.ch[0];
    double peak = 0.0;
    for (float v : x) peak = std::max (peak, (double) std::abs (v));
    size_t on = 0;
    while (on < x.size() && std::abs (x[on]) < 0.05 * peak) ++on;
    const size_t k = on + (size_t) (0.08 * src.sampleRate);
    double e = 0.0, l = 0.0;
    for (size_t i = on; i < x.size(); ++i) (i < k ? e : l) += (double) x[i] * x[i];
    return 10.0 * std::log10 (e / std::max (l, 1e-30));
}

int cmdLevels (const File& outDir, double rate, int block)
{
    MessageManager::getInstance();
    int failures = 0;
    auto fail = [&] (const String& m) { ++failures; std::cout << "FAIL " << m << std::endl; };
    sublime::SublimeProcessor proc;
    proc.setPlayConfigDetails (2, 2, rate, block);
    proc.prepareToPlay (rate, block);
    auto& shared = proc.getShared();
    if (! shared.hasPrograms()) { std::cout << "FAIL " << shared.getVaporError() << std::endl; return 1; }
    const auto& lib = proc.library();

    for (const char* id : { "LS/Halls1/01 Large Hall", "LS/Rooms1/27 Small Room", "LS/Nonlin/01 Nonlin A", "LS/Halls1/21 Vienna Hall" })
    {
        const auto* p = lib.find (id);
        if (p == nullptr) { fail (String ("missing ") + id); continue; }
        String err;
        auto plain = sublime::loadProgram (*p, rate, err, false);
        auto mixed = sublime::loadProgram (*p, rate, err, false, shared.levelsFor (*p));
        const auto* lv = shared.levelsFor (*p);
        const double a = sourceC80 (*plain), b = sourceC80 (*mixed);
        std::cout << "  " << id << ": head " << lv->headDb << " tail " << lv->tailDb << " dB, C80 " << String (a, 1) << " -> " << String (b, 1) << " dB" << std::endl;
        const double expect = lv->headDb - lv->tailDb;
        if (expect <= -3.0 && ! (b < a - 2.0)) fail (String (id) + ": a quieter head did not lower C80");
        if (expect >= 3.0 && ! (b > a + 2.0)) fail (String (id) + ": a quieter tail did not raise C80");
        if (std::abs (expect) < 0.5 && std::abs (b - a) > 0.1) fail (String (id) + ": equal levels changed the sound");
    }

    const String probe = "LS/Halls1/01 Large Hall";
    proc.setCurrentProgram (lib.indexOf (probe));
    settle (proc, block, rate);
    Thread::sleep (300);
    settle (proc, block, rate);
    String err;
    const auto* p = lib.find (probe);
    const double plain = sourceC80 (*sublime::loadProgram (*p, rate, err, false));
    const double played = builtC80 (proc);
    std::cout << probe << " as played: C80 " << String (played, 1) << " dB (without the levels " << String (plain, 1) << " dB)" << std::endl;
    if (! (played < plain - 3.0)) fail ("the plugin does not play the levels of the data file");

    std::unique_ptr<sublime::SublimeEditor> ed (dynamic_cast<sublime::SublimeEditor*> (proc.createEditor()));
    auto& gui = ed->getGui();
    outDir.createDirectory();
    double clock = 100.0;
    auto pump = [&] {
        ambience::GuiInput in;
        in.mouseX = 5; in.mouseY = 5; in.now = clock;
        clock += 0.05;
        gui.update (in);
        ed->tick();
    };
    auto shot = [&] (const String& name) {
        pump();
        auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
        auto file = outDir.getChildFile (name + ".png");
        file.deleteFile();
        FileOutputStream os (file);
        PNGImageFormat().writeImageToStream (img, os);
        std::cout << "wrote " << file.getFullPathName() << std::endl;
    };
    shot ("main");
    std::cout << (failures == 0 ? "levels checks passed" : "levels checks failed") << std::endl;
    return failures;
}

int cmdStart (const File& data, const File& outDir, double rate, int block, float shotScale)
{
    MessageManager::getInstance();
    int failures = 0;
    auto fail = [&] (const String& m) { ++failures; std::cout << "FAIL " << m << std::endl; };
    auto wait = [] (int ms) { MessageManager::getInstance()->runDispatchLoopUntil (ms); };
    sublime::SublimeProcessor proc, second, session;
    auto& shared = proc.getShared();
    if (shared.hasPrograms()) { std::cout << "FAIL programs found: run with SUBLIME7_VAPOR=off SUBLIME7_PACK=off" << std::endl; return 1; }
    for (auto* p : { &proc, &second, &session })
    {
        p->setPlayConfigDetails (2, 2, rate, block);
        p->prepareToPlay (rate, block);
    }
    {
        const String xml = "<Sublime7 presetId=\"LS/Plates1/06 Vocal Plate\"><PARAM id=\"decay\" value=\"5.0\"/></Sublime7>";
        MemoryBlock state;
        AudioProcessor::copyXmlToBinary (*parseXML (xml), state);
        session.setStateInformation (state.getData(), (int) state.getSize());
    }
    wait (500);
    auto passes = [&] (sublime::SublimeProcessor& p, float& dry, float& after) {
        AudioBuffer<float> b (2, block);
        MidiBuffer m;
        bool finite = true;
        dry = after = 0.0f;
        for (int i = 0; i < 200; ++i)
        {
            b.clear();
            if (i == 100) b.setSample (0, 0, 1.0f);
            p.processBlock (b, m);
            if (i == 100) dry = b.getSample (0, 0);
            for (int c = 0; c < 2; ++c)
                for (int s = 0; s < block; ++s)
                {
                    finite = finite && std::isfinite (b.getSample (c, s));
                    if (i > 100) after = std::max (after, std::abs (b.getSample (c, s)));
                }
        }
        return finite;
    };
    float dry = 0.0f, after = 0.0f;
    if (! passes (proc, dry, after)) fail ("output not finite without programs");
    std::cout << "no programs: \"" << proc.getStatus().message << "\", impulse passes at " << dry << ", reverb " << after << std::endl;
    if (std::abs (dry - 1.0f) > 0.01f || after > 1e-6f) fail ("without programs the dry signal should pass alone");

    std::unique_ptr<sublime::SublimeEditor> ed (dynamic_cast<sublime::SublimeEditor*> (proc.createEditor()));
    auto& gui = ed->getGui();
    outDir.createDirectory();
    double clock = 100.0;
    auto click = [&] (double x, double y) {
        ambience::GuiInput in;
        in.mouseX = x * shotScale; in.mouseY = y * shotScale; in.now = clock;
        gui.update (in);
        in.left = true; clock += 0.05; in.now = clock;
        gui.update (in);
        in.left = false; clock += 0.05; in.now = clock;
        gui.update (in);
        clock += 1.0;
        ed->tick();
    };
    auto shot = [&] (const String& name) {
        ed->tick();
        auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, shotScale);
        auto file = outDir.getChildFile (name + ".png");
        file.deleteFile();
        FileOutputStream os (file);
        PNGImageFormat().writeImageToStream (img, os);
        std::cout << "wrote " << file.getFullPathName() << std::endl;
    };
    auto press = [&] (int action) {
        double x = 0, y = 0;
        ed->createComponentSnapshot (ed->getLocalBounds(), true, shotScale);
        if (! gui.devFind (action, x, y)) { fail ("no button " + String (action)); return; }
        click (x, y);
    };
    ed->tick();
    if (! gui.setupShown()) fail ("start screen");
    shot ("start");
    {
        press (-1);
        if (gui.setupShown()) fail ("LATER did not close the start screen");
        shot ("later");
        click (805, 30);
        click (600, 30);
        if (! gui.setupShown()) fail ("the program display did not open the start screen");
        press (-1);
        click (953, 28);
        if (! gui.setupShown()) fail ("the header button did not open the start screen");
    }
    if (session.getPresetId() != "LS/Plates1/06 Vocal Plate") fail ("a session lost its program without the data");

    if (data != File())
    {
        ed->addFromFile (data);
        if (! shared.hasPrograms() || gui.setupShown()) fail ("the data file was not added");
        for (int i = 0; i < 40; ++i) { wait (50); ed->tick(); }
        for (auto* p : { &proc, &second, &session }) p->waitUntilIdle (20000);
        shot ("added");
        for (auto* p : { &proc, &second, &session })
        {
            float d = 0.0f, a = 0.0f;
            passes (*p, d, a);
            std::cout << "after adding: " << p->getPresetId() << ", " << p->getNumPrograms() << " programs, decay "
                      << p->getAPVTS().getParameter (ParamID::decay)->getCurrentValueAsText() << ", reverb " << a << std::endl;
            if (a < 1e-5f) fail ("an open instance stayed silent after the data file was added");
        }
        if (proc.getPresetId() != "LS/Halls1/16 Amsterdam Hall" || second.getPresetId() != proc.getPresetId()) fail ("default program after adding");
        if (std::abs (proc.getAPVTS().getRawParameterValue (ParamID::decay)->load() - 2.3f) > 0.05f) fail ("factory settings after adding");
        if (session.getPresetId() != "LS/Plates1/06 Vocal Plate" || std::abs (session.getAPVTS().getRawParameterValue (ParamID::decay)->load() - 5.0f) > 0.01f)
            fail ("a session changed when the data file was added");
        if (sublime::Shared().getLibrary().getPrograms().size() != 221 && SystemStats::getEnvironmentVariable ("SUBLIME7_VAPOR", {}).isEmpty()) fail ("the data file was not remembered");
    }
    std::cout << (failures == 0 ? "start checks passed" : "start checks failed") << std::endl;
    return failures == 0 ? 0 : 1;
}

int cmdGui (const File& outDir, double rate, int block, float shotScale, bool light, int colour)
{
    MessageManager::getInstance();
    int failures = 0;
    auto fail = [&] (const String& m) { ++failures; std::cout << "FAIL " << m << std::endl; };
    sublime::SublimeProcessor proc;
    proc.setPlayConfigDetails (2, 2, rate, block);
    proc.prepareToPlay (rate, block);
    settle (proc, block, rate);
    MessageManager::getInstance()->runDispatchLoopUntil (100);
    settle (proc, block, rate);
    auto value = [&] (const char* id) { auto* p = proc.getAPVTS().getParameter (id); return p->convertFrom0to1 (p->getValue()); };
    auto noise = [&] (int blocks) {
        AudioBuffer<float> b (2, block);
        MidiBuffer m;
        Random r (1);
        for (int i = 0; i < blocks; ++i)
        {
            for (int c = 0; c < 2; ++c)
                for (int s = 0; s < block; ++s) b.setSample (c, s, 0.3f * (r.nextFloat() * 2.0f - 1.0f));
            proc.processBlock (b, m);
        }
    };
    noise (40);
    std::unique_ptr<sublime::SublimeEditor> ed (dynamic_cast<sublime::SublimeEditor*> (proc.createEditor()));
    if (ed == nullptr) { std::cout << "FAIL no editor" << std::endl; return 1; }
    ed->tick();
    outDir.createDirectory();
    auto& gui = ed->getGui();
    auto shot = [&] (const String& name) {
        noise (4);
        ed->tick();
        auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, shotScale);
        auto file = outDir.getChildFile (name + ".png");
        file.deleteFile();
        FileOutputStream os (file);
        PNGImageFormat().writeImageToStream (img, os);
        std::cout << "wrote " << file.getFullPathName() << " " << img.getWidth() << "x" << img.getHeight() << std::endl;
    };
    double clock = 100.0;
    auto click = [&] (double x, double y, int times = 1) {
        for (int i = 0; i < times; ++i)
        {
            ambience::GuiInput in;
            in.mouseX = x * shotScale; in.mouseY = y * shotScale; in.now = clock;
            gui.update (in);
            in.left = true; clock += 0.05; in.now = clock;
            gui.update (in);
            in.left = false; clock += 0.05; in.now = clock;
            gui.update (in);
        }
        clock += 1.0;
        ed->tick();
    };
    {
        namespace O = ambience::GuiOptions;
        const bool saved = ed->option (O::kLight);
        Colour corner[2];
        for (int i = 0; i < 2; ++i)
        {
            ed->setOption (O::kLight, i == 1);
            ed->tick();
            corner[i] = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f).getPixelAt (4, 100);
        }
        ed->setOption (O::kLight, light);
        if (corner[0].getBrightness() > 0.3f || corner[1].getBrightness() < 0.7f) fail ("light theme");
        if (! light) ed->setOption (O::kLight, saved);
    }
    if (colour >= 0) ed->setOption (ambience::GuiOptions::kColour0 + colour, true);
    else
    {
        namespace O = ambience::GuiOptions;
        const int start = proc.getCurrentProgram(), saved = proc.getShared().getColour();
        const auto& programs = proc.library().getPrograms();
        StringArray seen;
        ed->setOption (O::kColour0, true);
        for (int i = 0; i < (int) programs.size(); ++i)
        {
            const String section = programs[(size_t) i].category.retainCharacters ("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz");
            if (seen.contains (section)) continue;
            proc.setCurrentProgram (i);
            settle (proc, block, rate);
            shot ("colour-" + section.toLowerCase());
            seen.add (section);
            if (gui.accent() != seen.size()) fail ("colour of " + section + " on Auto: " + String (gui.accent()));
        }
        for (int c = 1; c <= ambience::AmbienceGui::kNumAccents; ++c)
        {
            ed->setOption (O::kColour0 + c, true);
            ed->tick();
            ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
            if (gui.accent() != c || ! ed->option (O::kColour0 + c) || ed->option (O::kColour0)) fail ("fixed colour " + String (c));
        }
        ed->setOption (O::kColour0 + saved, true);
        proc.setCurrentProgram (start);
    }
    settle (proc, block, rate);
    shot ("collapsed");
    gui.openSetup();
    shot ("setup");
    click (30, 70);
    gui.openAbout();
    shot ("about");
    click (814, 364);
    if (gui.aboutShown()) fail ("close did not close the about panel");
    gui.openAbout();
    click (30, 70);
    if (gui.aboutShown()) fail ("a click outside did not close the about panel");
    {
        namespace M = ambience::GuiMeters;
        std::cout << "meters: early " << ed->param (M::kBase + M::kEarly) << ", late " << ed->param (M::kBase + M::kLate) << std::endl;
        if (ed->param (M::kBase + M::kEarly) <= 0.0f || ed->param (M::kBase + M::kLate) <= 0.0f) fail ("early / late meters");
    }
    gui.devShow (true, 0);
    shot ("advanced");
    gui.devShow (true, 0, 1);
    setParam (proc, sublime::SkyID::duckOn, 1.0f);
    setParam (proc, ParamID::duckThreshold, -36.0f);
    setParam (proc, ParamID::predelaySync, 1.0f);
    setParam (proc, ParamID::delaySync, 1.0f);
    settle (proc, block, rate);
    shot ("ducker");
    {
        namespace M = ambience::GuiMeters;
        std::cout << "meters: gain reduction " << String (30.0f * ed->param (M::kBase + M::kGr), 1) << " dB" << std::endl;
        if (ed->param (M::kBase + M::kGr) <= 0.0f) fail ("gain reduction meter");
    }
    {
        const auto file = File::createTempFile (sublime::SublimeProcessor::kPresetExtension);
        const auto program = proc.getPresetId();
        setParam (proc, sublime::SkyID::duckTrim, 3.0f);
        const auto saved = proc.savePreset (file);
        proc.selectPresetByOffset (3);
        settle (proc, block, rate);
        const auto loaded = proc.loadPreset (file);
        settle (proc, block, rate);
        const float trim = proc.getAPVTS().getRawParameterValue (sublime::SkyID::duckTrim)->load();
        std::cout << "preset file: program " << proc.getPresetId() << ", trim " << trim << " dB" << std::endl;
        if (saved.isNotEmpty() || loaded.isNotEmpty() || proc.getPresetId() != program || std::abs (trim - 3.0f) > 0.01f) fail ("preset round trip " + saved + loaded);
        file.replaceWithText ("<Other/>");
        if (proc.loadPreset (file).isEmpty() || proc.getPresetId() != program) fail ("a foreign file loaded as a preset");
        file.replaceWithText ("<Sublime7 presetId=\"" + program + "\"><PARAM id=\"duckAmount\" value=\"12.0\"/></Sublime7>");
        proc.loadPreset (file);
        const float on = proc.getAPVTS().getRawParameterValue (sublime::SkyID::duckOn)->load(), ratio = proc.getAPVTS().getRawParameterValue (sublime::SkyID::duckRatio)->load();
        std::cout << "old project with Duck Amount 12 dB: ducker " << on << ", ratio " << ratio << std::endl;
        if (on < 0.5f || std::abs (ratio - 5.0f) > 0.05f) fail ("old Duck Amount");
        file.deleteFile();
        proc.selectPreset (program, true);
        setParam (proc, sublime::SkyID::duckOn, 0.0f);
        settle (proc, block, rate);
    }
    setParam (proc, ParamID::predelaySync, 0.0f);
    setParam (proc, ParamID::delaySync, 0.0f);
    gui.devShow (true, 1);
    shot ("eq");
    gui.devShow (false, 0);
    ed->setSize (gui.designWidth(), gui.designHeight());

    for (const auto& sset : { AudioChannelSet::create7point1point4(), AudioChannelSet::create5point1() })
    {
        const String tag = sset.size() == 12 ? "" : "-51";
        sublime::SublimeProcessor sp;
        AudioProcessor::BusesLayout layout;
        layout.inputBuses.add (sset);
        layout.inputBuses.add (AudioChannelSet::disabled());
        layout.outputBuses.add (sset);
        sp.setBusesLayout (layout);
        sp.setRateAndBufferSizeDetails (rate, block);
        sp.prepareToPlay (rate, block);
        settle (sp, block, rate);
        MessageManager::getInstance()->runDispatchLoopUntil (100);
        settle (sp, block, rate);
        auto feed = [&] (int blocks) {
            AudioBuffer<float> b (sset.size(), block);
            MidiBuffer m;
            Random r (2);
            for (int i = 0; i < blocks; ++i)
            {
                for (int c = 0; c < sset.size(); ++c)
                    for (int s = 0; s < block; ++s) b.setSample (c, s, (c == 3 ? 0.0f : 0.3f / (1 + c)) * (r.nextFloat() * 2.0f - 1.0f));
                sp.processBlock (b, m);
            }
        };
        feed (40);
        std::unique_ptr<sublime::SublimeEditor> se (dynamic_cast<sublime::SublimeEditor*> (sp.createEditor()));
        auto& sg = se->getGui();
        auto sshot = [&] (const String& name) {
            feed (4);
            se->tick();
            se->setSize (sg.designWidth(), sg.designHeight());
            auto img = se->createComponentSnapshot (se->getLocalBounds(), true, shotScale);
            auto file = outDir.getChildFile (name + ".png");
            file.deleteFile();
            FileOutputStream os (file);
            PNGImageFormat().writeImageToStream (img, os);
            std::cout << "wrote " << file.getFullPathName() << std::endl;
        };
        se->tick();
        for (int v = 0; v < 5; ++v)
        {
            sg.devMeterView (v);
            sshot ("surround-view" + String (v) + tag);
        }
        sg.devShow (true, 0, 2);
        sshot ("surround-tab" + tag);
        sg.devShow (false, 0);
        sg.devMeterView (2);
        se->tick();
        std::cout << "surround view: rows " << sp.rowMask.load() << ", channels " << sp.outputChannels.load() << std::endl;
        if (sset.size() == 12 && sp.rowMask.load() != 0b111011) fail ("7.1.4 row mask");
    }

    {
        const double x0 = 542.5 + 18, x1 = 777.75 - 18;
        click (x0 + 0.75 * (x1 - x0), 322);
        const float outDb = value (ParamID::gain);
        click (x0 + 0.75 * (x1 - x0), 322, 2);
        std::cout << "output slider at 75 %: " << outDb << " dB, double-click -> " << value (ParamID::gain) << " dB" << std::endl;
        if (std::abs (outDb - 3.0f) > 0.3f) fail ("output slider mapping");
        if (std::abs (value (ParamID::gain)) > 0.01f) fail ("output slider double-click reset");
        const double sx0 = 24 + 18, sx1 = 259.25 - 18;
        click (sx0 + 0.25 * (sx1 - sx0), 322);
        std::cout << "early/late slider at 25 %: early " << value (ParamID::early) << " dB, late " << value (ParamID::late) << " dB, text "
                  << ed->valueText (37, ed->param (37)) << std::endl;
        if (std::abs (value (ParamID::late) + 10.0f) > 0.2f || std::abs (value (ParamID::early)) > 0.01f) fail ("early/late slider mapping");  // 20 dB range
        click (sx0 + 0.5 * (sx1 - sx0), 322, 2);
        {
            // a double-click returns to the program's factory balance, else to 0 / 0; the slider shows
            // only the balance, so compare the difference (each side below 0 dB is the cut)
            const float fe = proc.factoryValue (ParamID::early), fl = proc.factoryValue (ParamID::late);
            const float wantBalance = std::isnan (fe) || std::isnan (fl) ? 0.0f : std::min (0.0f, fl) - std::min (0.0f, fe);
            const float balance = std::min (0.0f, value (ParamID::late)) - std::min (0.0f, value (ParamID::early));
            std::cout << "early/late double-click: early " << value (ParamID::early) << " dB, late " << value (ParamID::late)
                      << " dB (factory " << fe << " / " << fl << ")" << std::endl;
            if (std::abs (balance - wantBalance) > 0.2f) fail ("early/late double-click reset");
        }
        const bool kept = proc.getShared().isKept (ParamGroup::Output);
        click (704, 266);
        if (proc.getShared().isKept (ParamGroup::Output) == kept) fail ("lock did not toggle the kept Output group");
        click (704, 266);
        std::cout << "lock toggles Output group, now kept = " << (int) proc.getShared().isKept (ParamGroup::Output) << std::endl;
        const int before = proc.getCurrentProgram();
        click (930, 30);
        const int after = proc.getCurrentProgram();
        std::cout << "next program: " << before << " -> " << after << " (" << proc.getProgramName (after) << ")" << std::endl;
        if (after == before) fail ("next program arrow");
        settle (proc, block, rate);
        setParam (proc, ParamID::decay, 5.0f);
        const double dcx = (283.25 + 518.5) / 2;
        click (dcx, 196, 2);
        {
            // the factory Reverb Time
            const float factory = proc.factoryValue (ParamID::decay);
            const float want = std::isnan (factory) ? proc.getStatus().nativeRT : factory;
            std::cout << "decay double-click: " << value (ParamID::decay) << " s, factory " << factory << " s, native "
                      << proc.getStatus().nativeRT << " s" << std::endl;
            if (std::abs (value (ParamID::decay) - want) > 0.05f) fail ("decay double-click to the program's decay");
        }
        {
            auto wheel = [&] (double x, double y, double w) {
                ambience::GuiInput in;
                in.mouseX = x * shotScale; in.mouseY = y * shotScale; in.now = clock;
                gui.update (in);
                in.wheel = w;
                gui.update (in);
                clock += 1.0;
                ed->tick();
            };
            const double pcx = (24 + 259.25) / 2;
            click (pcx + 44, 266);
            const float note = value (ParamID::predelayNote), ms = value (ParamID::predelay);
            wheel (pcx, 196, 1.0);
            std::cout << "pre-delay metronome: sync " << value (ParamID::predelaySync) << ", wheel note " << note << " -> " << value (ParamID::predelayNote) << std::endl;
            if (value (ParamID::predelaySync) < 0.5f) fail ("pre-delay metronome");
            if (value (ParamID::predelayNote) != note + 1.0f || value (ParamID::predelay) != ms) fail ("synced pre-delay wheel");
            wheel (pcx, 196, -1.0);
            click (pcx + 44, 266);
            if (value (ParamID::predelaySync) > 0.5f) fail ("pre-delay metronome off");
            gui.devShow (true, 0);
            ed->setSize (gui.designWidth(), gui.designHeight());
            ed->tick();
            shot ("group-decay");
            const float mult = value (ParamID::lowMult), ratio = value (sublime::SkyID::duckRatio);
            const double px = 806;
            wheel (777, 510, 1.0);
            click (777, 443);
            click (px, 443);
            if (value (sublime::SkyID::duckOn) < 0.5f) fail ("ducker power button");
            click (px, 443);
            if (value (sublime::SkyID::duckOn) > 0.5f) fail ("ducker power button off");
            shot ("group-ducker");
            wheel (741, 510, 1.0);
            std::cout << "group tabs: Low Mult " << mult << " -> " << value (ParamID::lowMult) << ", Duck Ratio " << ratio << " -> " << value (sublime::SkyID::duckRatio) << std::endl;
            if (value (ParamID::lowMult) == mult) fail ("decay multiplier in the group");
            if (value (sublime::SkyID::duckRatio) == ratio) fail ("ducker tab");
            setParam (proc, ParamID::lowMult, mult);
            setParam (proc, sublime::SkyID::duckRatio, ratio);
        }
        setParam (proc, ParamID::decay, 2.6f);
        setParam (proc, sublime::SkyID::eqOn, 1.0f);
        setParam (proc, sublime::SkyID::eqLoCutOn, 1.0f);
        setParam (proc, sublime::SkyID::eqLoCutFreq, 80.0f);
        setParam (proc, sublime::SkyID::eqLowOn, 1.0f);
        setParam (proc, sublime::SkyID::eqLowShelf, 1.0f);
        setParam (proc, sublime::SkyID::eqLowGain, -3.0f);
        setParam (proc, sublime::SkyID::eqHighOn, 1.0f);
        setParam (proc, sublime::SkyID::eqHighShelf, 1.0f);
        setParam (proc, sublime::SkyID::eqHighGain, -4.5f);
        setParam (proc, sublime::SkyID::eqHighFreq, 6000.0f);
        setParam (proc, sublime::SkyID::eqMidOn, 1.0f);
        setParam (proc, sublime::SkyID::eqMidFreq, 2500.0f);
        setParam (proc, sublime::SkyID::eqMidGain, -2.0f);
        setParam (proc, sublime::SkyID::eqMidQ, 1.2f);
        setParam (proc, sublime::SkyID::eqHiCutOn, 1.0f);
        setParam (proc, sublime::SkyID::eqHiCutFreq, 14000.0f);
        settle (proc, block, rate);
        gui.devShow (true, 1);
        ed->setSize (gui.designWidth(), gui.designHeight());
        shot ("readme");
    }
    {
        // moving a Master EQ control switches its band and the Master EQ on (automation does not)
        auto on = [&] (const char* id) { return proc.getAPVTS().getRawParameterValue (id)->load() > 0.5f; };
        setParam (proc, sublime::SkyID::eqOn, 0.0f);
        setParam (proc, sublime::SkyID::eqMidOn, 0.0f);
        setParam (proc, sublime::SkyID::eqMidGain, 3.0f);
        const bool byAutomation = on (sublime::SkyID::eqOn) || on (sublime::SkyID::eqMidOn);
        ed->beginEdit (57); ed->setParam (57, 0.6f); ed->endEdit (57);
        std::cout << "EQ mid gain moved: Master EQ " << (on (sublime::SkyID::eqOn) ? "on" : "off") << ", mid band "
                  << (on (sublime::SkyID::eqMidOn) ? "on" : "off") << std::endl;
        if (byAutomation) fail ("automation switched the Master EQ on");
        if (! on (sublime::SkyID::eqOn) || ! on (sublime::SkyID::eqMidOn)) fail ("moving an EQ control did not switch it on");
        setParam (proc, sublime::SkyID::eqOn, 0.0f);
        setParam (proc, sublime::SkyID::eqMidOn, 0.0f);
        setParam (proc, sublime::SkyID::eqMidGain, 0.0f);
    }
    std::cout << (failures == 0 ? "gui checks passed" : "gui checks FAILED") << std::endl;
    return failures == 0 ? 0 : 1;
}
}

int cmdSurround (double rate, int block)
{
    MessageManager::getInstance();
    int failures = 0;
    auto fail = [&] (const String& m) { ++failures; std::cout << "FAIL " << m << std::endl; };
    using Set = AudioChannelSet;

    {
        sublime::SublimeProcessor proc;
        proc.setPlayConfigDetails (2, 2, rate, block);
        proc.prepareToPlay (rate, block);
        settle (proc, block, rate);
        auto ir = proc.getCurrentIR();
        auto d = concert7::decorrelateIR (*ir, 0x5eed0000LL + 7919LL);
        double worstLevel = 0, worstCorr = 0;
        for (int c = 0; c < 4; ++c)
        {
            const auto& a = ir->ch[(size_t) c];
            const auto& b = d->ch[(size_t) c];
            double ea = 0, eb = 0, ab = 0;
            for (size_t i = 0; i < a.size(); ++i) { ea += (double) a[i] * a[i]; eb += (double) b[i] * b[i]; ab += (double) a[i] * b[i]; }
            worstLevel = std::max (worstLevel, std::abs (10.0 * std::log10 (eb / ea)));
            worstCorr = std::max (worstCorr, std::abs (ab / std::sqrt (ea * eb)));
            const size_t split = (size_t) (ir->splitSeconds * ir->sampleRate);
            std::vector<float> va (a.begin(), a.end()), vb (b.begin(), b.end());
            if (c == 0)
                std::cout << "decorrelated path 0: early " << String (energyDb (vb, 0, split) - energyDb (va, 0, split), 2) << " dB, late "
                          << String (energyDb (vb, split, vb.size()) - energyDb (va, split, va.size()), 2) << " dB vs original" << std::endl;
        }
        std::cout << "decorrelated response: level within " << String (worstLevel, 2) << " dB, correlation with original at most "
                  << String (worstCorr, 3) << std::endl;
        if (worstLevel > 1.0) fail ("decorrelated level");
        if (worstCorr > 0.1) fail ("decorrelated correlation");
    }

    for (const auto& named : { Set::quadraphonic(), Set::create7point1(), Set::create5point1point4(), Set::create7point1point4(),
                               Set::create7point1point6(), Set::create9point1point6() })
    {
        Set plain;
        for (int c = 0; c < named.size(); ++c) plain.addChannel ((Set::ChannelType) ((int) Set::left + c));
        const auto a = sublime::makeSurroundLayout (Set::stereo(), named), b = sublime::makeSurroundLayout (plain, plain);
        auto rowsA = a.outRow, rowsB = b.outRow;
        std::sort (rowsA.begin(), rowsA.end());
        std::sort (rowsB.begin(), rowsB.end());
        bool same = sublime::channelCountOnly (plain) && ! sublime::channelCountOnly (named) && a.planes.size() == b.planes.size()
                    && a.lfeOut == b.lfeOut && a.centreOut == b.centreOut && rowsA == rowsB;
        for (int c = 0; c < b.numOut; ++c) same = same && b.dryFrom[(size_t) c] == c;
        std::cout << named.size() << " plain channels as " << named.getDescription() << (same ? " ok" : " WRONG") << std::endl;
        if (! same) fail ("plain channel count layout");
    }
    struct Case { const char* name; Set in, out; };
    const std::vector<Case> cases { { "stereo -> 5.1", Set::stereo(), Set::create5point1() },
                                    { "5.1 -> 5.1", Set::create5point1(), Set::create5point1() },
                                    { "mono -> 5.1", Set::mono(), Set::create5point1() },
                                    { "7.1.4 -> 7.1.4", Set::create7point1point4(), Set::create7point1point4() } };
    for (const auto& cs : cases)
    {
        sublime::SublimeProcessor proc;
        AudioProcessor::BusesLayout layout;
        layout.inputBuses.add (cs.in);
        layout.inputBuses.add (Set::disabled());
        layout.outputBuses.add (cs.out);
        if (! proc.setBusesLayout (layout)) { fail (String (cs.name) + " layout refused"); continue; }
        const int nIn = cs.in.size(), nOut = cs.out.size();
        proc.setRateAndBufferSizeDetails (rate, block);
        std::cout << cs.name << ": bus " << proc.getBus (true, 0)->getCurrentLayout().getDescription() << " -> "
                  << proc.getBus (false, 0)->getCurrentLayout().getDescription() << std::endl;
        proc.prepareToPlay (rate, block);
        std::cout << "  planes " << proc.numPlanes() << std::endl;
        settle (proc, block, rate);
        setParam (proc, ParamID::mix, 100.0f);
        settle (proc, block, rate);
        const int lfe = cs.out.getChannelIndexForType (Set::ChannelType::LFE);
        auto render = [&] (int inCh, double seconds) {
            const int total = (int) (seconds * rate) / block * block;
            std::vector<std::vector<float>> out ((size_t) nOut, std::vector<float> ((size_t) total));
            AudioBuffer<float> buf (std::max (nIn, nOut), block);
            MidiBuffer midi;
            for (int pos = 0; pos < total; pos += block)
            {
                buf.clear();
                if (pos == 0 && inCh >= 0) buf.setSample (inCh, 0, 1.0f);
                proc.processBlock (buf, midi);
                for (int c = 0; c < nOut; ++c)
                    std::copy (buf.getReadPointer (c), buf.getReadPointer (c) + block, out[(size_t) c].begin() + pos);
            }
            return out;
        };
        const int src = 0;
        auto out = render (src, 3.0);
        String levels;
        double eFront = 0;
        for (int c = 0; c < nOut; ++c)
        {
            const double e = energyDb (out[(size_t) c], 0, out[(size_t) c].size());
            if (c == src) eFront = e;
            levels << Set::getAbbreviatedChannelTypeName (cs.out.getTypeOfChannel (c)) << " " << String (e, 1) << "  ";
            if (c != lfe && e < -60.0) fail (String (cs.name) + " channel " + String (c) + " silent");
            if (c == lfe && e > -200.0) fail (String (cs.name) + " LFE got reverb");
        }
        std::cout << cs.name << ", impulse into ch 0 (mode Full): " << levels << std::endl;
        double worst = 0;
        String worstPair;
        std::vector<double> sum (out[0].size(), 0.0);
        double powerSum = 0;
        for (int a = 0; a < nOut; ++a)
        {
            if (a == lfe) continue;
            for (size_t i = 0; i < sum.size(); ++i) sum[i] += out[(size_t) a][i];
            for (size_t i = 0; i < sum.size(); ++i) powerSum += (double) out[(size_t) a][i] * out[(size_t) a][i];
            for (int b = a + 1; b < nOut; ++b)
            {
                if (b == lfe) continue;
                double ea = 0, eb = 0, ab = 0;
                const size_t from = (size_t) (0.1 * rate);
                for (size_t i = from; i < out[0].size(); ++i)
                {
                    ea += (double) out[(size_t) a][i] * out[(size_t) a][i];
                    eb += (double) out[(size_t) b][i] * out[(size_t) b][i];
                    ab += (double) out[(size_t) a][i] * out[(size_t) b][i];
                }
                const double r = std::abs (ab / std::sqrt (std::max (1e-30, ea * eb)));
                if (r > worst) { worst = r; worstPair = String (a) + "/" + String (b); }
            }
        }
        double sumE = 0;
        for (double v : sum) sumE += v * v;
        const double fold = 10.0 * std::log10 (sumE / powerSum);
        std::cout << "  tail correlation between channels at most " << String (worst, 3) << " (" << worstPair << "), fold-down to mono "
                  << String (fold, 2) << " dB vs power sum" << std::endl;
        if (worst > 0.35) fail (String (cs.name) + " channels correlated");
        if (std::abs (fold) > 2.0) fail (String (cs.name) + " fold-down gain");

        setParam (proc, sublime::SurID::mode, (float) sublime::kSurPlanes);
        settle (proc, block, rate);
        out = render (src, 2.0);
        String planesLevels;
        int leaked = 0;
        for (int c = 0; c < nOut; ++c)
        {
            const double e = energyDb (out[(size_t) c], 0, out[(size_t) c].size());
            planesLevels << String (e, 0) << " ";
            const int partner = cs.out.getChannelIndexForType (Set::ChannelType::right);
            if (c != src && c != partner && e > -120.0) ++leaked;
        }
        std::cout << "  mode Planes: " << planesLevels << "(" << leaked << " channels outside the front pair)" << std::endl;
        if (leaked > 0 && cs.in.size() > 1) fail (String (cs.name) + " Planes mode leaked");
        setParam (proc, sublime::SurID::mode, 0.0f);

        if (lfe >= 0 && cs.in.getChannelIndexForType (Set::ChannelType::LFE) >= 0)
        {
            const int lfeIn = cs.in.getChannelIndexForType (Set::ChannelType::LFE);
            proc.prepareToPlay (rate, block);
            settle (proc, block, rate);
            out = render (lfeIn, 0.5);
            double other = -400;
            for (int c = 0; c < nOut; ++c)
                if (c != lfe) other = std::max (other, energyDb (out[(size_t) c], 0, out[(size_t) c].size()));
            std::cout << "  LFE impulse: LFE out " << String (out[(size_t) lfe][0], 4) << ", loudest other channel " << String (other, 1) << " dB" << std::endl;
            if (std::abs (out[(size_t) lfe][0] - 1.0f) > 1e-6f || other > -200.0) fail (String (cs.name) + " LFE not passed through");
        }

        {
            AudioBuffer<float> buf (std::max (nIn, nOut), block);
            MidiBuffer midi;
            Random rng (5);
            const int blocks = (int) (10.0 * rate) / block;
            const auto t0 = std::chrono::steady_clock::now();
            for (int b = 0; b < blocks; ++b)
            {
                for (int c = 0; c < nIn; ++c)
                    for (int i = 0; i < block; ++i) buf.setSample (c, i, 0.1f * (rng.nextFloat() - 0.5f));
                for (int c = nIn; c < buf.getNumChannels(); ++c) buf.clear (c, 0, block);
                proc.processBlock (buf, midi);
            }
            std::cout << "  CPU " << String (100.0 * seconds (t0) / 10.0, 2) << " % of real time on the audio thread, "
                      << proc.numPlanes() << " planes" << std::endl;
        }
    }
    std::cout << (failures == 0 ? "surround checks passed" : String (failures) + " failures") << std::endl;
    return failures == 0 ? 0 : 1;
}

int cmdSurAll (double rate, int block, bool quick)
{
    MessageManager::getInstance();
    int failures = 0;
    auto fail = [&] (const String& m) { ++failures; std::cout << "FAIL " << m << std::endl; };
    using Set = AudioChannelSet;
    auto make = [&] (std::unique_ptr<sublime::SublimeProcessor>& proc, const Set& in, const Set& out, double sr) {
        proc = std::make_unique<sublime::SublimeProcessor>();
        AudioProcessor::BusesLayout layout;
        layout.inputBuses.add (in);
        layout.inputBuses.add (Set::disabled());
        layout.outputBuses.add (out);
        if (! proc->setBusesLayout (layout)) return false;
        proc->setRateAndBufferSizeDetails (sr, block);
        proc->prepareToPlay (sr, block);
        settle (*proc, block, sr);
        return true;
    };
    auto render = [&] (sublime::SublimeProcessor& proc, int nCh, double sr, double seconds, int inCh) {
        const int total = (int) (seconds * sr) / block * block;
        std::vector<std::vector<float>> out ((size_t) nCh, std::vector<float> ((size_t) total));
        AudioBuffer<float> buf (nCh, block);
        MidiBuffer midi;
        for (int pos = 0; pos < total; pos += block)
        {
            buf.clear();
            if (pos == 0) buf.setSample (inCh, 0, 1.0f);
            proc.processBlock (buf, midi);
            for (int c = 0; c < nCh; ++c)
                std::copy (buf.getReadPointer (c), buf.getReadPointer (c) + block, out[(size_t) c].begin() + pos);
        }
        return out;
    };
    struct Stat { double minDb = 1e9, spread = 0; String minName, spreadName; int bad = 0; };
    auto judge = [&] (const std::vector<std::vector<float>>& out, int lfe, const String& name, Stat& st) {
        double lo = 1e9, hi = -1e9;
        for (int c = 0; c < (int) out.size(); ++c)
        {
            bool finite = true;
            for (float v : out[(size_t) c]) finite = finite && std::isfinite (v);
            if (! finite) { ++st.bad; fail (name + " channel " + String (c) + " not finite"); continue; }
            if (c == lfe) continue;
            const double e = energyDb (out[(size_t) c], 0, out[(size_t) c].size());
            lo = std::min (lo, e);
            hi = std::max (hi, e);
        }
        if (lo < -60.0) { ++st.bad; fail (name + " a speaker is silent (" + String (lo, 1) + " dB)"); }
        if (lo < st.minDb) { st.minDb = lo; st.minName = name; }
        if (hi - lo > st.spread) { st.spread = hi - lo; st.spreadName = name; }
    };

    {
        std::unique_ptr<sublime::SublimeProcessor> proc;
        const auto set = Set::create5point1();
        if (! make (proc, set, set, rate)) { fail ("5.1 refused"); return 1; }
        setParam (*proc, ParamID::mix, 100.0f);
        const int lfe = set.getChannelIndexForType (Set::ChannelType::LFE);
        const auto& programs = proc->library().getPrograms();
        Stat st;
        double worstBuild = 0, sumBuild = 0;
        String slowName;
        int n = 0;
        for (int i = 0; i < (int) programs.size(); i += quick ? 9 : 1)
        {
            const auto t0 = std::chrono::steady_clock::now();
            proc->setCurrentProgram (i);
            proc->waitUntilIdle (60000);
            const double bt = seconds (t0);
            settle (*proc, block, rate);
            setParam (*proc, ParamID::mix, 100.0f);
            settle (*proc, block, rate);
            const String name = programs[(size_t) i].id;
            if (bt > worstBuild) { worstBuild = bt; slowName = name; }
            sumBuild += bt;
            ++n;
            judge (render (*proc, set.size(), rate, 1.0, 0), lfe, name, st);
        }
        std::cout << "5.1, " << n << " programs, impulse into L: quietest speaker " << String (st.minDb, 1) << " dB (" << st.minName
                  << "), widest speaker spread " << String (st.spread, 1) << " dB (" << st.spreadName << "), " << st.bad << " bad" << std::endl;
        std::cout << "  program change incl. 2 decorrelated responses: mean " << String (sumBuild / std::max (1, n), 2) << " s, slowest "
                  << String (worstBuild, 2) << " s (" << slowName << ")" << std::endl;
        if (worstBuild > 10.0) fail ("5.1 program change too slow");

        proc->selectPreset (kLargeHall, true);
        settle (*proc, block, rate);
        setParam (*proc, ParamID::mix, 100.0f);
        const auto names = sublime::surroundModeNames();
        for (int m = 0; m < sublime::kNumSurroundModes; ++m)
        {
            setParam (*proc, sublime::SurID::mode, (float) m);
            settle (*proc, block, rate);
            auto out = render (*proc, set.size(), rate, 1.5, 0);
            String levels;
            bool finite = true;
            for (int c = 0; c < set.size(); ++c)
            {
                for (float v : out[(size_t) c]) finite = finite && std::isfinite (v);
                levels << String (energyDb (out[(size_t) c], 0, out[(size_t) c].size()), 0) << " ";
            }
            std::cout << "  " << names[m].paddedRight (' ', 26) << levels << std::endl;
            if (! finite) fail (names[m] + " not finite");
        }
        setParam (*proc, sublime::SurID::mode, 0.0f);
        for (bool flip : { false, true })
            for (bool toCentre : { false, true })
            {
                setParam (*proc, sublime::SurID::flip, flip ? 1.0f : 0.0f);
                setParam (*proc, sublime::SurID::toCentre, toCentre ? 1.0f : 0.0f);
                settle (*proc, block, rate);
                auto out = render (*proc, set.size(), rate, 1.5, set.getChannelIndexForType (Set::ChannelType::leftSurround));
                const int c = set.getChannelIndexForType (Set::ChannelType::centre);
                std::cout << "  impulse into Ls, flip " << (int) flip << ", feed centre " << (int) toCentre << ": L "
                          << String (energyDb (out[0], 0, out[0].size()), 1) << ", C " << String (energyDb (out[(size_t) c], 0, out[(size_t) c].size()), 1)
                          << ", Ls " << String (energyDb (out[4], 0, out[4].size()), 1) << " dB" << std::endl;
            }
        setParam (*proc, sublime::SurID::flip, 0.0f);
        setParam (*proc, sublime::SurID::toCentre, 1.0f);

        const auto sl = sublime::makeSurroundLayout (set, set);
        for (int ch : { 0, 4 })
        {
            const int r = sublime::outputRow (sl, ch, false);
            setParam (*proc, sublime::SurID::trim[r], -24.0f);
            settle (*proc, block, rate);
            auto out = render (*proc, set.size(), rate, 1.0, 0);
            const double e = energyDb (out[(size_t) ch], 0, out[(size_t) ch].size());
            std::cout << "  trim " << sublime::surroundRowName (r) << " Off: that speaker " << String (e, 1) << " dB" << std::endl;
            if (e > -30.0) fail ("trim Off leaves reverb");
            setParam (*proc, sublime::SurID::trim[r], 0.0f);
        }
    }

    struct Mode { const char* name; double sr; bool lowCpu, half; Set set; int large = 0; };
    const std::vector<Mode> modes { { "5.1 44.1 k", 44100, false, false, Set::create5point1() },
                                    { "5.1 96 k", 96000, false, false, Set::create5point1() },
                                    { "5.1 96 k half rate", 96000, false, true, Set::create5point1() },
                                    { "5.1 low cpu", rate, true, false, Set::create5point1() },
                                    { "5.1 large blocks", rate, false, false, Set::create5point1(), sublime::SublimeProcessor::kLargeBlock },
                                    { "5.1 96 k half large", 96000, false, true, Set::create5point1(), sublime::SublimeProcessor::kLargeBlock },
                                    { "7.1.4 low cpu", rate, true, false, Set::create7point1point4() },
                                    { "7.1.4 96 k half rate", 96000, false, true, Set::create7point1point4() },
                                    { "quad", rate, false, false, Set::quadraphonic() },
                                    { "LCR", rate, false, false, Set::createLCR() },
                                    { "9.1.6", rate, false, false, Set::create9point1point6() } };
    for (const auto& md : modes)
    {
        std::unique_ptr<sublime::SublimeProcessor> proc;
        if (! make (proc, Set::stereo(), md.set, md.sr)) { fail (String (md.name) + " refused"); continue; }
        proc->setLowCpu (md.lowCpu);
        proc->setLargeBlock (md.large);
        proc->setUnderSampling (md.half);
        MessageManager::getInstance()->runDispatchLoopUntil (50);
        proc->prepareToPlay (md.sr, block);
        settle (*proc, block, md.sr);
        setParam (*proc, ParamID::mix, 100.0f);
        settle (*proc, block, md.sr);
        Stat st;
        const int lfe = md.set.getChannelIndexForType (Set::ChannelType::LFE);
        judge (render (*proc, md.set.size(), md.sr, 1.5, 0), lfe, md.name, st);
        AudioBuffer<float> buf (md.set.size(), block);
        MidiBuffer midi;
        Random rng (3);
        const int blocks = (int) (10.0 * md.sr) / block;
        const auto t0 = std::chrono::steady_clock::now();
        for (int b = 0; b < blocks; ++b)
        {
            buf.clear();
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < block; ++i) buf.setSample (c, i, 0.1f * (rng.nextFloat() - 0.5f));
            proc->processBlock (buf, midi);
        }
        std::cout << String (md.name).paddedRight (' ', 22) << proc->numPlanes() << " planes, quietest speaker " << String (st.minDb, 1)
                  << " dB, spread " << String (st.spread, 1) << " dB, latency " << proc->getLatencySamples() << ", CPU "
                  << String (100.0 * seconds (t0) / 10.0, 2) << " %" << std::endl;
    }
    std::cout << (failures == 0 ? "surround sweep passed" : String (failures) + " failures") << std::endl;
    return failures == 0 ? 0 : 1;
}

int cmdGolden (const File& outFile, int block)
{
    MessageManager::getInstance();
    FileOutputStream os (outFile);
    if (! os.openedOk()) { std::cout << "cannot write " << outFile.getFullPathName() << std::endl; return 1; }
    os.setPosition (0);
    os.truncate();
    struct Scene { const char* name; double rate; std::vector<std::pair<const char*, float>> set; bool lowCpu, half; };
    const std::vector<Scene> scenes {
        { "default", 48000, {}, false, false },
        { "decay", 48000, { { ParamID::decay, 4.0f } }, false, false },
        { "late duck vlf", 48000, { { sublime::SkyID::duckOn, 1.0f }, { ParamID::duckThreshold, -40.0f }, { sublime::SkyID::vlfLevel, 0.0f } }, false, false },
        { "wet duck predelay echo", 48000, { { sublime::SkyID::duckMode, 1.0f }, { sublime::SkyID::duckOn, 1.0f }, { ParamID::predelay, 40.0f },
                                             { ParamID::delayLevel, -10.0f } }, false, false },
        { "early late eq", 48000, { { ParamID::late, -6.0f }, { sublime::SkyID::eqOn, 1.0f }, { sublime::SkyID::eqMidOn, 1.0f },
                                    { sublime::SkyID::eqMidGain, 6.0f } }, false, false },
        { "low cpu", 48000, { { ParamID::mix, 60.0f } }, true, false },
        { "half rate", 96000, {}, false, true },
    };
    for (const auto& sc : scenes)
    {
        sublime::SublimeProcessor proc;
        proc.setLowCpu (sc.lowCpu);
        proc.setUnderSampling (sc.half);
        proc.setPlayConfigDetails (2, 2, sc.rate, block);
        proc.prepareToPlay (sc.rate, block);
        settle (proc, block, sc.rate);
        for (const auto& [id, v] : sc.set) setParam (proc, id, v);
        settle (proc, block, sc.rate);
        Random rng (1234);
        AudioBuffer<float> buf (2, block);
        MidiBuffer midi;
        const int total = (int) (2.5 * sc.rate) / block;
        double energy = 0;
        for (int b = 0; b < total; ++b)
        {
            buf.clear();
            for (int i = 0; i < block; ++i)
            {
                const int pos = b * block + i;
                if (pos == 0) buf.setSample (0, i, 1.0f);
                if (pos > (int) (0.5 * sc.rate) && pos < (int) (0.7 * sc.rate))
                {
                    buf.setSample (0, i, 0.2f * (rng.nextFloat() - 0.5f));
                    buf.setSample (1, i, 0.2f * (rng.nextFloat() - 0.5f));
                }
            }
            proc.processBlock (buf, midi);
            for (int c = 0; c < 2; ++c)
            {
                os.write (buf.getReadPointer (c), (size_t) block * sizeof (float));
                for (int i = 0; i < block; ++i) energy += (double) buf.getSample (c, i) * buf.getSample (c, i);
            }
        }
        std::cout << sc.name << ": energy " << String (10.0 * std::log10 (energy + 1e-30), 3) << " dB" << std::endl;
    }
    return 0;
}

namespace weavecheck
{
using sublime::WeaveConvolver;

std::vector<double> fftConvolve (const std::vector<float>& a, const std::vector<float>& b)
{
    size_t n = 1;
    while (n < a.size() + b.size()) n <<= 1;
    audiofft::AudioFFT fft;
    fft.init (n);
    const size_t bins = audiofft::AudioFFT::ComplexSize (n);
    std::vector<float> x (n, 0.0f), y (n, 0.0f), ar (bins), ai (bins), br (bins), bi (bins);
    std::copy (a.begin(), a.end(), x.begin());
    std::copy (b.begin(), b.end(), y.begin());
    fft.fft (x.data(), ar.data(), ai.data());
    fft.fft (y.data(), br.data(), bi.data());
    for (size_t i = 0; i < bins; ++i)
    {
        const float r = ar[i] * br[i] - ai[i] * bi[i], m = ar[i] * bi[i] + ai[i] * br[i];
        ar[i] = r; ai[i] = m;
    }
    fft.ifft (x.data(), ar.data(), ai.data());
    return std::vector<double> (x.begin(), x.begin() + (long) (a.size() + b.size() - 1));
}

double residualDb (const std::vector<float>& outL, const std::vector<float>& outR, const std::vector<double>& refL,
                   const std::vector<double>& refR, size_t len)
{
    double e = 0.0, s = 0.0;
    for (size_t i = 0; i < len; ++i)
    {
        const double a = i < refL.size() ? refL[i] : 0.0, b = i < refR.size() ? refR[i] : 0.0;
        e += (outL[i] - a) * (outL[i] - a) + (outR[i] - b) * (outR[i] - b);
        s += a * a + b * b;
    }
    return 10.0 * std::log10 (std::max (e, 1e-300) / s);
}

int convolverExactness()
{
    const double sr = 48000.0;
    const int K = WeaveClock::kTails, L = (int) (1.5 * sr), N = (int) (3.0 * sr);
    std::mt19937 rng (7);
    std::normal_distribution<float> gauss;
    std::vector<WeaveConvolver::Response> tails ((size_t) K);
    for (auto& t : tails)
        for (auto& c : t)
        {
            c.resize ((size_t) L);
            for (int i = 0; i < L; ++i) c[(size_t) i] = 0.1f * gauss (rng) * std::exp (-3.0f * (float) i / (float) L);
        }
    std::vector<float> x[2];
    for (auto& v : x)
    {
        v.resize ((size_t) N);
        for (int i = 0; i < N; ++i) v[(size_t) i] = (i > N / 3 && i < N / 2) ? 0.0f : gauss (rng);
    }
    std::vector<std::vector<float>> g ((size_t) K, std::vector<float> ((size_t) N, 0.0f));
    WeaveClock clock;
    const double inc = 3.0 / sr;
    for (int i = 0; i < N; ++i)
    {
        const float d = std::min (1.0f, (float) i / (float) (N / 4));
        const float angle = MathConstants<float>::halfPi * (float) clock.phase;
        g[0][(size_t) i] += 1.0f - d;
        g[(size_t) clock.current][(size_t) i] += d * std::cos (angle);
        g[(size_t) clock.next][(size_t) i] += d * std::sin (angle);
        clock.advance (inc);
    }

    int failures = 0;
    for (bool crossfeed : { true, false })
    {
        std::vector<double> refL ((size_t) (N + L), 0.0), refR ((size_t) (N + L), 0.0);
        for (int k = 0; k < K; ++k)
        {
            std::vector<float> gl ((size_t) N), gr ((size_t) N);
            for (int i = 0; i < N; ++i)
            {
                gl[(size_t) i] = x[0][(size_t) i] * g[(size_t) k][(size_t) i];
                gr[(size_t) i] = x[1][(size_t) i] * g[(size_t) k][(size_t) i];
            }
            const auto& t = tails[(size_t) k];
            auto add = [] (std::vector<double>& dst, const std::vector<double>& v) {
                for (size_t i = 0; i < std::min (dst.size(), v.size()); ++i) dst[i] += v[i];
            };
            add (refL, fftConvolve (gl, t[0]));
            add (refR, fftConvolve (gr, t[3]));
            if (crossfeed)
            {
                add (refR, fftConvolve (gl, t[1]));
                add (refL, fftConvolve (gr, t[2]));
            }
        }
        for (size_t headBlock : { (size_t) 64, (size_t) 256, (size_t) 1024 })
        {
            WeaveConvolver wc;
            std::vector<const WeaveConvolver::Response*> list;
            for (auto& t : tails) list.push_back (&t);
            wc.init (headBlock, std::max<size_t> (8192, 4 * headBlock), list, true);
            std::vector<float> outL ((size_t) (N + L), 0.0f), outR ((size_t) (N + L), 0.0f);
            std::uniform_int_distribution<int> blockLen (1, 700);
            const std::vector<float> zero ((size_t) (N + L), 0.0f);
            for (int pos = 0; pos < N + L;)
            {
                const int n = std::min (blockLen (rng), N + L - pos);
                std::array<const float*, WeaveClock::kTails> gp {};
                for (int k = 0; k < K; ++k)
                {
                    bool any = false;
                    for (int i = pos; i < std::min (N, pos + n) && ! any; ++i) any = g[(size_t) k][(size_t) i] != 0.0f;
                    gp[(size_t) k] = any ? g[(size_t) k].data() + pos : nullptr;
                }
                const float* l = pos < N ? x[0].data() + pos : zero.data();
                const float* r = pos < N ? x[1].data() + pos : zero.data();
                if (pos < N && pos + n > N)
                {
                    const int head = N - pos;
                    wc.process (l, r, gp.data(), outL.data() + pos, outR.data() + pos, (size_t) head, crossfeed);
                    for (auto& p : gp) p = nullptr;
                    wc.process (zero.data(), zero.data(), gp.data(), outL.data() + pos + head, outR.data() + pos + head,
                                (size_t) (n - head), crossfeed);
                }
                else
                {
                    if (pos >= N) for (auto& p : gp) p = nullptr;
                    wc.process (l, r, gp.data(), outL.data() + pos, outR.data() + pos, (size_t) n, crossfeed);
                }
                pos += n;
            }
            const double res = residualDb (outL, outR, refL, refR, (size_t) (N + L));
            const bool ok = res < -100.0;
            failures += ok ? 0 : 1;
            std::cout << "convolver vs direct, crossfeed " << (crossfeed ? "on " : "off") << ", head block " << headBlock
                      << ": " << String (res, 1) << " dB " << (ok ? "ok" : "FAIL") << std::endl;
        }
    }
    return failures;
}

struct Run
{
    std::vector<float> l, r;
    double seconds = 0.0;
};

Run runEngine (std::shared_ptr<const BuiltIR> ir, double sr, int block, const std::vector<float>& inL,
               const std::vector<float>& inR)
{
    ConvolutionEngine eng;
    eng.prepare (sr, block);
    eng.loadIR (ir, {});
    const int total = (int) inL.size() / block * block;
    std::vector<float> out ((size_t) block * 2 * WetStreams::kNumStreams);
    WetStreams ws;
    for (size_t i = 0; i < ws.ch.size(); ++i) ws.ch[i] = out.data() + i * (size_t) block;
    Run r;
    r.l.assign ((size_t) total, 0.0f);
    r.r.assign ((size_t) total, 0.0f);
    const auto t0 = std::chrono::steady_clock::now();
    for (int pos = 0; pos < total; pos += block)
    {
        eng.process (inL.data() + pos, inR.data() + pos, ws, block, true);
        for (int s = 0; s < WetStreams::kNumStreams; ++s)
            for (int i = 0; i < block; ++i)
            {
                r.l[(size_t) (pos + i)] += ws.l (s)[i];
                r.r[(size_t) (pos + i)] += ws.r (s)[i];
            }
    }
    r.seconds = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
    return r;
}

int onsetOf (const BuiltIR& ir)
{
    std::vector<double> power ((size_t) ir.length(), 0.0);
    for (const auto* part : { &ir.ch, &ir.late })
        for (const auto& x : *part)
            for (size_t n = 0; n < x.size(); ++n) power[n] += (double) x[n] * x[n];
    const double peak = *std::max_element (power.begin(), power.end());
    for (size_t n = 0; n < power.size(); ++n)
        if (power[n] > 0.01 * peak) return (int) n;
    return 0;
}

double residentMb()
{
   #if defined (__GLIBC__)
    const auto m = mallinfo2();
    return (double) (m.uordblks + m.hblkhd) / 1048576.0;
   #else
    return 0.0;
   #endif
}

int processorLoad()
{
    using Set = AudioChannelSet;
    const double rate = 48000.0;
    const int block = 512;
    int failures = 0;
    for (auto [name, set] : { std::pair<const char*, Set> { "stereo", Set::stereo() }, { "7.1.4", Set::create7point1point4() } })
    {
        const double base = residentMb();
        sublime::SublimeProcessor proc;
        AudioProcessor::BusesLayout layout;
        layout.inputBuses.add (set);
        layout.inputBuses.add (Set::disabled());
        layout.outputBuses.add (set);
        proc.setBusesLayout (layout);
        proc.setRateAndBufferSizeDetails (rate, block);
        proc.prepareToPlay (rate, block);
        proc.setWeaveForChecks (false);
        settle (proc, block, rate);
        const int nCh = set.size();
        auto run = [&] (double seconds) {
            AudioBuffer<float> buf (nCh, block);
            MidiBuffer midi;
            Random rng (5);
            const int blocks = (int) (seconds * rate) / block;
            double busy = 0.0, peak = 0.0;
            bool finite = true;
            for (int b = 0; b < blocks; ++b)
            {
                for (int c = 0; c < nCh; ++c)
                    for (int i = 0; i < block; ++i) buf.setSample (c, i, 0.05f * (rng.nextFloat() - 0.5f));
                const auto t0 = std::chrono::steady_clock::now();
                proc.processBlock (buf, midi);
                busy += std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
                for (int c = 0; c < nCh; ++c)
                    for (int i = 0; i < block; ++i)
                    {
                        const float v = buf.getSample (c, i);
                        finite = finite && std::isfinite (v);
                        peak = std::max (peak, (double) std::abs (v));
                    }
            }
            return std::make_tuple (100.0 * busy / seconds, peak, finite);
        };
        auto [cpuOff, peakOff, okOff] = run (6.0);
        const double memOff = residentMb() - base;
        proc.setWeaveForChecks (true);
        settle (proc, block, rate);
        auto [cpuOn, peakOn, okOn] = run (6.0);
        const double memOn = residentMb() - base;
        setParam (proc, ParamID::early, -1.0f);
        settle (proc, block, rate);
        auto [cpu2, peak2, ok2] = run (6.0);
        Thread::sleep (300);
        const double memAfter = residentMb() - base;
        std::cout << name << " (" << proc.numPlanes() << " planes): Weave off " << String (cpuOff, 2) << " % CPU, "
                  << String (memOff, 0) << " MB; on " << String (cpuOn, 2) << " % CPU, " << String (memOn, 0)
                  << " MB; after a rebuild " << String (cpu2, 2) << " % CPU, " << String (memAfter, 0) << " MB" << std::endl;
        if (! (okOff && okOn && ok2) || peakOn > 4.0 * std::max (peakOff, 1e-6)) { ++failures; std::cout << "FAIL output" << std::endl; }
    }
    return failures;
}

int processorTones()
{
    const double rate = 48000.0;
    const int block = 512;
    sublime::SublimeProcessor proc;
    proc.setPlayConfigDetails (2, 2, rate, block);
    proc.prepareToPlay (rate, block);
    settle (proc, block, rate);
    setParam (proc, ParamID::mix, 100.0f);
    std::cout << "plugin output, mix 100 %, held tones (16 from 200 Hz to 5 kHz), level at the tone in 50 ms windows, " << proc.getStatus().presetName << ":" << std::endl;
    for (bool on : { false, true })
    {
        proc.setWeaveForChecks (on);
        settle (proc, block, rate);
        double sumSd = 0.0, sumRange = 0.0;
        for (int t = 0; t < 16; ++t)
        {
            const double f = 200.0 * std::pow (25.0, t / 15.0);
            const int total = (int) (12 * rate) / block, from = (int) (6 * rate), win = (int) (0.05 * rate);
            std::vector<float> out ((size_t) (total * block));
            AudioBuffer<float> buf (2, block);
            MidiBuffer midi;
            for (int b = 0; b < total; ++b)
            {
                for (int i = 0; i < block; ++i)
                {
                    const float v = 0.1f * (float) std::sin (2.0 * MathConstants<double>::pi * f * (double) (b * block + i) / rate);
                    buf.setSample (0, i, v);
                    buf.setSample (1, i, v);
                }
                proc.processBlock (buf, midi);
                std::copy (buf.getReadPointer (0), buf.getReadPointer (0) + block, out.begin() + b * block);
            }
            std::vector<double> db;
            for (int a0 = from; a0 + win <= (int) out.size(); a0 += win)
            {
                double re = 0.0, im = 0.0;
                for (int i = a0; i < a0 + win; ++i)
                {
                    const double ph = 2.0 * MathConstants<double>::pi * f * (double) i / rate;
                    re += out[(size_t) i] * std::cos (ph);
                    im += out[(size_t) i] * std::sin (ph);
                }
                db.push_back (10.0 * std::log10 (re * re + im * im + 1e-30));
            }
            double m = 0.0, q = 0.0, lo = 1e9, hi = -1e9;
            for (double v : db) { m += v; lo = std::min (lo, v); hi = std::max (hi, v); }
            m /= (double) db.size();
            for (double v : db) q += (v - m) * (v - m);
            sumSd += std::sqrt (q / (double) db.size());
            sumRange += hi - lo;
        }
        std::cout << "  Weave " << (on ? "on " : "off") << ": spread " << String (sumSd / 16, 2) << " dB, range " << String (sumRange / 16, 1) << " dB" << std::endl;
    }
    return 0;
}
} // namespace weavecheck

int cmdWeave()
{
    MessageManager::getInstance();
    int failures = weavecheck::convolverExactness();
    failures += weavecheck::processorLoad();
    failures += weavecheck::processorTones();
    std::cout << (failures == 0 ? "weave: all ok" : "weave: FAILURES " + String (failures)) << std::endl;
    return failures == 0 ? 0 : 1;
}

std::shared_ptr<sublime::VaporBank> openVapor (Library& lib)
{
    String error;
    const auto bank = sublime::VaporBank::open (sublime::Shared::findVapor ({}, "Vapor7.irdata", "SUBLIME7_VAPOR"), {}, error);
    if (bank != nullptr) lib.useVapor (bank);
    else std::cout << "FAIL " << (error.isNotEmpty() ? error : String ("Vapor7.irdata was not found")) << std::endl;
    return bank;
}

int cmdTakes (const StringArray& ids)
{
    using namespace weavecheck;
    const double sr = 48000.0;
    const int block = 256;
    Library lib;
    if (openVapor (lib) == nullptr) return 1;

    int failures = 0;
    for (const auto& id : ids)
    {
        const auto* p = lib.find (id);
        if (p == nullptr) { std::cout << "no program " << id << std::endl; ++failures; continue; }
        {
            String err;
            auto t0 = std::chrono::steady_clock::now();
            auto src = sublime::loadProgram (*p, sr, err);
            const double load = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
            if (src == nullptr) { std::cout << err << std::endl; ++failures; continue; }
            std::cout << id << ": " << 1 + src->lateTakes.size()
                      << " takes, " << String (src->length() / sr, 2) << " s, RT " << String (src->nativeRT, 2) << " s, load "
                      << String (load, 2) << " s" << std::endl;

            std::vector<std::array<std::vector<float>, 4>> takes;
            takes.push_back (src->ch);
            for (size_t k = 0; k < src->lateTakes.size(); ++k)
            {
                auto t = src->earlyTakes[k];
                for (int c = 0; c < 4; ++c)
                    for (size_t i = 0; i < t[(size_t) c].size(); ++i) t[(size_t) c][i] += src->lateTakes[k][(size_t) c][i];
                takes.push_back (t);
            }

            for (bool split : { false, true })
            {
                DesignParams d;
                d.decay = src->nativeRT;
                d.splitLate = split;
                std::shared_ptr<const BuiltIR> still = designIR (*src, nullptr, d);
                d.strandCount = WeaveClock::kTails - 1;
                t0 = std::chrono::steady_clock::now();
                std::shared_ptr<const BuiltIR> ir = designIR (*src, nullptr, d);
                const double build = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();

                double worst = 0.0;
                size_t longest = 0;
                for (int k = 0; k < d.strandCount; ++k)
                {
                    const auto& want = takes[(size_t) k % takes.size()];
                    for (int c = 0; c < 4; ++c)
                    {
                        auto sample = [&] (const std::array<std::vector<float>, 4>& x, size_t i) {
                            return i < x[(size_t) c].size() ? (double) x[(size_t) c][i] : 0.0;
                        };
                        for (size_t i = 0; i < want[(size_t) c].size(); ++i)
                        {
                            double v = sample (ir->ch, i) + sample (ir->chStrands[(size_t) k], i);
                            if (split) v += sample (ir->late, i) + sample (ir->lateStrands[(size_t) k], i);
                            worst = std::max (worst, std::abs (v - want[(size_t) c][i]));
                        }
                        longest = std::max (longest, ir->chStrands[(size_t) k][(size_t) c].size());
                        if (split) longest = std::max (longest, ir->lateStrands[(size_t) k][(size_t) c].size());
                    }
                }
                std::cout << "  " << (split ? "early and late apart" : "one response") << ": " << ir->chStrands.size() << " + "
                          << ir->lateStrands.size() << " strands, longest " << String (longest / sr, 2) << " s, build "
                          << String (build, 2) << " s; mean + strand k = take k, max error " << String (worst, 9) << std::endl;
                if (worst > 1e-4) { ++failures; std::cout << "FAIL strands do not rebuild the takes" << std::endl; }
                {
                    auto longer = d;
                    longer.decay = 2.0f * src->nativeRT;
                    const auto t1 = std::chrono::steady_clock::now();
                    auto l = designIR (*src, nullptr, longer);
                    longer.strandCount = 0;
                    const auto t2 = std::chrono::steady_clock::now();
                    designIR (*src, nullptr, longer);
                    const auto t3 = std::chrono::steady_clock::now();
                    std::cout << "    decay x2: build " << String (std::chrono::duration<double> (t2 - t1).count(), 2) << " s with the 8 takes, "
                              << String (std::chrono::duration<double> (t3 - t2).count(), 2) << " s without, " << String (l->length() / sr, 2) << " s long" << std::endl;
                }

                const int onset = onsetOf (*still);
                const int hits = 8, gap = still->length() + (int) (0.5 * sr);
                std::vector<int> at;
                for (int h = 0; h < hits; ++h) at.push_back ((int) (sr + h * gap + 0.37 * (h % 3) * sr + 0.113 * h * sr));
                const int total = at.back() + still->length() + 4 * block;
                std::vector<float> inL ((size_t) total, 0.0f), inR ((size_t) total, 0.0f);
                for (int a : at) inL[(size_t) a] = 1.0f;
                const auto moving = runEngine (ir, sr, block, inL, inR);
                std::cout << "    moving share of 8 impulses:";
                for (auto [from, to] : std::vector<std::pair<double, double>> { { 0.003, 0.04 }, { 0.04, 0.16 }, { 0.16, 0.32 },
                                                                                { 0.32, 0.6 }, { 0.6, 1.2 }, { 1.2, 2.4 } })
                {
                    const int a0 = onset + (int) (from * sr), a1 = std::min (onset + (int) (to * sr), still->length());
                    if (a1 <= a0) break;
                    double v = 0.0, c = 0.0;
                    for (int i = a0; i < a1; ++i)
                        for (const auto* ch : { &moving.l, &moving.r })
                        {
                            double m = 0.0;
                            for (int a : at) m += (*ch)[(size_t) (a + i)];
                            m /= hits;
                            for (int a : at) { const double x = (*ch)[(size_t) (a + i)]; v += (x - m) * (x - m); }
                            c += m * m;
                        }
                    std::cout << "  " << String (1000 * from, 0) << "-" << String (1000 * to, 0) << " ms "
                              << String (100 * (v / (hits - 1)) / (v / (hits - 1) + c), 1) << " %";
                }
                std::cout << std::endl;

                const int secs = 20;
                std::mt19937 rng (11);
                std::normal_distribution<float> gauss;
                std::vector<float> nL ((size_t) (secs * sr)), nR ((size_t) (secs * sr));
                for (size_t i = 0; i < nL.size(); ++i) { nL[i] = 0.1f * gauss (rng); nR[i] = 0.1f * gauss (rng); }
                const auto a = runEngine (still, sr, block, nL, nR);
                const auto b = runEngine (ir, sr, block, nL, nR);
                std::vector<double> perSec;
                double ea = 0.0, eb = 0.0;
                for (int sec = 8; sec < secs; ++sec)
                {
                    double x = 0.0, y = 0.0;
                    for (size_t i = (size_t) (sec * sr); i < (size_t) ((sec + 1) * sr); ++i)
                    {
                        x += (double) a.l[i] * a.l[i] + (double) a.r[i] * a.r[i];
                        y += (double) b.l[i] * b.l[i] + (double) b.r[i] * b.r[i];
                    }
                    ea += x; eb += y;
                    perSec.push_back (10.0 * std::log10 (y / x));
                }
                const auto [lo, hi] = std::minmax_element (perSec.begin(), perSec.end());
                std::cout << "    steady noise vs take 1: " << String (10.0 * std::log10 (eb / ea), 2) << " dB (per second "
                          << String (*lo, 2) << " .. " << String (*hi, 2) << "), CPU " << String (100.0 * a.seconds / secs, 2)
                          << " % static, " << String (100.0 * b.seconds / secs, 2) << " % with Weave" << std::endl;
            }
        }
    }
    return failures == 0 ? 0 : 1;
}

int cmdHandover (const String& id)
{
    using namespace weavecheck;
    const double sr = 48000.0;
    const int block = 512;
    Library lib;
    if (openVapor (lib) == nullptr) return 1;
    const auto* p = lib.find (id);
    if (p == nullptr) { std::cout << "no program " << id << std::endl; return 1; }
    String err;
    auto src = sublime::loadProgram (*p, sr, err);
    if (src == nullptr) { std::cout << err << std::endl; return 1; }
    auto secs = [] (auto t0) { return std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count(); };
    for (bool weave : { false, true })
    {
        DesignParams d;
        d.decay = 2.0f * src->nativeRT;
        d.strandCount = weave ? WeaveClock::kTails - 1 : 0;
        auto t0 = std::chrono::steady_clock::now();
        std::shared_ptr<const BuiltIR> ir = designIR (*src, nullptr, d);
        const double tDesign = secs (t0);

        TrueStereoConvolver c;
        t0 = std::chrono::steady_clock::now();
        c.load (ir, 256, 8192);
        const double tLoad = secs (t0);

        ConvolutionEngine eng;
        eng.prepare (sr, block);
        std::mt19937 rng (3);
        std::normal_distribution<float> g;
        std::vector<float> l ((size_t) block), r ((size_t) block), ol ((size_t) block), orr ((size_t) block);
        eng.loadIR (ir, {});
        for (int i = 0; i < (int) (9.0 * sr) / block; ++i)
        {
            for (int k = 0; k < block; ++k) { l[(size_t) k] = 0.1f * g (rng); r[(size_t) k] = 0.1f * g (rng); }
            eng.process (l.data(), r.data(), ol.data(), orr.data(), block, true);
        }
        d.decay = 1.5f * src->nativeRT;
        auto ir2 = designIR (*src, nullptr, d);
        t0 = std::chrono::steady_clock::now();
        eng.loadIR (ir2, {});
        const double tHandover = secs (t0);
        std::cout << id << (weave ? " with Weave" : " static") << ": " << ir->chStrands.size() + ir->lateStrands.size() << " strands, "
                  << String (ir->length() / sr, 2) << " s; design " << String (tDesign, 3) << " s, convolver load " << String (tLoad, 3)
                  << " s, loadIR with 3 s warm-up " << String (tHandover, 3) << " s" << std::endl;
    }
    return 0;
}

int cmdStopped (double rate, int block, const String& layouts)
{
    int failures = 0;
    auto check = [&] (bool ok, const String& m) { if (! ok) ++failures; std::cout << (ok ? "ok   " : "FAIL ") << m << std::endl; };
    for (const bool surround : { false, true })
    {
        if (layouts.isNotEmpty() && layouts != (surround ? "surround" : "stereo")) continue;
        const String where = surround ? "7.1.4: " : "stereo: ";
        sublime::SublimeProcessor proc;
        if (surround)
        {
            auto layout = proc.getBusesLayout();
            layout.inputBuses.getReference (0) = AudioChannelSet::create7point1point4();
            layout.outputBuses.getReference (0) = AudioChannelSet::create7point1point4();
            if (! proc.setBusesLayout (layout)) { check (false, where + "layout refused"); continue; }
            proc.setRateAndBufferSizeDetails (rate, block);
        }
        else
            proc.setPlayConfigDetails (2, 2, rate, block);
        proc.prepareToPlay (rate, block);
        settle (proc, block, rate);
        const auto& programs = proc.library().getPrograms();
        check (programs.size() > 8, where + "programs found");
        if (programs.size() <= 8) return failures;
        AudioBuffer<float> buf (std::max (proc.getTotalNumInputChannels(), proc.getTotalNumOutputChannels()), block);
        MidiBuffer midi;
        const int step = (int) programs.size() / 8;
        auto wait = [&] (const String& name) {
            const auto start = Time::getMillisecondCounter();
            while (Time::getMillisecondCounter() - start < 8000)
            {
                MessageManager::getInstance()->runDispatchLoopUntil (5);
                if (proc.getStatus().presetName == name) return (int) (Time::getMillisecondCounter() - start);
            }
            return -1;
        };
        for (int round = 0; round < 3; ++round)
        {
            auto pick = [&] (int k) -> const auto& { return programs[(size_t) (((round * 3 + k) % 8) * step)]; };
            proc.selectPreset (pick (1).id, true);
            wait (pick (1).name);
            proc.waitUntilIdle (20000);
            buf.clear();
            proc.processBlock (buf, midi);
            proc.selectPreset (pick (2).id, true);
            check (wait (pick (2).name) >= 0, where + "first program after the stop: " + pick (2).name);
            Thread::sleep (300);
            for (int k : { 3, 4, 1 })
            {
                proc.selectPreset (pick (k).id, true);
                const int ms = wait (pick (k).name);
                check (ms >= 0, where + "next program while stopped: " + pick (k).name + (ms >= 0 ? " after " + String (ms) + " ms" : " never came"));
            }
            settle (proc, block, rate);
            const auto ir = proc.getCurrentIR();
            check (ir != nullptr && proc.getStatus().presetName == pick (1).name && ! proc.getStatus().loading, where + "loaded once audio runs again: " + pick (1).name);
            sublime::SublimeProcessor fresh;
            fresh.setPlayConfigDetails (2, 2, rate, block);
            fresh.prepareToPlay (rate, block);
            fresh.selectPreset (pick (1).id, true);
            settle (fresh, block, rate);
            check (ir != nullptr && fresh.getCurrentIR() != nullptr && ir->ch == fresh.getCurrentIR()->ch, where + "same response as in a new instance");
        }
    }
    std::cout << failures << " failures" << std::endl;
    return failures;
}

int cmdLive (double rate, int block)
{
    MessageManager::getInstance();
    auto start = std::chrono::steady_clock::now();
    auto now = [&] { return std::chrono::duration<double> (std::chrono::steady_clock::now() - start).count(); };
    sublime::SublimeProcessor proc;
    proc.setPlayConfigDetails (2, 2, rate, block);
    proc.prepareToPlay (rate, block);
    AudioBuffer<float> buf (2, block);
    MidiBuffer midi;
    std::mt19937 rng (5);
    std::normal_distribution<float> g;
    const double blockSec = block / rate;
    int64 blocks = 0, late = 0;
    double busy = 0.0, worstBlock = 0.0, clockStart = now();
    auto tick = [&] {
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < block; ++i) buf.setSample (c, i, 0.05f * g (rng));
        const auto p0 = std::chrono::steady_clock::now();
        proc.processBlock (buf, midi);
        const double took = std::chrono::duration<double> (std::chrono::steady_clock::now() - p0).count();
        busy += took;
        worstBlock = std::max (worstBlock, took);
        if (took > blockSec) ++late;
        ++blocks;
        std::this_thread::sleep_until (start + std::chrono::duration<double> (clockStart + blocks * blockSec));
    };
    auto waitFor = [&] (std::function<bool (const BuiltIR&)> ok, double from) {
        while (now() - from < 30.0)
        {
            tick();
            if (auto ir = proc.getCurrentIR(); ir != nullptr && ok (*ir)) return now() - from;
        }
        return -1.0;
    };
    auto woven = [] (const BuiltIR& ir) { return ! ir.chStrands.empty(); };
    const double tFirst = waitFor ([] (const BuiltIR&) { return true; }, 0.0);
    const double tWoven = waitFor (woven, 0.0);
    std::cout << proc.getStatus().category << " " << proc.getStatus().presetName << ": open to first sound " << String (tFirst, 3)
              << " s, to Weave " << String (tWoven, 3) << " s" << std::endl;
    for (int i = 0; i < (int) (2.0 / blockSec); ++i) tick();
    for (float target : { 4.0f, 6.0f, 3.0f })
    {
        const double t0 = now();
        setParam (proc, ParamID::decay, target);
        auto at = [target] (const BuiltIR& ir) { return std::abs (ir.targetRT - target) < 0.01f; };
        const double a = waitFor (at, t0);
        const double b = waitFor ([&] (const BuiltIR& ir) { return at (ir) && woven (ir); }, t0);
        std::cout << "decay -> " << target << " s: heard after " << String (a, 3) << " s, with Weave after " << String (b, 3) << " s" << std::endl;
        for (int i = 0; i < (int) (2.0 / blockSec); ++i) tick();
    }
    {
        float v = 2.0f;
        double worstLag = 0.0;
        for (int k = 0; k < 30; ++k)
        {
            v += 0.1f;
            setParam (proc, ParamID::decay, v);
            const double t0 = now();
            for (int i = 0; i < (int) (0.033 / blockSec) + 1; ++i) tick();
            ignoreUnused (t0);
        }
        const double dragEnd = now();
        auto at = [v] (const BuiltIR& ir) { return std::abs (ir.targetRT - v) < 0.01f; };
        const double a = waitFor (at, dragEnd);
        const double b = waitFor ([&] (const BuiltIR& ir) { return at (ir) && woven (ir); }, dragEnd);
        ignoreUnused (worstLag);
        std::cout << "1 s drag to " << v << " s: final value heard " << String (a, 3) << " s after the drag ended, with Weave "
                  << String (b, 3) << " s" << std::endl;
    }
    std::cout << "audio thread: " << String (100.0 * busy / (blocks * blockSec), 1) << " % of real time on average, worst block "
              << String (1000.0 * worstBlock, 2) << " ms (budget " << String (1000.0 * blockSec, 2) << " ms), " << late << " of "
              << blocks << " blocks over budget" << std::endl;
    return 0;
}

// Large Blocks / Low CPU against the normal mode: the sound (impulse and noise, shifted by the reported latency) and
// the audio thread's load, average and worst block, per convolution block size.
int cmdBlocks (double rate, int block, double seconds)
{
    MessageManager::getInstance();
    struct Variant { String name; int large; bool lowCpu; };
    std::vector<Variant> variants { { "normal", 0, false } };
    for (int b : { 512, 1024, 2048, 4096, 8192 }) variants.push_back ({ "large " + String (b), b, false });
    variants.push_back ({ "low cpu 4096", 0, true });

    auto noise = [&] (int total) {
        std::vector<float> x ((size_t) total * 2);
        std::mt19937 rng (11);
        std::normal_distribution<float> g;
        for (auto& v : x) v = 0.05f * g (rng);
        return x;
    };
    const int total = (int) (seconds * rate) / block * block;
    const auto in = noise (total);
    Rendered refImpulse, refNoise;
    double refAvg = 0.0;
    for (const auto& v : variants)
    {
        sublime::SublimeProcessor proc;
        proc.setPlayConfigDetails (2, 2, rate, block);
        proc.setLargeBlock (v.large);
        proc.setLowCpu (v.lowCpu);
        MessageManager::getInstance()->runDispatchLoopUntil (50);
        proc.prepareToPlay (rate, block);
        setParam (proc, ParamID::mix, 100.0f);
        settle (proc, block, rate);
        const int lat = proc.getLatencySamples();
        // impulse: deterministic part of the comparison
        auto imp = renderImpulse (proc, block, rate, 4.0 + 8192.0 / rate, 0);  // same length for all: the noise starts at the same Weave phase
        imp.l.erase (imp.l.begin(), imp.l.begin() + lat);
        imp.r.erase (imp.r.begin(), imp.r.begin() + lat);
        settle (proc, block, rate);
        // noise: load and a second null test
        AudioBuffer<float> buf (2, block);
        MidiBuffer midi;
        Rendered out;
        out.l.resize ((size_t) total);
        out.r.resize ((size_t) total);
        std::vector<double> took;
        for (int pos = 0; pos < total; pos += block)
        {
            for (int i = 0; i < block; ++i)
            {
                buf.setSample (0, i, in[(size_t) (pos + i) * 2]);
                buf.setSample (1, i, in[(size_t) (pos + i) * 2 + 1]);
            }
            const auto t0 = std::chrono::steady_clock::now();
            proc.processBlock (buf, midi);
            took.push_back (std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count());
            std::copy (buf.getReadPointer (0), buf.getReadPointer (0) + block, out.l.begin() + pos);
            std::copy (buf.getReadPointer (1), buf.getReadPointer (1) + block, out.r.begin() + pos);
        }
        out.l.erase (out.l.begin(), out.l.begin() + lat);
        out.r.erase (out.r.begin(), out.r.begin() + lat);
        const double blockSec = block / rate;
        double sum = 0.0;
        for (double t : took) sum += t;
        auto sorted = took;
        std::sort (sorted.begin(), sorted.end());
        const double avg = 100.0 * sum / (took.size() * blockSec);
        const double p99 = 100.0 * sorted[(size_t) (0.99 * (sorted.size() - 1))] / blockSec;
        const double worst = 100.0 * sorted.back() / blockSec;
        int over = 0;
        for (double t : took) over += t > blockSec ? 1 : 0;
        String nullText = "reference";
        if (v.large == 0 && ! v.lowCpu) { refImpulse = imp; refNoise = out; refAvg = avg; }
        else
        {
            const auto cut = [] (std::vector<float> a, size_t n) { a.resize (std::min (a.size(), n)); return a; };
            const size_t ni = std::min (imp.l.size(), refImpulse.l.size()), nn = std::min (out.l.size(), refNoise.l.size());
            const double ri = std::max (residualDb (cut (imp.l, ni), cut (refImpulse.l, ni)), residualDb (cut (imp.r, ni), cut (refImpulse.r, ni)));
            const double rn = std::max (residualDb (cut (out.l, nn), cut (refNoise.l, nn)), residualDb (cut (out.r, nn), cut (refNoise.r, nn)));
            nullText = "null impulse " + String (ri, 1) + " dB, noise " + String (rn, 1) + " dB";
        }
        std::cout << v.name.paddedRight (' ', 14) << "latency " << String (lat).paddedLeft (' ', 5) << "  CPU avg "
                  << String (avg, 2) << " % (" << (refAvg > 0.0 ? String (100.0 * avg / refAvg, 0) : String ("100")) << " % of normal), p99 "
                  << String (p99, 1) << " %, worst " << String (worst, 1) << " %, " << over << " blocks over budget  " << nullText << std::endl;
    }
    return 0;
}

int cmdEq()
{
    using namespace sublime;
    const char* const names[] = { "lo cut", "hi cut", "bell", "low shelf", "high shelf" };
    struct Case { int type; double hz, q, db; };
    const Case cases[] = { { kFiltHighpass, 80, 0.5, 0 }, { kFiltLowShelf, 200, 0.7071, 9 }, { kFiltLowShelf, 200, 0.7071, -12 }, { kFiltPeak, 1000, 1, 12 },
                           { kFiltPeak, 10000, 1, 9 }, { kFiltPeak, 16000, 2, 9 }, { kFiltPeak, 12000, 0.7, -12 }, { kFiltHighShelf, 8000, 0.7071, 9 },
                           { kFiltHighShelf, 8000, 0.7071, -12 }, { kFiltLowpass, 6000, 0.7071, 0 }, { kFiltLowpass, 16000, 0.7071, 0 } };
    int failures = 0;
    auto db = [] (double power) { return 10.0 * std::log10 (std::max (1e-30, power)); };
    std::cout << "largest error against the analogue curve, 20 Hz to 20 kHz at 48 kHz, where the curve is above -30 dB" << std::endl;
    for (const auto& e : cases)
    {
        double ours[5], cookbook[5], errOurs = 0, errCookbook = 0;
        matchedDesign (e.type, e.hz, e.q, e.db, 48000, ours);
        rbjDesign (e.type, e.hz, e.q, e.db, 48000, cookbook);
        for (double f = 20; f < 20000; f *= 1.01)
        {
            const double ref = db (analogPower (e.type, e.hz, e.q, e.db, f));
            if (ref < -30) continue;
            errOurs = std::max (errOurs, std::abs (db (filterPower (ours, f, 48000)) - ref));
            errCookbook = std::max (errCookbook, std::abs (db (filterPower (cookbook, f, 48000)) - ref));
        }
        std::cout << names[e.type] << " " << e.hz << " Hz " << e.db << " dB: " << String (errOurs, 2) << " dB, cookbook " << String (errCookbook, 2) << " dB" << std::endl;
        if (errOurs > 1.2 || errOurs > errCookbook + 0.1) { ++failures; std::cout << "FAIL curve" << std::endl; }
    }
    double worst = 0;
    for (double rate : { 44100.0, 48000.0, 96000.0 })
        for (int type = 0; type < 5; ++type)
            for (double hz = 20; hz <= 20000; hz *= 1.12)
                for (double q : { 0.1, 0.5, 0.7071, 1.0, 2.0, 4.0 })
                    for (double gain : { -18.0, -6.0, 6.0, 18.0 })
                    {
                        const bool cut = type == kFiltHighpass || type == kFiltLowpass;
                        if (cut && (q < 0.5 || q > 0.8 || gain > -18.0)) continue;
                        double ours[5], cookbook[5], errOurs = 0, errCookbook = 0;
                        matchedDesign (type, hz, q, gain, rate, ours);
                        rbjDesign (type, hz, q, gain, rate, cookbook);
                        for (double f = 20; f < 20000; f *= 1.03)
                        {
                            const double ref = db (analogPower (type, hz, q, gain, f));
                            if (ref < -30) continue;
                            errOurs = std::max (errOurs, std::abs (db (filterPower (ours, f, rate)) - ref));
                            errCookbook = std::max (errCookbook, std::abs (db (filterPower (cookbook, f, rate)) - ref));
                        }
                        worst = std::max (worst, errOurs);
                        if (errOurs > errCookbook + 1.6)
                        {
                            ++failures;
                            std::cout << "FAIL curve " << names[type] << " " << hz << " Hz q " << q << " " << gain << " dB at " << rate << ": " << errOurs << " dB, cookbook " << errCookbook << " dB" << std::endl;
                        }
                    }
    std::cout << "largest error of all settings: " << String (worst, 2) << " dB" << std::endl;
    for (double rate : { 44100.0, 48000.0, 88200.0, 96000.0, 192000.0 })
        for (int type = 0; type < 5; ++type)
            for (double hz = 20; hz <= 22000; hz *= 1.07)
                for (double q : { 0.05, 0.3, 0.5, 0.7071, 2.0, 8.0, 20.0 })
                    for (double gain : { -24.0, -3.0, 0.0, 6.0, 24.0 })
                    {
                        double c[5];
                        matchedDesign (type, hz, q, gain, rate, c);
                        if (! std::isfinite (c[0] + c[1] + c[2] + c[3] + c[4]) || std::abs (c[4]) >= 1 || std::abs (c[3]) >= 1 + c[4])
                        {
                            ++failures;
                            std::cout << "FAIL unstable " << names[type] << " " << hz << " Hz q " << q << " " << gain << " dB at " << rate << std::endl;
                        }
                    }
    std::cout << (failures == 0 ? "eq checks passed" : "eq checks failed") << std::endl;
    return failures == 0 ? 0 : 1;
}

int cmdMenu (const File& outDir, double rate, int block)
{
    sublime::SublimeProcessor proc;
    proc.setPlayConfigDetails (2, 2, rate, block);
    proc.prepareToPlay (rate, block);
    settle (proc, block, rate);
    std::unique_ptr<AudioProcessorEditor> ed (proc.createEditor());
    auto* gui = dynamic_cast<sublime::SublimeEditor*> (ed.get());
    if (gui == nullptr) return 1;
    outDir.deleteRecursively();
    outDir.createDirectory();
    ed->addToDesktop (0);
    ed->setTopLeftPosition (20, 20);
    ed->setVisible (true);
    auto wait = [] (int ms) { MessageManager::getInstance()->runDispatchLoopUntil (ms); };
    wait (400);
    auto& desk = Desktop::getInstance();
    auto shots = [&] (const String& name) {
        for (int i = 0; i < desk.getNumComponents(); ++i)
        {
            auto* c = desk.getComponent (i);
            std::cout << name << " window " << i << ": " << c->getWidth() << " x " << c->getHeight() << std::endl;
            FileOutputStream os (outDir.getChildFile (name + "-" + String (i) + ".png"));
            PNGImageFormat().writeImageToStream (c->createComponentSnapshot (c->getLocalBounds()), os);
        }
    };
    gui->getGui().openOptionsMenu();
    wait (400);
    shots ("menu");
    for (int sub = 0; sub < 5; ++sub)
    {
        auto press = [&] (int key) { if (auto* m = Component::getCurrentlyModalComponent()) m->keyPressed (KeyPress (key)); wait (250); };
        if (sub > 0) press (KeyPress::leftKey);
        press (KeyPress::downKey);
        if (sub == 0) press (KeyPress::downKey);
        press (KeyPress::rightKey);
        shots ("sub" + String (sub));
    }
    PopupMenu::dismissAllActiveMenus();
    wait (100);
    return 0;
}

// ---- Vapor

namespace vaporcheck
{
double wetDb (const concert7::SourceIR& s)
{
    double e = 0.0;
    for (const auto& c : s.ch) for (float v : c) e += (double) v * v;
    return 10.0 * std::log10 (std::max (e * s.sampleRate / 48000.0, 1e-30));
}

double memoryMb()
{
    StringArray lines;
    File ("/proc/self/status").readLines (lines);
    for (const auto& l : lines) if (l.startsWith ("VmRSS")) return l.fromFirstOccurrenceOf (":", false, false).trim().getDoubleValue() / 1024.0;
    return 0.0;
}

int levels (const File& tableFile, bool record, int step, int from)
{
    int failures = 0;
    auto fail = [&] (const String& m) { ++failures; std::cout << "FAIL " << m << std::endl; };
    String error;
    Library lib;
    if (openVapor (lib) == nullptr) return 1;
    const auto& programs = lib.getPrograms();
    int covered = 0;
    for (const auto& p : programs) covered += p.factory.reverbTime > 0.0f ? 1 : 0;
    std::cout << programs.size() << " programs, " << covered << " with factory settings" << std::endl;
    if (programs.size() != 221 || covered != 221) fail ("the factory settings do not cover all 221 programs");

    const int rates[] = { 44100, 48000, 96000 };
    std::map<String, std::array<double, 3>> expected;
    if (! record)
    {
        StringArray lines;
        tableFile.readLines (lines);
        for (const auto& line : lines)
        {
            const auto cells = StringArray::fromTokens (line, "\t", {});
            if (cells.size() == 4) expected[cells[0]] = { cells[1].getDoubleValue(), cells[2].getDoubleValue(), cells[3].getDoubleValue() };
        }
        if (expected.size() != programs.size()) fail (tableFile.getFullPathName() + " holds " + String ((int) expected.size()) + " programs");
    }
    String recorded;
    double worst = 0.0;
    String worstName;
    int n = 0;
    for (size_t i = (size_t) from; i < programs.size(); i += (size_t) step)
    {
        const auto& p = programs[i];
        const auto known = expected.find (p.key);
        if (! record && known == expected.end()) { fail ("no level recorded for " + p.key); continue; }
        recorded << p.key;
        for (size_t r = 0; r < std::size (rates); ++r)
        {
            const auto ir = sublime::loadProgram (p, rates[r], error, false, &p.factory);
            if (ir == nullptr) { fail (p.id + " " + error); continue; }
            const double level = wetDb (*ir);
            recorded << "\t" << String (level, 3);
            if (record) continue;
            const double d = level - known->second[r];
            if (std::abs (d) > std::abs (worst)) { worst = d; worstName = p.key + " at " + String (rates[r]) + " Hz"; }
            if (std::abs (d) > 0.1) fail (p.key + " at " + String (rates[r]) + " Hz differs by " + String (d, 2) + " dB");
        }
        recorded << "\n";
        ++n;
    }
    if (record)
    {
        if (failures == 0 && ! tableFile.replaceWithText (recorded, false, false, "\n")) fail ("cannot write " + tableFile.getFullPathName());
        std::cout << "recorded " << n << " programs in " << tableFile.getFullPathName() << std::endl;
    }
    else std::cout << n << " programs at 3 rates: worst difference " << String (worst, 3) << " dB (" << worstName << ")" << std::endl;
    return failures;
}

int play (double rate, int block)
{
    int failures = 0;
    auto fail = [&] (const String& m) { ++failures; std::cout << "FAIL " << m << std::endl; };
    auto ms = [] { return Time::getMillisecondCounterHiRes(); };
    const double t0 = ms();
    sublime::SublimeProcessor proc;
    const double tOpen = ms() - t0;
    if (! proc.getShared().hasPrograms()) { fail (proc.getShared().getVaporError()); return failures; }
    AudioBuffer<float> buf (2, block);
    MidiBuffer midi;
    proc.setPlayConfigDetails (2, 2, rate, block);
    proc.prepareToPlay (rate, block);
    const double tPrepare = ms() - t0;
    auto waitFor = [&] (std::function<bool()> ok) {
        const double from = ms();
        while (ms() - from < 60000.0)
        {
            buf.clear();
            proc.processBlock (buf, midi);
            if (ok()) return ms() - from;
            Thread::sleep (2);
        }
        return -1.0;
    };
    auto ir = [&] { return proc.getCurrentIR(); };
    auto woven = [&] { return ir() != nullptr && ! ir()->chStrands.empty(); };
    const double first = waitFor ([&] { return ir() != nullptr; }), all = waitFor (woven);
    std::cout << String (rate, 0) << " Hz " << proc.getPresetId() << ": open " << String (tOpen, 0) << " ms, prepared " << String (tPrepare, 0)
              << " ms, sounds after " << String (first, 0) << " ms, all takes " << String (all, 0) << " ms later" << std::endl;
    if (first < 0 || all < 0) fail ("the program did not arrive");
    proc.waitUntilIdle (20000);

    proc.selectPreset ("LS/Halls1/01 Large Hall", true);
    const double heard = waitFor ([&] { return proc.getStatus().presetName == "Large Hall"; });
    const auto before = ir();
    setParam (proc, ParamID::decay, 4.0f);
    const double knob = waitFor ([&] { return ir() != before && ! proc.getStatus().loading; });
    std::cout << "new program " << String (heard, 0) << " ms; Decay turned while the takes are generated: heard after " << String (knob, 0) << " ms" << std::endl;
    if (knob < 0 || knob > 2500) fail ("a control waits for the takes");
    if (waitFor (woven) < 0) fail ("the takes did not arrive after the control moved");
    proc.waitUntilIdle (20000);

    const double memory = memoryMb();
    double peak = 0.0;
    const int programs = proc.getNumPrograms();
    for (int round = 0; round < 60; ++round)
    {
        proc.setCurrentProgram ((round * 37) % programs);
        waitFor ([&, until = ms() + (round % 3 == 0 ? 400.0 : 60.0)] { return ms() > until; });
        peak = std::max (peak, memoryMb());
    }
    const String last = proc.library().getPrograms()[(size_t) proc.getCurrentProgram()].name;
    const double after = waitFor ([&] { return proc.getStatus().presetName == last; });
    if (after < 0 || after > 4000) fail ("browsing left old programs to wait for");
    if (! proc.waitUntilIdle (30000)) fail ("not idle after browsing");
   #if defined (__GLIBC__)
    malloc_trim (0);
   #endif
    std::cout << "browsed 60 programs: the last one heard after " << String (after, 0) << " ms; memory " << String (memory, 0) << " MB before, "
              << String (peak, 0) << " peak, " << String (memoryMb(), 0) << " after" << std::endl;
    {
        proc.setLowCpu (true);
        proc.prepareToPlay (rate, block);
        proc.waitUntilIdle (30000);
        const int target = (proc.getCurrentProgram() + 1) % programs;
        proc.setCurrentProgram (target);
        const String name = proc.library().getPrograms()[(size_t) target].name;
        const double low = waitFor ([&] { return proc.getStatus().presetName == name && ! proc.getStatus().loading; });
        const double again = [&] { proc.setLowCpu (false); proc.prepareToPlay (rate, block); return waitFor (woven); }();
        std::cout << "Low CPU: " << name << " after " << String (low, 0) << " ms; switched off, all takes after " << String (again, 0) << " ms" << std::endl;
        if (low < 0 || again < 0) fail ("Low CPU");
    }
    return failures;
}

int offline (double rate, int block)
{
    int failures = 0;
    auto fail = [&] (const String& m) { ++failures; std::cout << "FAIL " << m << std::endl; };
    for (bool live : { false, true })
    {
        sublime::SublimeProcessor proc;
        if (! proc.getShared().hasPrograms()) { fail (proc.getShared().getVaporError()); return failures; }
        proc.setPlayConfigDetails (2, 2, rate, block);
        if (! live) proc.setNonRealtime (true);
        proc.prepareToPlay (rate, block);
        AudioBuffer<float> buf (2, block);
        MidiBuffer midi;
        if (live)
        {
            for (int i = 0; i < 400 && proc.getCurrentIR() == nullptr; ++i) { buf.clear(); proc.processBlock (buf, midi); Thread::sleep (10); }
            proc.setNonRealtime (true);
        }
        const double from = Time::getMillisecondCounterHiRes();
        int wovenAt = -1;
        for (int b = 0; b < (int) (0.5 * rate) / block && wovenAt < 0; ++b)
        {
            buf.clear();
            proc.processBlock (buf, midi);
            if (const auto ir = proc.getCurrentIR(); ir != nullptr && ! ir->chStrands.empty()) wovenAt = b;
        }
        std::cout << "bounce " << (live ? "started during generation" : "from a cold start") << ": all takes in block " << wovenAt << " after "
                  << String (Time::getMillisecondCounterHiRes() - from, 0) << " ms" << std::endl;
        if (wovenAt < 0 || wovenAt * block > 0.2 * rate) fail ("the bounce did not wait for the takes");
    }
    return failures;
}

int sessions (double rate, int block)
{
    int failures = 0;
    auto fail = [&] (const String& m) { ++failures; std::cout << "FAIL " << m << std::endl; };
    const String program = "LS/Plates1/06 Vocal Plate";
    sublime::SublimeProcessor proc;
    if (! proc.getShared().hasPrograms()) { fail (proc.getShared().getVaporError()); return failures; }
    proc.setPlayConfigDetails (2, 2, rate, block);
    proc.prepareToPlay (rate, block);
    proc.setWeaveForChecks (false);
    auto decay = [&] { return proc.getAPVTS().getRawParameterValue (ParamID::decay)->load(); };
    auto check = [&] (const String& when) {
        settle (proc, block, rate);
        MessageManager::getInstance()->runDispatchLoopUntil (100);
        settle (proc, block, rate);
        std::cout << when << ": " << proc.getPresetId() << ", plays " << proc.getStatus().presetName << ", decay " << decay() << std::endl;
        if (proc.getPresetId() != program || proc.getStatus().presetName != "Vocal Plate" || std::abs (decay() - 3.0f) > 1e-3f) fail (when);
    };
    const String xml = "<Sublime7 presetId=\"" + program + "\"><PARAM id=\"decay\" value=\"3.0\"/></Sublime7>";
    MemoryBlock old, saved;
    AudioProcessor::copyXmlToBinary (*parseXML (xml), old);
    proc.setStateInformation (old.getData(), (int) old.getSize());
    check ("a session saved by 1.x");
    proc.getStateInformation (saved);
    proc.selectPreset (kLargeHall, true);
    settle (proc, block, rate);
    proc.setStateInformation (saved.getData(), (int) saved.getSize());
    check ("the same session saved again");
    const auto preset = File::createTempFile (sublime::SublimeProcessor::kPresetExtension);
    preset.replaceWithText (xml);
    proc.selectPreset (kLargeHall, true);
    if (const auto problem = proc.loadPreset (preset); problem.isNotEmpty()) fail (problem);
    preset.deleteFile();
    check ("a preset saved by 1.x");
    return failures;
}

int damaged()
{
    int failures = 0;
    auto fail = [&] (const String& m) { ++failures; std::cout << "FAIL " << m << std::endl; };
    const auto good = sublime::Shared::findVapor ({}, "Vapor7.irdata", "SUBLIME7_VAPOR");
    MemoryBlock data;
    good.loadFileAsData (data);
    const auto bad = File::createTempFile (".irdata");
    Random rng (3);
    int accepted = 0;
    String error;
    for (int i = 0; i < 24; ++i)
    {
        auto copy = data;
        if (i == 0) copy.setSize (0);
        else if (i < 8) copy.setSize ((size_t) rng.nextInt ((int) data.getSize()));
        else static_cast<uint8*> (copy.getData())[i < 10 ? (size_t) (i % 10) : 14 + (size_t) rng.nextInt ((int) data.getSize() - 14)] ^= (uint8) (1 << rng.nextInt (8));
        bad.replaceWithData (copy.getData(), copy.getSize());
        error.clear();
        if (sublime::VaporBank::open (bad, {}, error) != nullptr) { ++accepted; std::cout << "accepted case " << i << std::endl; }
        else if (error.isEmpty()) fail ("no message");
    }
    if (sublime::VaporBank::open (bad.getSiblingFile ("not there.irdata"), {}, error) != nullptr) fail ("a missing file opened");
    bad.deleteFile();
    std::cout << "24 damaged files: " << accepted << " accepted; message: " << error << std::endl;
    if (accepted > 0) fail ("a damaged file was accepted");
    return failures;
}

int packReading()
{
    int failures = 0;
    auto fail = [&] (const String& m) { ++failures; std::cout << "FAIL " << m << std::endl; };
    const auto data = sublime::Shared::findVapor ({}, "Vapor7.irdata", "SUBLIME7_VAPOR"), file = sublime::Shared::findVapor ({}, "Vapor7.irpack", "SUBLIME7_PACK");
    String error;
    const auto live = sublime::VaporBank::open (data, {}, error), both = sublime::VaporBank::open (data, file, error), alone = sublime::VaporBank::open ({}, file, error);
    if (live == nullptr || both == nullptr || alone == nullptr) { fail ("cannot open: " + error); return failures; }
    if (both->getPack() == nullptr) fail ("the pack does not match its data file");
    Library a, b;
    a.useVapor (live);
    b.useVapor (alone);
    if (a.getPrograms().size() != b.getPrograms().size()) fail ("program count");
    for (const auto& p : b.getPrograms())
        if (const auto* q = a.find (p.id); q == nullptr || p.factory.headDb != q->factory.headDb || p.factory.tailDb != q->factory.tailDb || p.factory.masterDb != q->factory.masterDb)
            fail (p.id + " has other levels in the pack");
    double worst = -400.0;
    for (int i = 0; i < (int) b.getPrograms().size(); i += 44)
    {
        const auto& p = b.getPrograms()[(size_t) i];
        const auto* q = a.find (p.id);
        if (q == nullptr) { fail ("no " + p.id); continue; }
        for (int take : { 1, 6 })
        {
            sublime::Channels h1, t1, h2, t2;
            double r1 = 0, r2 = 0;
            if (! live->render (q->vaporIndex, take, 48000, nullptr, {}, h1, t1, r1, error) || ! alone->render (p.vaporIndex, take, 48000, nullptr, {}, h2, t2, r2, error)) { fail (error); continue; }
            for (int c = 0; c < 4; ++c)
                for (const double d : { residualDb (h2[(size_t) c], h1[(size_t) c]), residualDb (t2[(size_t) c], t1[(size_t) c]) }) worst = std::max (worst, d);
            if (h1[0].size() != h2[0].size() || t1[0].size() != t2[0].size() || r1 != r2) fail (p.id + " has another length");
        }
    }
    std::cout << "pack against live at 48 kHz: worst difference " << String (worst, 1) << " dB" << std::endl;
    if (worst > -100.0) fail ("the pack differs from live generation");
    auto t = std::chrono::steady_clock::now();
    const auto quick = sublime::loadProgram (b.getPrograms()[15], 48000, error, false);
    const double one = seconds (t);
    t = std::chrono::steady_clock::now();
    const auto full = sublime::loadProgram (b.getPrograms()[60], 48000, error, true);
    std::cout << "loaded from the pack: first take " << String (one, 2) << " s, all takes " << String (seconds (t), 2) << " s" << std::endl;
    if (quick == nullptr || full == nullptr || full->lateTakes.size() != 7) fail ("loading from the pack " + error);
    return failures;
}

int packBuilding (const File& folder)
{
    int failures = 0;
    auto fail = [&] (const String& m) { ++failures; std::cout << "FAIL " << m << std::endl; };
    using Phase = sublime::PackBuilder::Phase;
    String error;
    const auto bank = sublime::VaporBank::open (sublime::Shared::findVapor ({}, "Vapor7.irdata", "SUBLIME7_VAPOR"), {}, error);
    const auto reference = sublime::VaporPack::open (sublime::Shared::findVapor ({}, "Vapor7.irpack", "SUBLIME7_PACK"), error);
    if (bank == nullptr || reference == nullptr) { fail (error); return failures; }
    const auto names = bank->programNames();
    const int count = 2;
    const auto target = folder.getChildFile ("check.irpack");
    target.deleteFile();
    sublime::PackWriter::unfinished (target).deleteFile();
    sublime::PackBuilder builder;
    auto waitFor = [&] (std::function<bool()> ok) { for (int i = 0; i < 9000 && ! ok(); ++i) Thread::sleep (10); return ok(); };
    builder.start (bank, target, count);
    waitFor ([&] { return builder.getDone() >= 1 || ! builder.isBusy(); });
    builder.stop();
    waitFor ([&] { return ! builder.isBusy(); });
    const auto part = sublime::PackWriter::unfinished (target);
    std::cout << "stopped after " << builder.getDone() << " of " << builder.getTotal() << ", " << part.getSize() << " bytes kept" << std::endl;
    if (builder.getPhase() != Phase::Stopped || ! part.existsAsFile()) fail ("stopping " + builder.getMessage());
    part.appendText ("an interrupted write");
    builder.start (bank, target, count);
    waitFor ([&] { return builder.getTotal() > 0; });
    if (builder.getDone() < 1) fail ("did not resume");
    waitFor ([&] { return ! builder.isBusy(); });
    if (builder.getPhase() != Phase::Done || ! target.existsAsFile() || part.existsAsFile()) fail ("building " + builder.getMessage());
    const auto made = sublime::VaporPack::open (target, error);
    if (made == nullptr) { fail (error); return failures; }
    double worst = -400.0;
    for (int i = 0; i < count; ++i)
        for (int take : { 1, 8 })
        {
            sublime::Channels h1, t1, h2, t2;
            float g1 = 0, g2 = 0;
            if (! made->read (i, take, h1, t1, g1, error) || ! reference->read (reference->programNames().indexOf (names[i]), take, h2, t2, g2, error)) { fail (error); continue; }
            if (std::abs (g1 - g2) > 1e-5f) fail ("gain");
            for (int c = 0; c < 4; ++c) worst = std::max ({ worst, residualDb (h1[(size_t) c], h2[(size_t) c]), residualDb (t1[(size_t) c], t2[(size_t) c]) });
        }
    std::cout << "built " << made->programNames().size() << " programs, " << target.getSize() << " bytes; against the reference pack " << String (worst, 1) << " dB" << std::endl;
    if (worst > -140.0) fail ("the built pack differs from the reference");
    MemoryBlock bytes;
    target.loadFileAsData (bytes);
    static_cast<char*> (bytes.getData())[bytes.getSize() / 2] ^= 16;
    const auto bad = folder.getChildFile ("bad.irpack");
    bad.replaceWithData (bytes.getData(), bytes.getSize());
    const auto problem = sublime::VaporPack::check (bad);
    std::cout << "damaged pack: " << problem << std::endl;
    if (problem.isEmpty()) fail ("a damaged pack passed");
    bad.replaceWithData (bytes.getData(), bytes.getSize() - 100);
    if (sublime::VaporPack::open (bad, error) != nullptr) fail ("a cut pack opened");
    bad.deleteFile();
    target.deleteFile();
    return failures;
}

int renewing (const File& folder)
{
    int failures = 0;
    auto fail = [&] (const String& m) { ++failures; std::cout << "FAIL " << m << std::endl; };
    using Phase = sublime::PackBuilder::Phase;
    String error;
    MemoryBlock bytes;
    sublime::Shared::findVapor ({}, "Vapor7.irdata", "SUBLIME7_VAPOR").loadFileAsData (bytes);
    const auto data = folder.getChildFile ("new.irdata"), rebuilt = sublime::Shared::packTarget();
    const auto old = sublime::VaporPack::open (sublime::Shared::findVapor ({}, "Vapor7.irpack", "VAPOR_REFERENCE_PACK"), error);
    if (old == nullptr || bytes.getSize() < 100) { fail ("needs the data and VAPOR_REFERENCE_PACK " + error); return failures; }
    static_cast<char*> (bytes.getData())[10] ^= 1;
    data.replaceWithData (bytes.getData(), bytes.getSize());
    const auto before = sublime::VaporBank::open (sublime::Shared::findVapor ({}, "Vapor7.irdata", "SUBLIME7_VAPOR"), old->getFile(), error);
    const auto after = sublime::VaporBank::open (data, old->getFile(), error);
    if (before == nullptr || after == nullptr) { fail (error); return failures; }
    if (before->getPack() == nullptr || before->packIsOutdated()) fail ("the matching pack is not used");
    if (after->getPack() != nullptr || ! after->packIsOutdated()) fail ("the old pack is used with the new data");

    const auto target = folder.getChildFile ("renew.irpack");
    const auto part = sublime::PackWriter::unfinished (target);
    target.deleteFile();
    part.deleteFile();
    auto build = [&] (const std::shared_ptr<sublime::VaporBank>& bank) {
        sublime::PackBuilder builder;
        builder.start (bank, target, 1);
        for (int i = 0; i < 9000 && builder.isBusy(); ++i) Thread::sleep (10);
        if (builder.getPhase() != Phase::Done) fail ("building " + builder.getMessage());
        const auto made = sublime::VaporPack::open (target, error);
        return made != nullptr ? made->getHeader().dataSum : 0u;
    };
    const auto first = build (before);
    { sublime::PackWriter halfway; halfway.open (target, before->packHeader (1)); }
    if (! sublime::PackWriter::canCarryOn (target, before->packHeader (1))) fail ("cannot carry on with the same data");
    if (sublime::PackWriter::canCarryOn (target, after->packHeader (1))) fail ("would carry on with other data");
    const auto second = build (after);
    if (first != before->packSum (1) || second != after->packSum (1) || first == second || part.existsAsFile()) fail ("the old pack was not replaced");
    target.deleteFile();

    auto settingsWith = [&] (const File& packFile) {
        PropertiesFile::Options o;
        const auto file = File::getSpecialLocation (File::userHomeDirectory).getChildFile ("Sublime7/Sublime7.settings");
        PropertiesFile p (file, o);
        p.setValue ("vaporFile", data.getFullPathName());
        p.setValue ("packFile", packFile.getFullPathName());
        p.save();
    };
    settingsWith (old->getFile());
    {
        sublime::SublimeProcessor proc;
        std::unique_ptr<sublime::SublimeEditor> ed (dynamic_cast<sublime::SublimeEditor*> (proc.createEditor()));
        ed->getGui().openSetup();
        ed->tick();
        if (! proc.getShared().getVaporBank()->packIsOutdated()) fail ("the session uses the old pack");
        FileOutputStream os (folder.getChildFile ("pack-outdated.png"));
        PNGImageFormat().writeImageToStream (ed->createComponentSnapshot (ed->getLocalBounds()), os);
    }
    if (! old->getFile().copyFileTo (rebuilt)) { fail ("copy"); return failures; }
    {
        MemoryOutputStream head;
        const auto content = after->packHeader (after->programNames().size()).bytes();
        head.write ("IRPACK01HEAD", 12);
        head.writeInt64 ((int64) content.getSize());
        head.writeInt ((int) sublime::crc32 (content.getData(), content.getSize()));
        head.write (content.getData(), content.getSize());
        FileOutputStream os (rebuilt);
        os.setPosition (0);
        os.write (head.getData(), head.getDataSize());
    }
    settingsWith (old->getFile());
    for (int start = 0; start < 2; ++start)
    {
        sublime::Shared shared;
        const auto pack = shared.getVaporBank() != nullptr ? shared.getVaporBank()->getPack() : nullptr;
        if (pack == nullptr || pack->getFile() != rebuilt) fail ("the rebuilt pack is not used after a restart");
        if (shared.getVaporBank()->packIsOutdated()) fail ("the rebuilt pack counts as outdated");
        if (start == 1) std::cout << "after a restart: " << pack->getFile().getFileName() << " in " << rebuilt.getParentDirectory().getFileName() << std::endl;
    }
    rebuilt.deleteFile();
    data.deleteFile();
    return failures;
}
}

int cmdDownload (const File& outDir, double rate, int block, float shotScale)
{
    MessageManager::getInstance();
    int failures = 0;
    auto fail = [&] (const String& m) { ++failures; std::cout << "FAIL " << m << std::endl; };
    using Phase = sublime::PackDownload::Phase;
    const auto address = SystemStats::getEnvironmentVariable ("SUBLIME7_PACK_URL", {});
    const auto target = sublime::Shared::packTarget(), part = sublime::PackDownload::unfinished (target);
    if (! address.startsWith ("http://127.0.0.1") || target.existsAsFile() || part.existsAsFile())
    {
        std::cout << "FAIL run tools/download_check.py" << std::endl;
        return 1;
    }
    sublime::SublimeProcessor proc, second;
    auto& shared = proc.getShared();
    const bool withData = shared.hasPrograms();
    for (auto* p : { &proc, &second })
    {
        p->setPlayConfigDetails (2, 2, rate, block);
        p->prepareToPlay (rate, block);
    }
    std::unique_ptr<sublime::SublimeEditor> ed (dynamic_cast<sublime::SublimeEditor*> (proc.createEditor()));
    auto& gui = ed->getGui();
    auto& download = shared.getDownload();
    outDir.createDirectory();
    double clock = 100.0;
    auto click = [&] (double x, double y) {
        ambience::GuiInput in;
        in.mouseX = x * shotScale; in.mouseY = y * shotScale; in.now = clock;
        gui.update (in);
        in.left = true; clock += 0.05; in.now = clock;
        gui.update (in);
        in.left = false; clock += 0.05; in.now = clock;
        gui.update (in);
        clock += 1.0;
        ed->tick();
    };
    auto shot = [&] (const String& name) {
        ed->tick();
        auto file = outDir.getChildFile (name + ".png");
        file.deleteFile();
        FileOutputStream os (file);
        PNGImageFormat().writeImageToStream (ed->createComponentSnapshot (ed->getLocalBounds(), true, shotScale), os);
    };
    auto waitFor = [&] (const String& what, std::function<bool()> ok) {
        for (int i = 0; i < 3000 && ! ok(); ++i) { MessageManager::getInstance()->runDispatchLoopUntil (20); ed->tick(); }
        if (! ok()) fail ("timed out: " + what);
    };
    ed->tick();
    if (gui.setupShown() == withData) fail ("start screen");
    if (ed->setState (0).older != withData) fail ("the older data file");
    if (withData) gui.openSetup();
    const String name = withData ? "pack" : "start";
    auto press = [&] (int action) {
        double x = 0, y = 0;
        ed->createComponentSnapshot (ed->getLocalBounds(), true, shotScale);
        if (! gui.devFind (action, x, y)) { fail ("no button " + String (action)); return; }
        click (x, y);
    };
    shot (name + "-idle");
    press (ambience::SetupAction::kDownloadPack);
    waitFor ("first bytes", [&] { return part.getSize() > 0 && download.getDone() > 0; });
    MessageManager::getInstance()->runDispatchLoopUntil (2500);
    shot (name + "-downloading");
    press (ambience::SetupAction::kStopDownload);
    waitFor ("stop", [&] { return ! download.isBusy(); });
    const auto kept = part.getSize();
    if (download.getPhase() != Phase::Stopped || kept <= 0 || target.existsAsFile()) fail ("stopping");
    shot (name + "-stopped");
    press (ambience::SetupAction::kDownloadPack);
    waitFor ("the download", [&] { return download.getDone() > kept; });
    waitFor ("the end", [&] { return ! download.isBusy(); });
    std::cout << "stopped at " << kept << " bytes, finished with " << target.getSize() << ": " << download.getMessage() << std::endl;
    if (download.getPhase() != Phase::Done || part.existsAsFile() || ! target.existsAsFile()) fail ("the download did not finish");
    if (! shared.hasPrograms() || shared.getVaporBank()->getPack() == nullptr) { fail ("the pack is not in use"); return failures; }
    for (int i = 0; i < 20; ++i) { MessageManager::getInstance()->runDispatchLoopUntil (50); ed->tick(); }
    if (gui.setupShown() != withData) fail ("the start screen after the download");
    for (auto* p : { &proc, &second })
    {
        p->waitUntilIdle (20000);
        AudioBuffer<float> b (2, block);
        MidiBuffer m;
        float peak = 0.0f;
        for (int i = 0; i < 200; ++i)
        {
            b.clear();
            if (i == 100) b.setSample (0, 0, 1.0f);
            p->processBlock (b, m);
            if (i > 101) peak = std::max (peak, b.getMagnitude (0, block));
        }
        std::cout << "after the download: " << p->getPresetId() << ", " << p->getNumPrograms() << " programs, reverb " << peak << std::endl;
        if (p->getNumPrograms() != 221 || peak < 1e-5f) fail ("an open instance stayed silent");
    }
    gui.openSetup();
    shot (name + "-done");
    std::cout << "download" << (failures == 0 ? " checks passed" : " checks failed") << std::endl;
    return failures == 0 ? 0 : 1;
}

int cmdDownloadFails()
{
    int failures = 0;
    using Phase = sublime::PackDownload::Phase;
    const auto target = sublime::Shared::packTarget();
    sublime::PackDownload download;
    download.start (target, [] (const File&) { return String ("should not get here"); });
    for (int i = 0; i < 1500 && download.isBusy(); ++i) Thread::sleep (20);
    std::cout << download.getMessage() << std::endl;
    if (download.isBusy() || download.getPhase() != Phase::Failed || download.getMessage().isEmpty() || target.existsAsFile()) { ++failures; std::cout << "FAIL a bad download was taken" << std::endl; }
    std::cout << "unfinished file " << (sublime::PackDownload::unfinished (target).existsAsFile() ? "kept" : "gone") << std::endl;
    return failures;
}

int cmdCursor (const String& hostWindow)
{
    MessageManager::getInstance();
    sublime::SublimeProcessor proc;
    std::unique_ptr<AudioProcessorEditor> ed (proc.createEditor());
    ed->setTopLeftPosition (50, 100);
    ed->addToDesktop (0, reinterpret_cast<void*> ((pointer_sized_int) hostWindow.getLargeIntValue()));
    ed->setVisible (true);
    MessageManager::getInstance()->runDispatchLoopUntil (30000);
    return 0;
}

int cmdDownloadTry()
{
    const auto target = sublime::Shared::packTarget();
    sublime::PackDownload download;
    download.start (target, [] (const File&) { return String(); });
    for (int i = 0; i < 1500 && download.isBusy() && download.getDone() < 5000000; ++i) Thread::sleep (20);
    download.stop();
    while (download.isBusy()) Thread::sleep (20);
    const auto part = sublime::PackDownload::unfinished (target);
    char start[9] {};
    FileInputStream (part).read (start, 8);
    std::cout << part.getSize() << " of " << download.getTotal() << " bytes, starts with " << start << " " << download.getMessage() << std::endl;
    const bool ok = part.getSize() >= 5000000 && String (start) == "IRPACK01" && download.getPhase() == sublime::PackDownload::Phase::Stopped;
    part.deleteFile();
    std::cout << "GitHub download" << (ok ? " works" : " FAILED") << std::endl;
    return ok ? 0 : 1;
}

int cmdFinds (const File& pack)
{
    MessageManager::getInstance();
    int failures = 0;
    sublime::SublimeProcessor proc;
    std::unique_ptr<sublime::SublimeEditor> ed (dynamic_cast<sublime::SublimeEditor*> (proc.createEditor()));
    auto wait = [&] (int ticks) { for (int i = 0; i < ticks; ++i) { MessageManager::getInstance()->runDispatchLoopUntil (50); ed->tick(); } };
    const auto downloads = File::getSpecialLocation (File::userHomeDirectory).getChildFile ("Downloads");
    downloads.createDirectory();
    const auto file = downloads.getChildFile ("Vapor7(1).irpack");
    if (proc.getShared().hasPrograms() || file.exists()) { std::cout << "FAIL needs an empty home folder" << std::endl; return 1; }
    file.replaceWithText ("half a file");
    wait (60);
    if (proc.getShared().hasPrograms()) { ++failures; std::cout << "FAIL an unfinished file was taken" << std::endl; }
    file.deleteFile();
    pack.createSymbolicLink (file, true);
    wait (60);
    if (! proc.getShared().hasPrograms() || ed->getGui().setupShown()) { ++failures; std::cout << "FAIL the pack in Downloads was not found" << std::endl; }
    if (! sublime::Shared().hasPrograms()) { ++failures; std::cout << "FAIL the pack was not remembered" << std::endl; }
    if (proc.getShared().getPlayingFile() != file) { ++failures; std::cout << "FAIL the file in use is not the one found" << std::endl; }
    std::cout << "Downloads" << (failures == 0 ? " checks passed" : " checks failed") << std::endl;
    return failures;
}

int cmdVapor (const String& part, double rate, int block, int step, int from, const File& table, bool record)
{
    MessageManager::getInstance();
    const int failures = part == "levels" ? vaporcheck::levels (table, record, step, from) : part == "play" ? vaporcheck::play (rate, block)
                       : part == "offline" ? vaporcheck::offline (rate, block) : part == "sessions" ? vaporcheck::sessions (rate, block)
                       : part == "damaged" ? vaporcheck::damaged() : part == "pack" ? vaporcheck::packReading()
                       : part == "build" ? vaporcheck::packBuilding (File::getCurrentWorkingDirectory())
                       : part == "renew" ? vaporcheck::renewing (File::getCurrentWorkingDirectory()) : -1;
    if (failures < 0) { std::cout << "vapor levels [--record] | play | offline | sessions | damaged | pack | build | renew" << std::endl; return 1; }
    std::cout << "vapor " << part << (failures == 0 ? " checks passed" : " checks failed") << std::endl;
    return failures == 0 ? 0 : 1;
}

int cmdCaptures (double rate, int block, bool levels)
{
    int failures = 0;
    auto check = [&] (bool ok, const String& m) { if (! ok) ++failures; std::cout << (ok ? "ok   " : "FAIL ") << m << std::endl; };
    auto make = [&] { auto p = std::make_unique<sublime::SublimeProcessor>(); p->setPlayConfigDetails (2, 2, rate, block); p->prepareToPlay (rate, block); settle (*p, block, rate); return p; };
    auto values = [] (sublime::SublimeProcessor& p) { std::vector<float> v; for (auto* q : p.getParameters()) v.push_back (q->getValue()); return v; };
    auto response = [] (sublime::SublimeProcessor& p) { const auto ir = p.getCurrentIR(); return ir != nullptr ? ir->ch : decltype (ir->ch) {}; };
    auto rest = [&] (sublime::SublimeProcessor& p) { MessageManager::getInstance()->runDispatchLoopUntil (120); settle (p, block, rate); };
    auto a = make(), b = make();
    auto& shared = a->getShared();
    using sublime::Source;
    auto play = [&] (bool captures) { shared.setSource (captures ? Source::Captures : Source::Vapor7); return (shared.getSource() == Source::Captures) == captures; };
    auto onCaptures = [&] { return shared.getSource() == Source::Captures; };
    if (SystemStats::getEnvironmentVariable ("SUBLIME7_LS", {}).equalsIgnoreCase ("off"))
    {
        rest (*a);
        const auto was = response (*a);
        rest (*a);
        check (response (*a) == was, "settled");
        check (! shared.has (Source::Captures), "the choice is hidden");
        check (! play (true) && ! onCaptures(), "without the captures it stays on Vapor7");
        rest (*a);
        check (response (*a) == was, "and plays on");
        return failures;
    }
    check (! onCaptures(), "Vapor7 is the default");
    if (levels)
    {
        std::vector<double> own, theirs;
        int others = 0;
        for (const auto& p : shared.getLibrary().getPrograms())
        {
            const auto& row = sublime::factoryTable().at (p.key);
            if (row.headDb != p.factory.headDb || row.tailDb != p.factory.tailDb || row.masterDb != p.factory.masterDb) ++others;
        }
        check (others == 0, "the level table is the one in Vapor7");
        for (const bool captures : { false, true })
        {
            check (play (captures), captures ? "captures found" : "Vapor7 on");
            const auto& list = shared.getLibrary().getPrograms();
            auto& out = captures ? theirs : own;
            out.assign (list.size(), 0.0);
            std::atomic<size_t> next { 0 };
            std::vector<std::thread> pool;
            for (int w = 0; w < 5; ++w)
                pool.emplace_back ([&] {
                    for (size_t i; (i = next++) < list.size();)
                    {
                        String error;
                        const auto s = sublime::loadProgram (list[i], rate, error, false, shared.levelsFor (list[i]));
                        double e = 0;
                        if (s != nullptr) for (const auto* part : { &s->ch }) for (const auto& c : *part) for (const float v : c) e += (double) v * v;
                        out[i] = e > 0 ? 10 * std::log10 (e) : -999;
                    }
                });
            for (auto& t : pool) t.join();
        }
        double worst = 0, sum = 0;
        for (size_t i = 0; i < own.size(); ++i)
        {
            const double d = own[i] - theirs[i];
            sum += d;
            if (std::abs (d) > 1.5) std::cout << "     " << shared.getLibrary().getPrograms()[i].key << " " << d << " dB" << std::endl;
            worst = std::max (worst, std::abs (d));
        }
        std::cout << own.size() << " programs, Vapor7 against the captures: average " << sum / (double) own.size() << " dB, largest " << worst << " dB" << std::endl;
        check (own.size() == 221 && worst < 3.0, "all programs load from both at the same level");
        play (false);
        return failures;
    }
    const auto id = a->library().getPrograms()[40].id;
    a->selectPreset (id, true);
    rest (*a); rest (*b);
    if (auto* q = a->getAPVTS().getParameter (ParamID::predelay)) q->setValueNotifyingHost (0.3f);
    rest (*a);
    const auto vaporA = response (*a), vaporB = response (*b);
    const auto was = values (*a);
    check (play (true), "captures on");
    rest (*a); rest (*b);
    check (response (*a) != vaporA && response (*b) != vaporB, "both instances switch");
    check (a->getPresetId() == id && values (*a) == was, "program and settings stay");
    check (a->getStatus().message.isEmpty() && ! a->getStatus().loading, "no message left");
    const auto capturesA = response (*a);
    {
        const auto ir = a->getCurrentIR();
        check (ir != nullptr && ir->chStrands.size() == make()->getCurrentIR()->chStrands.size() && ! ir->chStrands.empty(), "Weave has its takes");
    }
    MemoryBlock state;
    a->getStateInformation (state);
    play (false);
    rest (*a); rest (*b);
    check (response (*a) == vaporA && response (*b) == vaporB, "back to Vapor7 bit for bit");
    b->setStateInformation (state.getData(), (int) state.getSize());
    rest (*b);
    check (response (*b) == vaporA, "a session saved with the captures opens with Vapor7");
    for (int i = 0; i < 25; ++i)
    {
        play (i % 2 == 0);
        if (i % 5 == 0) a->selectPreset (a->library().getPrograms()[(size_t) (i * 7)].id, true);
        MessageManager::getInstance()->runDispatchLoopUntil (15 + 37 * (i % 4));
    }
    a->setStateInformation (state.getData(), (int) state.getSize());
    rest (*a);
    check (onCaptures() && response (*a) == capturesA, "25 quick switches end on the right response");
    a.reset(); b.reset();
    a = make();
    check (a->getShared().getSource() == Source::Captures, "the choice is remembered");
    a->getShared().setSource (Source::Vapor7);
    std::cout << failures << " failures" << std::endl;
    return failures;
}

int cmdWindow (const File& outDir, double rate, int block)
{
    int failures = 0;
    auto check = [&] (bool ok, const String& m) { if (! ok) ++failures; std::cout << (ok ? "ok   " : "FAIL ") << m << std::endl; };
    auto make = [&] { auto p = std::make_unique<sublime::SublimeProcessor>(); p->setPlayConfigDetails (2, 2, rate, block); p->prepareToPlay (rate, block); return p; };
    auto open = [] (sublime::SublimeProcessor& p) { return std::unique_ptr<AudioProcessorEditor> (p.createEditor()); };
    auto size = [] (AudioProcessorEditor& e) { return String (e.getWidth()) + " x " + String (e.getHeight()); };
    auto drag = [] (AudioProcessorEditor& e, int dx, int dy) {
        for (int i = 0; i < e.getNumChildComponents(); ++i)
            if (Component* c = dynamic_cast<sublime::Corner*> (e.getChildComponent (i)))
            {
                const auto src = Desktop::getInstance().getMainMouseSource();
                const Point<float> from (8, 8);
                auto at = [&] (Point<float> p) { return MouseEvent (src, p, ModifierKeys::leftButtonModifier, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, c, c, Time::getCurrentTime(), from, Time::getCurrentTime(), 1, true); };
                c->mouseDown (at (from));
                c->mouseDrag (at (from.translated ((float) dx, (float) dy)));
                c->mouseUp (at (from.translated ((float) dx, (float) dy)));
                return true;
            }
        return false;
    };
    outDir.createDirectory();
    auto shot = [&] (AudioProcessorEditor& e, const String& name) {
        const auto file = outDir.getChildFile (name + ".png");
        file.deleteFile();
        FileOutputStream os (file);
        PNGImageFormat().writeImageToStream (e.createComponentSnapshot (e.getLocalBounds(), true, 1.0f), os);
    };
    auto a = make(), b = make();
    auto ed = open (*a);
    const double ratio = ed->getWidth() / (double) ed->getHeight();
    const auto first = size (*ed);
    auto keeps = [&] (double r) { return std::abs (ed->getWidth() / r - ed->getHeight()) <= 1.0 + 0.5 * ed->getWidth() / 1060.0; };
    check (! ed->isResizable(), "the host's border does not resize");
    shot (*ed, "window");
    for (const auto& [dx, dy] : { std::pair { 300, 10 }, std::pair { -200, 60 }, std::pair { 40, 400 }, std::pair { 5000, 5000 }, std::pair { -9000, -9000 } })
    {
        check (drag (*ed, dx, dy), "corner");
        check (keeps (ratio), "dragged by " + String (dx) + ", " + String (dy) + ": " + size (*ed));
    }
    shot (*ed, "smallest");
    drag (*ed, 500, 500);
    const auto chosen = size (*ed);
    check (chosen != first, "chosen size " + chosen);
    ed.reset();
    ed = open (*a);
    check (size (*ed) == chosen, "closed and opened again: " + size (*ed));
    auto other = open (*b);
    check (size (*other) == first, "another instance: " + size (*other));
    if (auto* se = dynamic_cast<sublime::SublimeEditor*> (ed.get()))
    {
        se->getGui().devShow (true, 1);
        se->tick();
        const double tall = ed->getWidth() / (double) ed->getHeight();
        check (tall < ratio, "Advanced Controls open: " + size (*ed));
        drag (*ed, 60, 60);
        check (keeps (tall), "dragged: " + size (*ed));
        const auto open2 = size (*ed);
        ed.reset();
        ed = open (*a);
        check (size (*ed) == open2, "opened again with them: " + size (*ed));
        shot (*ed, "again");
    }
    const auto last = size (*ed);
    MemoryBlock state;
    a->getStateInformation (state);
    auto c = make();
    c->setStateInformation (state.getData(), (int) state.getSize());
    auto restored = open (*c);
    check (size (*restored) == last, "a saved session: " + size (*restored));
    auto d = make();
    auto fresh = open (*d);
    check (size (*fresh) == first, "a new instance: " + size (*fresh));
    std::cout << failures << " failures" << std::endl;
    return failures;
}

int cmdHostWindow (const String& path)
{
    MessageManager::getInstance();
    AudioPluginFormatManager formats;
    addDefaultFormatsToManager (formats);
    OwnedArray<PluginDescription> found;
    for (auto* f : formats.getFormats())
        if (f->fileMightContainThisPluginType (path)) f->findAllTypesForFile (found, path);
    String error;
    if (found.isEmpty()) { std::cout << "FAIL no plugin" << std::endl; return 1; }
    auto load = [&] { return formats.createPluginInstance (*found[0], 48000.0, 512, error); };
    auto one = load(), two = load();
    auto show = [] (AudioPluginInstance& p, const String& what, int ms) {
        std::unique_ptr<AudioProcessorEditor> ed (p.createEditorIfNeeded());
        ed->setTopLeftPosition (-400, 0);
        ed->addToDesktop (0);
        ed->setVisible (true);
        MessageManager::getInstance()->runDispatchLoopUntil (600);
        const int w = ed->getWidth(), h = ed->getHeight();
        std::cout << what << ": " << w << " x " << h << (ed->isResizable() ? " border" : " corner only") << std::endl;
        MessageManager::getInstance()->runDispatchLoopUntil (ms);
        if (ms > 0) std::cout << "after the drag: " << ed->getWidth() << " x " << ed->getHeight() << std::endl;
        const Point<int> size (ed->getWidth(), ed->getHeight());
        p.editorBeingDeleted (ed.get());
        ed.reset();
        MessageManager::getInstance()->runDispatchLoopUntil (100);
        return std::pair { Point<int> (w, h), size };
    };
    const auto first = show (*one, "opened", 4000), again = show (*one, "opened again", 0), other = show (*two, "another instance", 0);
    MemoryBlock state;
    one->getStateInformation (state);
    auto three = load();
    three->setStateInformation (state.getData(), (int) state.getSize());
    const auto session = show (*three, "saved session", 0);
    const double off = first.second.x * first.first.y / (double) first.first.x - first.second.y;
    const bool ok = first.second != first.first && std::abs (off) <= 1.0 && again.first == first.second && other.first == first.first && session.first == first.second;
    std::cout << (ok ? "host window passed" : "FAIL host window") << std::endl;
    return ok ? 0 : 1;
}

int cmdSets (const String& part, const File& outDir, double rate, int block)
{
    using sublime::Source;
    namespace A = ambience::SetupAction;
    int failures = 0;
    auto check = [&] (bool ok, const String& m) { if (! ok) ++failures; std::cout << (ok ? "ok   " : "FAIL ") << m << std::endl; };
    auto wait = [] (int ms) { MessageManager::getInstance()->runDispatchLoopUntil (ms); };
    auto make = [&] { auto p = std::make_unique<sublime::SublimeProcessor>(); p->setPlayConfigDetails (2, 2, rate, block); p->prepareToPlay (rate, block); settle (*p, block, rate); return p; };
    auto rest = [&] (sublime::SublimeProcessor& p) { wait (200); settle (p, block, rate); wait (50); settle (p, block, rate); };
    auto response = [] (sublime::SublimeProcessor& p) { const auto ir = p.getCurrentIR(); return ir != nullptr ? ir->ch : decltype (ir->ch) {}; };
    auto reverb = [&] (sublime::SublimeProcessor& p) {
        AudioBuffer<float> b (2, block);
        MidiBuffer m;
        float after = 0.0f;
        for (int i = 0; i < 400; ++i)
        {
            b.clear();
            if (i == 300) b.setSample (0, 0, 1.0f);
            p.processBlock (b, m);
            if (i > 300) after = std::max (after, b.getMagnitude (0, block));
        }
        return after;
    };
    outDir.createDirectory();
    auto a = make(), b = make();
    rest (*a); rest (*b);
    auto same = [&] {
        const auto x = response (*a), y = response (*b);
        double d = 0, e = 0;
        for (size_t c = 0; c < x.size(); ++c)
            for (size_t k = 0; k < std::max (x[c].size(), y[c].size()); ++k)
            {
                const double u = k < x[c].size() ? x[c][k] : 0.0f, v = k < y[c].size() ? y[c][k] : 0.0f;
                d += (u - v) * (u - v); e += u * u;
            }
        const double db = 10 * std::log10 (d / std::max (e, 1e-30) + 1e-30);
        if (d > 0) std::cout << "     a against b " << db << " dB, lengths " << x[0].size() << " " << y[0].size() << std::endl;
        return e > 0 && db < -100;
    };
    std::cout << "     at the start " << (same() ? "same" : "different") << std::endl;
    auto& shared = a->getShared();
    struct Shown : sublime::SublimeEditor
    {
        using SublimeEditor::SublimeEditor;
        std::vector<ambience::MenuItem> last;
        bool showMenu (const std::vector<ambience::MenuItem>& items, double, double, double, double, std::function<void (int)>) override { last = items; return true; }
    };
    auto ed = std::make_unique<Shown> (*a);
    auto menu = [&] {
        ed->getGui().openOptionsMenu();
        StringArray lines;
        for (const auto& m : ed->last)
            if (String (m.text).startsWith ("Programs: "))
            {
                lines.add (String (m.text).fromFirstOccurrenceOf (": ", false, false));
                for (const auto& c : m.children) lines.add ((c.checked ? "*" : "") + String (c.text));
            }
        return lines.joinIntoString (", ");
    };
    auto menuIs = [&] (const String& expected) { const auto is = menu(); check (is == expected, "gear menu: " + is); };
    b->setMetersShown (true);
    rest (*a); rest (*b);
    auto& gui = ed->getGui();
    double clock = 100.0;
    auto shot = [&] (const String& name) {
        ed->tick();
        const auto file = outDir.getChildFile (name + ".png");
        file.deleteFile();
        FileOutputStream os (file);
        PNGImageFormat().writeImageToStream (ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f), os);
    };
    auto offered = [&] (int action) { double x, y; shot ("last"); return gui.devFind (action, x, y); };
    auto press = [&] (int action) {
        double x = 0, y = 0;
        if (! offered (action) || ! gui.devFind (action, x, y)) { check (false, "button " + String (action)); return; }
        ambience::GuiInput in;
        in.mouseX = x; in.mouseY = y; in.now = clock;
        gui.update (in);
        in.left = true; in.now = clock += 0.05; gui.update (in);
        in.left = false; in.now = clock += 0.05; gui.update (in);
        clock += 1.0;
        ed->tick();
    };
    auto until = [&] (const String& what, int seconds, std::function<bool()> ok) {
        for (int i = 0; i < seconds * 20 && ! ok(); ++i) { wait (50); ed->tick(); }
        check (ok(), what);
    };

    if (part == "alone")
    {
        check (! shared.has (Source::Vapor7) && shared.has (Source::Captures) && shared.getSource() == Source::Captures, "the captures play without Vapor7");
        check (a->getNumPrograms() == 221 && a->getPresetId() == "LS/Halls1/16 Amsterdam Hall" && ! gui.setupShown(), "all programs, no start screen");
        check (std::abs (a->getAPVTS().getRawParameterValue (ParamID::decay)->load() - 2.3f) < 0.05f, "factory settings");
        check (reverb (*a) > 1e-4f, "reverb");
        gui.openSetup();
        check (offered (A::kDownloadPack) && offered (A::kRemoveCaptures) && ! offered (A::kUseCaptures), "Vapor7 offered, no choice shown");
        shot ("alone");
        menuIs ("LiquidSonics Captures, Get Vapor7 ..., Remove LiquidSonics Captures ...");
        gui.closeSetup();
        shot ("alone-header");
        a->setNonRealtime (true);
        rest (*a);
        check (reverb (*a) > 1e-4f, "offline render");
        return failures;
    }
    if (part == "remove")
    {
        check (shared.has (Source::Vapor7) && shared.has (Source::Captures) && shared.getSource() == Source::Vapor7, "both sets, Vapor7 plays");
        gui.openSetup();
        shot ("both");
        menuIs ("Vapor7, *Vapor7, LiquidSonics Captures, Remove Vapor7 ..., Remove LiquidSonics Captures ...");
        check (offered (A::kUseCaptures) && ! offered (A::kUseVapor), "the choice is offered");
        press (A::kUseCaptures);
        rest (*a); rest (*b);
        check (shared.getSource() == Source::Captures && same(), "PLAY THESE changes both instances");
        const auto fromCaptures = response (*a);
        const auto files = shared.filesOf (Source::Captures), packs = shared.filesOf (Source::Vapor7);
        for (const auto& f : files) std::cout << "     " << f.getFullPathName() << std::endl;
        for (const auto& f : packs) std::cout << "     " << f.getFullPathName() << std::endl;
        const auto home = File::getSpecialLocation (File::userHomeDirectory);
        for (const auto* list : { &files, &packs })
            for (const auto& f : *list) if (! f.isAChildOf (home) || ! home.getFullPathName().contains ("vv-check")) { check (false, "not in the test folder: " + f.getFullPathName()); return failures; }
        check (files.size() == 1 && packs.size() == 2, "the files that would go");
        check (shared.remove (Source::Captures).isEmpty() && ! files[0].exists(), "the captures are in the trash");
        rest (*a); rest (*b);
        ed->tick();
        check (shared.getSource() == Source::Vapor7 && response (*a) != fromCaptures && same() && reverb (*b) > 1e-4f, "Vapor7 plays in both");
        check (offered (A::kGetCaptures) && ! offered (A::kUseVapor), "the captures are offered again");
        shot ("vapor-left");
        menuIs ("Vapor7, Get LiquidSonics Captures ..., Remove Vapor7 ...");
        a->selectPreset ("LS/Plates1/06 Vocal Plate", true);
        rest (*a);
        const auto id = a->getPresetId();
        check (shared.remove (Source::Vapor7).isEmpty() && ! packs[0].exists() && ! packs[1].exists(), "Vapor7 is in the trash");
        wait (400);
        ed->tick();
        reverb (*a); reverb (*b);
        check (! shared.hasPrograms() && gui.setupShown() && reverb (*a) < 1e-5f && reverb (*b) < 1e-5f, "no programs: dry only, the window says so");
        shot ("none-left");
        menuIs ("None, Get Vapor7 ..., Get LiquidSonics Captures ...");
        for (const auto& f : { files[0], packs[0] })
        {
            const auto back = File (SystemStats::getEnvironmentVariable ("XDG_DATA_HOME", {})).getChildFile ("Trash/files").getChildFile (f.getFileName());
            check (back.exists() && back.moveFileTo (f), "back from the trash: " + f.getFileName());
            until ("found again", 6, [&] { return shared.has (f == files[0] ? Source::Captures : Source::Vapor7) || ! shared.hasPrograms() ? shared.hasPrograms() : false; });
            if (f == files[0]) { rest (*a); check (shared.getSource() == Source::Captures && a->getPresetId() == id && reverb (*a) > 1e-4f, "the same program plays again"); gui.openSetup(); }
        }
        check (shared.has (Source::Vapor7) && shared.has (Source::Captures), "both are back");
        std::cout << failures << " failures" << std::endl;
        return failures;
    }
    if (part == "unpack")
    {
        check (! shared.hasPrograms() && gui.setupShown(), "nothing there: start screen");
        until ("the archive in Downloads is found", 6, [&] { return ed->setState (1).archive; });
        shot ("archive");
        press (A::kUnpack);
        until ("unpacking", 20, [&] { return ed->setState (1).canStop && ed->setState (1).part > 0.02; });
        shot ("unpacking");
        press (A::kStopUnpacking);
        until ("stopped", 20, [&] { return ! shared.getInstaller().isBusy(); });
        check (! sublime::Shared::userFolder().getChildFile (".ls-unpacking").exists() && ! shared.hasPrograms(), "stopping leaves nothing behind");
        press (A::kUnpack);
        until ("the captures arrive", 150, [&] { return shared.has (Source::Captures); });
        rest (*a); rest (*b);
        ed->tick();
        check (! gui.setupShown() && a->getNumPrograms() == 221 && reverb (*a) > 1e-4f && reverb (*b) > 1e-4f, "both instances play them");
        gui.openSetup();
        shot ("unpacked");
        check (sublime::Shared().has (Source::Captures), "remembered");
        const auto wrong = File::getSpecialLocation (File::userHomeDirectory).getChildFile ("Downloads/other.zip");
        wrong.replaceWithText ("no archive");
        sublime::CapturesInstaller other;
        other.start (wrong, sublime::Shared::userFolder(), [] (const File&) { return String(); });
        while (other.isBusy()) Thread::sleep (20);
        check (other.getPhase() == sublime::CapturesInstaller::Phase::Failed && other.getMessage().isNotEmpty(), "a wrong archive: " + other.getMessage());
        std::cout << failures << " failures" << std::endl;
        return failures;
    }
    std::cout << "sets alone | remove | unpack" << std::endl;
    return 1;
}



int main (int argc, char* argv[])
{
    ScopedJuceInitialiser_GUI juce;
    StringArray args;
    for (int i = 1; i < argc; ++i) args.add (argv[i]);
    auto opt = [&] (const String& name, const String& def) {
        const int i = args.indexOf (name);
        return i >= 0 && i + 1 < args.size() ? args[i + 1] : def;
    };
    const double rate = opt ("--rate", "48000").getDoubleValue();
    const String cmd = args.isEmpty() ? String ("help") : args[0];

    if (cmd == "start") return cmdStart (args.contains ("--data") ? File::getCurrentWorkingDirectory().getChildFile (opt ("--data", "")) : File(), File::getCurrentWorkingDirectory().getChildFile (opt ("--out", "build/start")), rate, opt ("--block", "512").getIntValue(), opt ("--scale", "1").getFloatValue());
    if (cmd == "vst3") return cmdVst3 (opt ("--path", ""), rate, opt ("--block", "512").getIntValue());
    if (cmd == "surround") return cmdSurround (rate, opt ("--block", "512").getIntValue());
    if (cmd == "sursweep") return cmdSurAll (rate, opt ("--block", "512").getIntValue(), args.contains ("--quick"));
    if (cmd == "menu") return cmdMenu (File::getCurrentWorkingDirectory().getChildFile (opt ("--out", "build/menu")), rate, opt ("--block", "512").getIntValue());
    if (cmd == "weave") return cmdWeave();
    if (cmd == "captures") return cmdCaptures (rate, opt ("--block", "512").getIntValue(), args.contains ("--levels"));
    if (cmd == "window" && args.contains ("--path")) return cmdHostWindow (opt ("--path", ""));
    if (cmd == "window") return cmdWindow (File::getCurrentWorkingDirectory().getChildFile (opt ("--out", "build/window")), rate, opt ("--block", "512").getIntValue());
    if (cmd == "sets") return cmdSets (args.size() > 1 ? args[1] : String(), File::getCurrentWorkingDirectory().getChildFile (opt ("--out", "build/sets")), rate, opt ("--block", "512").getIntValue());
    if (cmd == "stopped") return cmdStopped (rate, opt ("--block", "512").getIntValue(), opt ("--layout", ""));
    if (cmd == "download") return cmdDownload (File::getCurrentWorkingDirectory().getChildFile (opt ("--out", "build/download")), rate, opt ("--block", "512").getIntValue(), opt ("--scale", "1").getFloatValue());
    if (cmd == "download-fails") return cmdDownloadFails();
    if (cmd == "download-try") return cmdDownloadTry();
    if (cmd == "cursor" && args.size() > 1) return cmdCursor (args[1]);
    if (cmd == "finds" && args.size() > 1) return cmdFinds (File (args[1]));
    if (cmd == "vapor") return cmdVapor (args.size() > 1 ? args[1] : String(), rate, opt ("--block", "512").getIntValue(), std::max (1, opt ("--step", "1").getIntValue()), opt ("--from", "0").getIntValue(),
                                           File::getCurrentWorkingDirectory().getChildFile (opt ("--table", "tools/levels.tsv")), args.contains ("--record"));
    if (cmd == "eq") return cmdEq();
    if (cmd == "takes")
    {
        StringArray ids;
        for (int i = 1; i < args.size(); ++i)
            if (args[i].startsWith ("LS/")) ids.add (args[i]);
        if (ids.isEmpty()) ids.addArray ({ "LS/Halls1/16 Amsterdam Hall", "LS/Halls2/01 Large Hall" });
        return cmdTakes (ids);
    }
    if (cmd == "handover") return cmdHandover (opt ("--program", "LS/Halls1/16 Amsterdam Hall"));
    if (cmd == "live") return cmdLive (rate, opt ("--block", "512").getIntValue());
    if (cmd == "golden") return cmdGolden (File::getCurrentWorkingDirectory().getChildFile (opt ("--out", "build/golden.f32")), opt ("--block", "512").getIntValue());
    if (cmd == "plugin") return cmdPlugin (rate, opt ("--block", "512").getIntValue());
    if (cmd == "blocks") return cmdBlocks (rate, opt ("--block", "512").getIntValue(), opt ("--seconds", "20").getDoubleValue());
    if (cmd == "levels") return cmdLevels (File::getCurrentWorkingDirectory().getChildFile (opt ("--out", "build/levels")), rate,
                                           opt ("--block", "512").getIntValue());
    if (cmd == "gui") return cmdGui (File::getCurrentWorkingDirectory().getChildFile (opt ("--out", "build/gui")), rate, opt ("--block", "512").getIntValue(), opt ("--scale", "1").getFloatValue(), opt ("--theme", "violet") == "light", opt ("--colour", "-1").getIntValue());

    std::cout << "sublime7-dev start [--data file] | plugin | gui | surround | sursweep | weave | eq | takes | handover | levels | vapor part | blocks | vst3 --path file  [--block n] [--rate hz]"
              << std::endl;
    return cmd == "help" ? 0 : 1;
}
