// Sublime7 - true stereo convolution reverb
// Copyright (C) 2026 chmaha, GPL-3.0-or-later

#include "Captures.h"
#include "FactoryTable.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <atomic>
#include <future>

using namespace juce;

namespace sublime
{
namespace
{
int lastTake (const File& folder, const String& prefix)
{
    int k = 0;
    while (folder.getChildFile (prefix + String (k + 1) + ".flac").existsAsFile()) ++k;
    return k;
}

struct Read
{
    Channels ch;
    double rate = 0.0;
    String error;
};

Read readFile (const File& file)
{
    Read r;
    const auto name = file.getParentDirectory().getFileName() + "/" + file.getFileName();
    FlacAudioFormat flac;
    std::unique_ptr<AudioFormatReader> reader;
    if (auto stream = file.createInputStream()) reader.reset (flac.createReaderFor (stream.release(), true));
    if (reader == nullptr || reader->lengthInSamples <= 0) { r.error = "Cannot read " + name; return r; }
    if (reader->numChannels != 4) { r.error = name + " is not a 4 channel true stereo file"; return r; }
    const auto longest = (int64) (concert7::kMaxIRSeconds * reader->sampleRate);
    AudioBuffer<float> buf (4, (int) std::min (reader->lengthInSamples, longest));
    if (! reader->read (&buf, 0, buf.getNumSamples(), 0, true, true)) { r.error = "Cannot read " + name; return r; }
    r.rate = reader->sampleRate;
    for (int c = 0; c < 4; ++c)
        r.ch[(size_t) c].assign (buf.getReadPointer (c), buf.getReadPointer (c) + buf.getNumSamples());
    return r;
}

template <typename Job>
void inParallel (size_t count, Job job)
{
    std::atomic<size_t> next { 0 };
    std::vector<std::future<void>> pool;
    const size_t workers = std::min<size_t> (count, std::max (1u, std::thread::hardware_concurrency() / 2));
    for (size_t w = 0; w < workers; ++w)
        pool.push_back (std::async (std::launch::async, [&] { for (size_t i; (i = next++) < count;) job (i); }));
    for (auto& f : pool) f.get();
}
}

// The folder

bool looksLikeCaptures (const File& folder)
{
    return folder.isDirectory() && folder.getChildFile ("Halls1").isDirectory() && folder.getChildFile ("Plates1").isDirectory();
}

File capturesIn (const File& folder)
{
    if (looksLikeCaptures (folder)) return folder;
    if (! folder.isDirectory()) return {};
    for (const auto& a : RangedDirectoryIterator (folder, false, "*", File::findDirectories))
    {
        if (looksLikeCaptures (a.getFile())) return a.getFile();
        for (const auto& b : RangedDirectoryIterator (a.getFile(), false, "*", File::findDirectories))
            if (looksLikeCaptures (b.getFile())) return b.getFile();
    }
    return {};
}

Array<File> findCaptures (const Array<File>& places)
{
    Array<File> found;
    for (const auto& place : places)
    {
        if (! place.isDirectory()) continue;
        for (const auto& e : RangedDirectoryIterator (place, false, "*Bricasti*", File::findDirectories))
            if (const auto root = capturesIn (e.getFile()); root != File()) found.addIfNotAlreadyThere (root);
    }
    return found;
}

Array<File> captureContents (const File& root)
{
    StringArray banks;
    for (const auto& entry : factoryTable()) banks.addIfNotAlreadyThere (entry.first.upToFirstOccurrenceOf ("/", false, false));
    Array<File> own;
    bool others = false;
    for (const auto& child : root.findChildFiles (File::findFilesAndDirectories, false))
    {
        const auto name = child.getFileName();
        if (child.isDirectory() && banks.contains (name)) own.add (child);
        else others = others || ! (name.startsWithIgnoreCase ("readme") || name.startsWithChar ('.') || name.equalsIgnoreCase ("desktop.ini"));
    }
    return others ? own : Array<File> { root };
}

std::shared_ptr<const CaptureFiles> captureFilesIn (const File& folder)
{
    const int takes = std::min (lastTake (folder, "head-"), lastTake (folder, "tail-"));
    if (takes == 0) return nullptr;
    auto files = std::make_shared<CaptureFiles>();
    for (int k = 1; k <= takes; ++k)
    {
        files->heads.push_back (folder.getChildFile ("head-" + String (k) + ".flac"));
        files->tails.push_back (folder.getChildFile ("tail-" + String (k) + ".flac"));
    }
    return files;
}

// Loading

std::shared_ptr<concert7::SourceIR> loadCaptures (const Program& program, double hostRate, String& error, bool allTakes,
                                                  const FactorySettings* levels, const StopCheck& stop)
{
    const auto& files = *program.captures;
    const size_t takes = allTakes ? files.heads.size() : 1;
    const float headGain = levels != nullptr ? levels->headGain() : 1.0f, tailGain = levels != nullptr ? levels->tailGain() : 1.0f;
    std::vector<Read> heads (takes), tails (takes);
    inParallel (2 * takes, [&] (size_t i) {
        if (stop && stop()) return;
        const bool head = i % 2 == 0;
        auto& r = (head ? heads : tails)[i / 2];
        r = readFile ((head ? files.heads : files.tails)[i / 2]);
        for (auto& c : r.ch) for (auto& v : c) v *= head ? headGain : tailGain;
    });
    if (stop && stop()) return nullptr;
    const double rate = heads[0].rate;
    for (auto* group : { &heads, &tails })
        for (const auto& r : *group)
        {
            if (r.error.isEmpty() && std::abs (r.rate - rate) < 0.5) continue;
            error = r.error.isNotEmpty() ? r.error : "Different sample rates in " + program.name;
            return nullptr;
        }
    auto src = concert7::makeSourceIR (std::move (heads[0].ch), std::move (tails[0].ch), {}, true, rate, hostRate, program.name,
                                       kProgramLevelDb, 1.0f, false);
    src->presetId = program.sourceId;
    if (! allTakes) return src;
    std::vector<Channels> early (takes - 1), late (takes - 1);
    inParallel (2 * (takes - 1), [&] (size_t i) {
        if (stop && stop()) return;
        auto& take = (i % 2 == 0 ? early : late)[i / 2];
        take = std::move ((i % 2 == 0 ? heads : tails)[i / 2 + 1].ch);
        concert7::prepareSourceTake (take, *src);
    });
    if (stop && stop()) return nullptr;
    src->earlyTakes = std::move (early);
    src->lateTakes = std::move (late);
    src->takesLoaded = true;
    return src;
}
}
