// Sublime7 - true stereo convolution reverb
// Copyright (C) 2026 chmaha, GPL-3.0-or-later

#include "Shared.h"
#include "sublime/BuiltinLevels.h"
#include "gui/AmbienceGui.hpp"

using namespace juce;

namespace sublime
{
namespace
{
const char* const kFolderName = "Sublime7";

PropertiesFile::Options settingsOptions()
{
    PropertiesFile::Options o;
    o.applicationName = "Sublime7";
    o.filenameSuffix = ".settings";
    o.folderName = kFolderName;
    o.osxLibrarySubFolder = "Application Support";
    o.commonToAllUsers = false;
    o.storageFormat = PropertiesFile::storeAsXML;
    return o;
}
}

Array<File> Shared::dataLocations()
{
    Array<File> c;
    const auto binary = File::getSpecialLocation (File::currentExecutableFile);
    for (auto dir = binary.getParentDirectory(); dir.exists() && dir != dir.getParentDirectory(); dir = dir.getParentDirectory())
    {
        if (dir.getFileName() == "Contents")
            c.add (dir.getChildFile ("Resources"));
        if (dir.getFileName().endsWithIgnoreCase (".vst3") || dir.getFileName().endsWithIgnoreCase (".clap")
            || dir.getFileName().endsWithIgnoreCase (".component"))
        {
            c.add (dir.getChildFile ("Contents/Resources"));
            c.add (dir.getParentDirectory());
            break;
        }
        if (dir == binary.getParentDirectory()) c.add (dir);
    }

   #if JUCE_MAC
    const Array<File> roots { File ("~/Library/Application Support"), File ("/Library/Application Support") };
   #elif JUCE_WINDOWS
    const Array<File> roots { File::getSpecialLocation (File::userApplicationDataDirectory),
                              File::getSpecialLocation (File::commonApplicationDataDirectory) };
   #else
    const auto xdg = SystemStats::getEnvironmentVariable ("XDG_DATA_HOME", {});
    const Array<File> roots { xdg.isNotEmpty() ? File (xdg) : File ("~/.local/share"), File ("/usr/local/share"), File ("/usr/share") };
   #endif
    for (const auto& r : roots) c.add (r.getChildFile (kFolderName));
    return c;
}

File Shared::findCaptures (const File& saved)
{
    const auto env = SystemStats::getEnvironmentVariable ("SUBLIME7_LS", {});
    if (env.equalsIgnoreCase ("off")) return {};
    if (env.isNotEmpty()) return Library::looksLikeCaptures (File (env)) ? File (env) : File();
    if (Library::looksLikeCaptures (saved)) return saved;

    Array<File> bases;
    for (const auto& c : dataLocations())
        if (c.isDirectory()) bases.addIfNotAlreadyThere (c);
    for (auto kind : { File::userHomeDirectory, File::userMusicDirectory, File::userDocumentsDirectory })
    {
        auto f = File::getSpecialLocation (kind);
        if (kind == File::userHomeDirectory) f = f.getChildFile ("Downloads");
        if (f.isDirectory()) bases.addIfNotAlreadyThere (f);
    }
    auto named = [] (const File& f) {
        const auto n = f.getFileName();
        return n.containsIgnoreCase ("Bricasti") || n.containsIgnoreCase ("LiquidSonics") || n.containsIgnoreCase ("Fusion-IR");
    };
    for (const auto& base : bases)
        for (const auto& e : RangedDirectoryIterator (base, false, "*", File::findDirectories))
        {
            const auto f = e.getFile();
            if (! named (f)) continue;
            if (Library::looksLikeCaptures (f)) return f;
            for (const auto& inner : RangedDirectoryIterator (f, false, "*", File::findDirectories))
                if (Library::looksLikeCaptures (inner.getFile())) return inner.getFile();
        }
    return {};
}

Shared::Shared()
{
    levelsOn = ! SystemStats::getEnvironmentVariable ("SUBLIME7_LEVELS", {}).equalsIgnoreCase ("off");
    settings = std::make_unique<PropertiesFile> (settingsOptions());
    lightTheme = settings->getBoolValue ("lightTheme", false);
    colour = jlimit (0, ambience::AmbienceGui::kNumAccents, settings->getIntValue ("colour", 0));
    wetByDefault = settings->getBoolValue ("wetByDefault", false);
    const auto folder = findCaptures (File (settings->getValue ("capturesFolder")));
    if (folder != File())
    {
        captures.useCaptures (folder);
        capturesReady = captures.usesCaptures();
        if (capturesReady && SystemStats::getEnvironmentVariable ("SUBLIME7_LS", {}).isEmpty())
        {
            settings->setValue ("capturesFolder", folder.getFullPathName());
            settings->saveIfNeeded();
        }
    }
}

bool Shared::addCaptures (const File& folder)
{
    if (hasCaptures()) return true;
    Library found;
    found.useCaptures (folder);
    if (! found.usesCaptures()) return false;
    captures = std::move (found);
    capturesReady.store (true, std::memory_order_release);
    std::lock_guard<std::mutex> lk (lock);
    settings->setValue ("capturesFolder", folder.getFullPathName());
    settings->saveIfNeeded();
    return true;
}

const CaptureLevels* Shared::levelsFor (const Program& program) const
{
    if (! levelsOn) return nullptr;
    const auto& table = builtinLevels();
    const auto it = table.find (levelKey (program));
    return it == table.end() ? nullptr : &it->second;
}

int Shared::numLevelPrograms() const
{
    if (! hasCaptures()) return 0;
    int n = 0;
    for (const auto& p : captures.getPrograms())
        if (levelsFor (p) != nullptr) ++n;
    return n;
}

String Shared::getDefaultProgramId() const
{
    const auto& lib = getLibrary();
    if (const auto chosen = getStartProgramId(); chosen.isNotEmpty() && lib.find (chosen) != nullptr)
        return chosen;
    const char* const standard = "LS/Halls1/16 Amsterdam Hall";
    if (lib.find (standard) != nullptr) return standard;
    return lib.getPrograms().empty() ? String() : lib.getPrograms().front().id;
}

concert7::GroupMask Shared::getKeptGroups() const
{
    std::lock_guard<std::mutex> lk (lock);
    return (concert7::GroupMask) settings->getIntValue ("keptGroups", (int) concert7::groupBit (concert7::ParamGroup::Output));
}

void Shared::setKeptGroups (concert7::GroupMask mask)
{
    std::lock_guard<std::mutex> lk (lock);
    settings->setValue ("keptGroups", (int) mask);
    settings->saveIfNeeded();
}

void Shared::setLightTheme (bool on)
{
    std::lock_guard<std::mutex> lk (lock);
    lightTheme = on;
    settings->setValue ("lightTheme", on);
    settings->saveIfNeeded();
}

void Shared::setColour (int c)
{
    std::lock_guard<std::mutex> lk (lock);
    colour = c;
    settings->setValue ("colour", c);
    settings->saveIfNeeded();
}

String Shared::getStartProgramId() const
{
    std::lock_guard<std::mutex> lk (lock);
    return settings->getValue ("startProgramLS");
}

void Shared::setStartProgramId (const String& id)
{
    std::lock_guard<std::mutex> lk (lock);
    if (id.isEmpty()) settings->removeValue ("startProgramLS");
    else settings->setValue ("startProgramLS", id);
    settings->saveIfNeeded();
}

void Shared::setWetByDefault (bool on)
{
    std::lock_guard<std::mutex> lk (lock);
    wetByDefault = on;
    settings->setValue ("wetByDefault", on);
    settings->saveIfNeeded();
}
}
