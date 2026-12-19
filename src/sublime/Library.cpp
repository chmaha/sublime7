// Sublime7 - true stereo convolution reverb
// Copyright (C) 2026 chmaha, GPL-3.0-or-later

#include "Library.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <algorithm>
#include <atomic>
#include <future>
#include <thread>
#include <map>
#include <cstring>

using namespace juce;

namespace sublime
{
int Library::categoryOrderOf (const String& category)
{
    static const char* const order[] = { "Halls", "Halls 2", "Plates", "Plates 2", "Rooms", "Rooms 2", "Chambers",
                                         "Ambiences", "Spaces", "Spaces 2", "Nonlin" };
    for (int i = 0; i < (int) std::size (order); ++i)
        if (category == order[i]) return i + 1;
    return 99;
}

// LiquidSonics Fusion-IR sources: "<Bank><n>/<NN Name>/head-<k>.flac" and "tail-<k>.flac"

namespace
{
String categoryOfBank (const String& bank)
{
    const auto base = bank.trimCharactersAtEnd ("0123456789");
    const int n = bank.substring (base.length()).getIntValue();
    String category = base == "Ambience" ? String ("Ambiences") : base;
    return n >= 2 ? category + " " + String (n) : category;
}

String nameOfFolder (const String& folder)
{
    return folder.containsChar (' ') && folder.upToFirstOccurrenceOf (" ", false, false).containsOnly ("0123456789")
               ? folder.fromFirstOccurrenceOf (" ", false, false).trim() : folder;
}

int lastTake (const File& folder, const String& prefix)
{
    int k = 0;
    while (folder.getChildFile (prefix + String (k + 1) + ".flac").existsAsFile()) ++k;
    return k;
}
}

std::vector<Captures> Library::scanCaptures (const File& root)
{
    std::vector<Captures> found;
    if (! root.isDirectory()) return found;
    for (const auto& b : RangedDirectoryIterator (root, false, "*", File::findDirectories))
    {
        const auto bank = b.getFile();
        for (const auto& e : RangedDirectoryIterator (bank, false, "*", File::findDirectories))
        {
            const auto dir = e.getFile();
            const int n = std::min (lastTake (dir, "head-"), lastTake (dir, "tail-"));
            if (n == 0) continue;
            Captures c;
            c.folder = dir;
            c.bank = bank.getFileName();
            c.name = nameOfFolder (dir.getFileName());
            for (int k = 1; k <= n; ++k)
            {
                c.heads.push_back (dir.getChildFile ("head-" + String (k) + ".flac"));
                c.tails.push_back (dir.getChildFile ("tail-" + String (k) + ".flac"));
            }
            found.push_back (std::move (c));
        }
    }
    return found;
}

bool Library::looksLikeCaptures (const File& root)
{
    if (! root.isDirectory()) return false;
    for (const auto& b : RangedDirectoryIterator (root, false, "*", File::findDirectories))
        for (const auto& e : RangedDirectoryIterator (b.getFile(), false, "*", File::findDirectories))
            if (e.getFile().getChildFile ("head-1.flac").existsAsFile() && e.getFile().getChildFile ("tail-1.flac").existsAsFile())
                return true;
    return false;
}

void Library::useCaptures (const File& root)
{
    const auto sets = scanCaptures (root);
    if (sets.empty()) return;
    capturesFolder = root;
    programs.clear();
    for (const auto& c : sets)
    {
        Program p;
        p.captures = c;
        add (c.bank, c.folder.getFileName(), std::move (p));
    }
    sort();
}

void Library::useVapor (std::shared_ptr<VaporBank> bank)
{
    programs.clear();
    const auto names = bank->programNames();
    for (int i = 0; i < names.size(); ++i)
    {
        Program p;
        p.vapor = bank;
        p.vaporIndex = i;
        add (names[i].upToFirstOccurrenceOf ("/", false, false), names[i].fromFirstOccurrenceOf ("/", false, false), std::move (p));
    }
    sort();
}

void Library::add (const String& bank, const String& folderName, Program p)
{
    p.key = bank + "/" + folderName;
    p.id = "LS/" + p.key;
    p.sourceId = (p.vapor != nullptr ? "Vapor7/" : "LS/") + p.key;
    p.category = categoryOfBank (bank);
    p.categoryOrder = categoryOrderOf (p.category);
    p.number = folderName.getIntValue();
    p.name = nameOfFolder (folderName);
    programs.push_back (std::move (p));
}

void Library::sort()
{
    std::sort (programs.begin(), programs.end(), [] (const Program& a, const Program& b) {
        if (a.categoryOrder != b.categoryOrder) return a.categoryOrder < b.categoryOrder;
        if (a.category != b.category) return a.category < b.category;
        if (a.number != b.number) return a.number < b.number;
        return a.name.compareNatural (b.name) < 0;
    });
}

const Program* Library::find (const String& id) const
{
    const int i = indexOf (id);
    return i >= 0 ? &programs[(size_t) i] : nullptr;
}

int Library::indexOf (const String& id) const
{
    for (int i = 0; i < (int) programs.size(); ++i)
        if (programs[(size_t) i].id == id) return i;
    return -1;
}

StringArray Library::getCategories() const
{
    StringArray cats;
    for (const auto& p : programs) cats.addIfNotAlreadyThere (p.category);
    return cats;
}

bool readProgramFile (const File& source, std::array<std::vector<float>, 4>& ch, double& sampleRate, String& error)
{
    const auto sourceName = source.getParentDirectory().getFileName() + "/" + source.getFileName();
    std::unique_ptr<AudioFormatReader> reader;
    AudioFormatManager fm;
    fm.registerBasicFormats();
    reader.reset (fm.createReaderFor (source));
    if (reader == nullptr || reader->lengthInSamples <= 0)
    {
        error = "Cannot read " + sourceName;
        return false;
    }
    const auto maxSamples = (int64) (concert7::kMaxIRSeconds * reader->sampleRate);
    AudioBuffer<float> buf ((int) reader->numChannels, (int) std::min (reader->lengthInSamples, maxSamples));
    reader->read (&buf, 0, buf.getNumSamples(), 0, true, true);
    sampleRate = reader->sampleRate;

    auto chan = [&] (int c) {
        const float* p = buf.getReadPointer (std::min (c, buf.getNumChannels() - 1));
        return std::vector<float> (p, p + buf.getNumSamples());
    };

    if (buf.getNumChannels() < 4)
    {
        error = sourceName + " is not a 4 channel true stereo file";
        return false;
    }
    for (int c = 0; c < 4; ++c) ch[(size_t) c] = chan (c);
    return true;
}

namespace
{
size_t captureThreads()
{
    return std::max (1u, std::thread::hardware_concurrency() / 2);
}

std::shared_ptr<concert7::SourceIR> loadCaptures (const Program& program, double hostRate, String& error,
                                                  bool all, const CaptureLevels* levels)
{
    const auto& c = program.captures;
    const size_t takes = all ? c.heads.size() : 1;
    struct Read
    {
        Channels ch;
        double sr = 0.0;
        String error;
        bool ok = false;
    };
    auto read = [] (File f) {
        Read r;
        r.ok = readProgramFile (f, r.ch, r.sr, r.error);
        return r;
    };
    std::vector<Read> h (takes), t (takes);
    {
        std::atomic<size_t> next { 0 };
        std::vector<std::future<void>> pool;
        const size_t workers = std::min<size_t> (2 * takes, captureThreads());
        for (size_t w = 0; w < workers; ++w)
            pool.push_back (std::async (std::launch::async, [&] {
                for (size_t i; (i = next++) < 2 * takes;)
                    (i % 2 == 0 ? h : t)[i / 2] = read ((i % 2 == 0 ? c.heads : c.tails)[i / 2]);
            }));
        for (auto& f : pool) f.get();
    }
    if (! h[0].ok || ! t[0].ok)
    {
        error = h[0].ok ? t[0].error : h[0].error;
        return nullptr;
    }
    const double sr = h[0].sr;
    if (std::abs (t[0].sr - sr) > 0.5)
    {
        error = "Different sample rates in " + program.name;
        return nullptr;
    }
    if (levels != nullptr)
    {
        auto scale = [] (Channels& ch, float g) { for (auto& c : ch) for (auto& v : c) v *= g; };
        const float hg = levels->headGain(), tg = levels->tailGain();
        for (auto& r : h) if (r.ok) scale (r.ch, hg);
        for (auto& r : t) if (r.ok) scale (r.ch, tg);
    }
    // The captures keep their own level of each program (no equal loudness):
    // one gain for all, kCaptureLevelDb.
    auto src = concert7::makeSourceIR (std::move (h[0].ch), std::move (t[0].ch), {}, true, sr, hostRate, program.name,
                                       kCaptureLevelDb, 1.0f, false);
    src->presetId = program.sourceId;
    std::vector<Channels> early, late;
    for (size_t k = 1; k < takes; ++k)
        if (h[k].ok && t[k].ok && std::abs (h[k].sr - sr) < 0.5 && std::abs (t[k].sr - sr) < 0.5)
        {
            early.push_back (std::move (h[k].ch));
            late.push_back (std::move (t[k].ch));
        }
    {
        std::vector<Channels*> all;
        for (auto* group : { &early, &late })
            for (auto& take : *group) all.push_back (&take);
        std::atomic<size_t> next { 0 };
        std::vector<std::future<void>> pool;
        for (size_t w = 0; w < std::min (all.size(), captureThreads()); ++w)
            pool.push_back (std::async (std::launch::async, [&] {
                for (size_t i; (i = next++) < all.size();) concert7::prepareSourceTake (*all[i], *src);
            }));
        for (auto& f : pool) f.get();
    }
    src->earlyTakes = std::move (early);
    src->lateTakes = std::move (late);
    src->takesLoaded = all;
    return src;
}

std::shared_ptr<concert7::SourceIR> loadVapor (const Program& program, double hostRate, String& error, bool all,
                                               const CaptureLevels* levels, const StopCheck& stop)
{
    Channels head, tail;
    double rate = 0.0;
    if (! program.vapor->render (program.vaporIndex, 1, hostRate, levels, stop, head, tail, rate, error))
    {
        if (error.isEmpty()) error = "Could not generate " + program.name;
        return nullptr;
    }
    auto src = concert7::makeSourceIR (std::move (head), std::move (tail), {}, true, rate, hostRate, program.name,
                                       kCaptureLevelDb, 1.0f, false);
    src->presetId = program.sourceId;
    if (! all) return src;
    VaporTakes takes;
    takes.start (program.vapor, program.vaporIndex, src, levels);
    while (! takes.finished())
    {
        if (stop && stop()) return nullptr;
        std::this_thread::sleep_for (std::chrono::milliseconds (2));
    }
    return takes.result();
}
}

String levelKey (const Program& program)
{
    return program.key;
}

std::shared_ptr<concert7::SourceIR> loadProgram (const Program& program, double hostRate, String& error,
                                                 bool allCaptures, const CaptureLevels* levels, const StopCheck& stop)
{
    if (program.vapor != nullptr) return loadVapor (program, hostRate, error, allCaptures, levels, stop);
    return loadCaptures (program, hostRate, error, allCaptures, levels);
}
}
