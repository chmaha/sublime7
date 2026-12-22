// Sublime7 - true stereo convolution reverb
// Copyright (C) 2026 chmaha, GPL-3.0-or-later

#include "VaporSource.h"
#include "Library.h"
#include <juce_audio_basics/juce_audio_basics.h>

using namespace juce;

namespace sublime
{
namespace
{
constexpr double kLevelRate = 96000.0, kHighestRate = 48000.0;
constexpr int64 kLargestFile = 256 << 20;
}

// ---- data file and pack

std::shared_ptr<VaporBank> VaporBank::open (const File& data, const File& packFile, String& error)
{
    auto bank = std::make_shared<VaporBank>();
    if (data != File())
    {
        MemoryBlock content;
        if (data.getSize() > kLargestFile || ! data.loadFileAsData (content))
            error = "Cannot read " + data.getFileName() + ".";
        else
        {
            bool ok = false;
            try { ok = bank->generator.loadFile (content.getData(), content.getSize()) && bank->generator.size() > 0; }
            catch (const std::exception&) {}
            if (ok) bank->dataSum = crc32 (content.getData(), content.getSize());
            else error = data.getFileName() + " is damaged or made for another version of Sublime7.";
        }
    }
    if (packFile != File())
    {
        String problem;
        if (const auto found = VaporPack::open (packFile, problem)) bank->outdated = ! bank->usePack (found);
        else if (! bank->canGenerate()) error = problem;
    }
    return bank->canGenerate() || bank->getPack() != nullptr ? bank : nullptr;
}

StringArray VaporBank::programNames() const
{
    if (! canGenerate()) return getPack()->programNames();
    StringArray names;
    for (int i = 0; i < generator.size(); ++i) names.add (String::fromUTF8 (generator.program (i).name.c_str()));
    return names;
}

std::shared_ptr<VaporPack> VaporBank::getPack() const
{
    std::lock_guard<std::mutex> lk (packLock);
    return pack;
}

bool VaporBank::usePack (std::shared_ptr<VaporPack> finished)
{
    if (finished == nullptr || (canGenerate() && finished->getHeader().dataSum != packSum (generator.size()))) return false;
    std::lock_guard<std::mutex> lk (packLock);
    pack = std::move (finished);
    outdated = false;
    return true;
}

PackHeader VaporBank::packHeader (int programs) const
{
    PackHeader header;
    header.programs = programs;
    header.takes = vapor::kTakes;
    header.dataSum = packSum (programs);
    return header;
}

uint32 VaporBank::packSum (int programs) const
{
    auto sum = dataSum;
    for (int i = 0; i < programs; ++i)
    {
        const auto& name = generator.program (i).name;
        sum = crc32 (name.data(), name.size(), sum);
    }
    return sum;
}

double VaporBank::programSeconds (int index) const
{
    const auto& p = generator.program (index);
    return (double) p.head.frames / p.head.fs + (double) p.tail.frames / p.tail.fs;
}

std::array<float, 3> VaporBank::levelsOf (int index) const
{
    if (! canGenerate()) return getPack()->levelsOf (index);
    const auto& p = generator.program (index);
    return { p.earlyDb, p.lateDb, p.masterDb };
}

// ---- one take

int VaporBank::takesAtOnce()
{
    return jlimit (1, 4, (int) std::thread::hardware_concurrency() / 2);
}

bool VaporBank::generate (int index, int take, int rate, int threads, Order order, const StopCheck& stop, vapor::Pair& made)
{
    auto& active = order == Order::Pack ? packing : running;
    auto free = [&] {
        if (order == Order::First) return ! urgentRunning;
        if (urgent > 0 || running + packing >= takesAtOnce()) return false;
        if (order == Order::Others) return true;
        const bool playing = Time::getMillisecondCounter() - playedAt.load() < 2000;
        return waiting == 0 && packing < (playing ? std::max (1, takesAtOnce() / 2) : takesAtOnce());
    };
    auto enter = [&] (int change) {
        if (order == Order::First) urgent += change;
        if (order == Order::Others) waiting += change;
    };
    {
        std::unique_lock<std::mutex> lk (gate);
        enter (1);
        while (! free())
        {
            if (stop && stop())
            {
                enter (-1);
                lk.unlock();
                freed.notify_all();
                return false;
            }
            freed.wait_for (lk, std::chrono::milliseconds (10));
        }
        if (order == Order::First) urgentRunning = true;
        else ++active;
        if (order == Order::Others) --waiting;
    }
    made = generator.render (index, take, rate, threads, -1, stop);
    {
        std::lock_guard<std::mutex> lk (gate);
        if (order == Order::First) { urgentRunning = false; --urgent; }
        else --active;
    }
    freed.notify_all();
    return made.head.frames > 0 && made.tail.frames > 0;
}

bool VaporBank::renderForPack (int index, int take, int rate, const StopCheck& stop, Channels& head, Channels& tail)
{
    vapor::Pair made;
    if (! generate (index, take, rate, 1, Order::Pack, stop, made)) return false;
    head = std::move (made.head.path);
    tail = std::move (made.tail.path);
    return true;
}

bool VaporBank::render (int index, int take, double hostRate, const FactorySettings* levels, const StopCheck& stop,
                        Channels& head, Channels& tail, double& rate, String& error)
{
    float unit = 0.0f;
    if (const auto from = getPack(); from != nullptr && (! canGenerate() || std::min (hostRate, kHighestRate) <= from->getHeader().rate))
    {
        float gainDb = 0.0f;
        const int at = canGenerate() ? from->programNames().indexOf (String::fromUTF8 (generator.program (index).name.c_str())) : index;
        if (at >= 0 && from->read (at, take, head, tail, gainDb, error))
        {
            rate = from->getHeader().rate;
            unit = Decibels::decibelsToGain (gainDb, -200.0f);
        }
        else if (! canGenerate())
            return false;
    }
    if (unit == 0.0f)
    {
        const bool first = take == 1;
        vapor::Pair made;
        if (! generate (index, take, roundToInt (std::min (hostRate, kHighestRate)),
                        first ? jlimit (1, vapor::kPaths, (int) std::thread::hardware_concurrency()) : 1,
                        first ? Order::First : Order::Others, stop, made)) return false;
        head = std::move (made.head.path);
        tail = std::move (made.tail.path);
        rate = std::min (hostRate, kHighestRate);
        unit = (float) (kLevelRate / rate);
    }
    const auto longest = (size_t) (concert7::kMaxIRSeconds * rate);
    auto finish = [&] (Channels& part, float gain) {
        for (auto& c : part)
        {
            c.resize (std::min (c.size(), longest));
            for (auto& v : c) v *= gain;
        }
    };
    finish (head, unit * (levels != nullptr ? levels->headGain() : 1.0f));
    finish (tail, unit * (levels != nullptr ? levels->tailGain() : 1.0f));
    return true;
}

// ---- the other takes, in the background

void VaporTakes::start (std::shared_ptr<VaporBank> bank, int index, std::shared_ptr<const concert7::SourceIR> source, const FactorySettings* levels)
{
    cancel();
    static constexpr int count = vapor::kTakes - 1;
    first = std::move (source);
    early.assign ((size_t) count, {});
    late.assign ((size_t) count, {});
    next = 0;
    remaining = count;
    stopping = false;
    for (int w = 0; w < VaporBank::takesAtOnce(); ++w)
        workers.emplace_back ([this, bank, index, levels] {
            for (int i; (i = next++) < count;)
            {
                double rate = 0.0;
                auto& head = early[(size_t) i];
                auto& tail = late[(size_t) i];
                String error;
                if (bank->render (index, i + 2, first->sampleRate, levels, [this] { return stopping.load(); }, head, tail, rate, error)
                    && std::abs (rate - first->blockFileRate) < 0.5)
                {
                    concert7::prepareSourceTake (head, *first);
                    concert7::prepareSourceTake (tail, *first);
                }
                else if (stopping) return;
                else head[0].clear();
                remaining.fetch_sub (1, std::memory_order_release);
            }
        });
}

void VaporTakes::join()
{
    for (auto& w : workers) w.join();
    workers.clear();
}

void VaporTakes::cancel()
{
    stopping = true;
    join();
    first.reset();
    early.clear();
    late.clear();
}

std::shared_ptr<concert7::SourceIR> VaporTakes::result()
{
    if (! finished()) return nullptr;
    join();
    auto full = std::make_shared<concert7::SourceIR> (*first);
    for (size_t i = 0; i < early.size(); ++i)
        if (! early[i][0].empty())
        {
            full->earlyTakes.push_back (std::move (early[i]));
            full->lateTakes.push_back (std::move (late[i]));
        }
    full->takesLoaded = true;
    cancel();
    return full;
}
}
