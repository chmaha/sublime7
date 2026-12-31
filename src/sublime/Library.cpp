// Sublime7 - true stereo convolution reverb
// Copyright (C) 2026 chmaha, GPL-3.0-or-later

#include "Library.h"
#include "Captures.h"
#include "FactoryTable.h"
#include <algorithm>
#include <chrono>
#include <thread>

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

String Library::useCaptures (const File& root)
{
    programs.clear();
    int missing = 0;
    for (const auto& entry : factoryTable())
    {
        Program p;
        p.captures = captureFilesIn (root.getChildFile (entry.first));
        if (p.captures == nullptr) { ++missing; continue; }
        add (entry.first.upToFirstOccurrenceOf ("/", false, false), entry.first.fromFirstOccurrenceOf ("/", false, false), std::move (p));
    }
    sort();
    if (missing == 0) return {};
    return String (missing) + " of " + String (factoryTable().size()) + " programs are missing in " + root.getFullPathName() + ".";
}

void Library::add (const String& bank, const String& folderName, Program p)
{
    p.key = bank + "/" + folderName;
    p.id = "LS/" + p.key;
    if (const auto it = factoryTable().find (p.key); it != factoryTable().end()) p.factory = it->second;
    if (p.vapor != nullptr)
    {
        const auto [head, tail, master] = p.vapor->levelsOf (p.vaporIndex);
        p.factory.headDb = head;
        p.factory.tailDb = tail;
        p.factory.masterDb = master;
    }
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

String levelKey (const Program& program)
{
    return program.key;
}

std::shared_ptr<concert7::SourceIR> loadProgram (const Program& program, double hostRate, String& error,
                                                 bool allTakes, const FactorySettings* levels, const StopCheck& stop)
{
    if (program.captures != nullptr) return loadCaptures (program, hostRate, error, allTakes, levels, stop);
    Channels head, tail;
    double rate = 0.0;
    if (! program.vapor->render (program.vaporIndex, 1, hostRate, levels, stop, head, tail, rate, error))
    {
        if (error.isEmpty()) error = "Could not generate " + program.name;
        return nullptr;
    }
    auto src = concert7::makeSourceIR (std::move (head), std::move (tail), {}, true, rate, hostRate, program.name,
                                       kProgramLevelDb, 1.0f, false);
    src->presetId = program.sourceId;
    if (! allTakes) return src;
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
