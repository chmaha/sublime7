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

File Shared::findVapor (const File& saved, const char* fileName, const char* variable)
{
    const auto env = SystemStats::getEnvironmentVariable (variable, {});
    if (env.equalsIgnoreCase ("off")) return {};
    if (env.isNotEmpty()) return File (env).existsAsFile() ? File (env) : File();
    if (saved.existsAsFile()) return saved;
    auto places = dataLocations();
    places.add (File::getSpecialLocation (File::userHomeDirectory).getChildFile ("Downloads"));
    for (const auto& place : places)
        if (const auto f = place.getChildFile (fileName); f.existsAsFile()) return f;
    return {};
}

Shared::Shared()
{
    levelsOn = ! SystemStats::getEnvironmentVariable ("SUBLIME7_LEVELS", {}).equalsIgnoreCase ("off");
    settings = std::make_unique<PropertiesFile> (settingsOptions());
    lightTheme = settings->getBoolValue ("lightTheme", false);
    colour = jlimit (0, ambience::AmbienceGui::kNumAccents, settings->getIntValue ("colour", 0));
    wetByDefault = settings->getBoolValue ("wetByDefault", false);
    welcomed = settings->getBoolValue ("welcomed", false);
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
    vaporFile = findVapor (File (settings->getValue ("vaporFile")), "Vapor7.irdata", "SUBLIME7_VAPOR");
    packFile = findVapor (File (settings->getValue ("packFile")), "Vapor7.irpack", "SUBLIME7_PACK");
    vaporFound = vaporFile != File() || packFile != File();
    const bool preferVapor = settings->getValue ("source") == "vapor";
    if (vaporFound && (preferVapor || ! capturesReady) && loadVapor()) source = Source::Vapor;
    else if (capturesReady) source = Source::Captures;
}

bool Shared::loadVapor()
{
    if (! vapor.getPrograms().empty()) return true;
    String error;
    const auto bank = VaporBank::open (vaporFile, packFile, error);
    if (bank != nullptr && bank->canGenerate() && bank->getPack() == nullptr && SystemStats::getEnvironmentVariable ("SUBLIME7_PACK", {}).isEmpty())
        for (const auto& other : { packTarget(), findVapor ({}, "Vapor7.irpack", "SUBLIME7_PACK") })
        {
            String problem;
            if (other == packFile || ! other.existsAsFile() || ! bank->usePack (VaporPack::open (other, problem))) continue;
            packFile = other;
            std::lock_guard<std::mutex> lk (lock);
            settings->setValue ("packFile", other.getFullPathName());
            settings->saveIfNeeded();
            break;
        }
    if (bank != nullptr)
    {
        vapor.useVapor (bank);
        vaporBank = bank;
    }
    else vaporFound = false;
    std::lock_guard<std::mutex> lk (lock);
    vaporError = error;
    return bank != nullptr;
}

String Shared::getVaporError() const
{
    std::lock_guard<std::mutex> lk (lock);
    return vaporError;
}

String Shared::setSource (Source wanted)
{
    if (wanted == Source::Captures && ! hasCaptures()) return "The LiquidSonics captures have not been added.";
    if (wanted == Source::Vapor)
    {
        if (! hasVapor()) return "The Vapor7 data file was not found.";
        if (! loadVapor()) return getVaporError();
    }
    source.store (wanted, std::memory_order_release);
    std::lock_guard<std::mutex> lk (lock);
    settings->setValue ("source", wanted == Source::Vapor ? "vapor" : "captures");
    settings->saveIfNeeded();
    return {};
}

String Shared::addVapor (const File& file)
{
    const bool isPack = file.hasFileExtension ("irpack");
    const char* const key = isPack ? "packFile" : "vaporFile";
    String error;
    const auto bank = VaporBank::open (isPack ? File() : file, isPack ? file : File(), error);
    if (bank == nullptr) return error;
    auto remember = [&] {
        std::lock_guard<std::mutex> lk (lock);
        vaporError.clear();
        settings->setValue (key, file.getFullPathName());
        settings->saveIfNeeded();
    };
    if (vapor.getPrograms().empty())
    {
        vapor.useVapor (bank);
        vaporBank = bank;
        (isPack ? packFile : vaporFile) = file;
        vaporFound = true;
        remember();
        return setSource (Source::Vapor);
    }
    if (file == (isPack ? packFile : vaporFile)) return setSource (Source::Vapor);
    if (isPack && vaporBank->canGenerate())
    {
        if (! vaporBank->usePack (bank->getPack())) return file.getFileName() + " was made from another version of the Vapor7 data.";
        packFile = file;
        remember();
        return setSource (Source::Vapor);
    }
    remember();
    if (! isPack) newDataWaiting = true;
    return file.getFileName() + " will be used the next time the host starts.";
}

File Shared::packTarget()
{
    const auto env = SystemStats::getEnvironmentVariable ("SUBLIME7_PACK_TARGET", {});
    return env.isNotEmpty() ? File (env) : CapturesInstaller::installFolder().getChildFile ("Vapor7.irpack");
}

String Shared::buildPack()
{
    if (newDataWaiting) return "Restart the host first: the new Vapor7 data is used from then on.";
    if (! loadVapor()) return getVaporError();
    if (! vaporBank->canGenerate()) return "The Vapor7 data file is needed to build the IR pack.";
    packBuilder.start (vaporBank, packTarget());
    return {};
}

bool Shared::canCarryOnPack() const
{
    return vaporBank != nullptr && vaporBank->canGenerate() && ! packBuilder.isBusy()
           && PackWriter::canCarryOn (packTarget(), vaporBank->packHeader (vaporBank->programNames().size()));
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
    source.store (Source::Captures, std::memory_order_release);
    settings->setValue ("source", "captures");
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
    int n = 0;
    for (const auto& p : getLibrary().getPrograms())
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

void Shared::setWelcomed()
{
    const std::lock_guard<std::mutex> guard (lock);
    welcomed.store (true, std::memory_order_release);
    settings->setValue ("welcomed", true);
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
