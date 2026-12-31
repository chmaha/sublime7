// Sublime7 - true stereo convolution reverb
// Copyright (C) 2026 chmaha, GPL-3.0-or-later

#include "Shared.h"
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

File Shared::userFolder()
{
   #if JUCE_WINDOWS
    const auto local = SystemStats::getEnvironmentVariable ("LOCALAPPDATA", {});
    const auto base = local.isNotEmpty() ? File (local) : File::getSpecialLocation (File::userApplicationDataDirectory);
   #elif JUCE_MAC
    const auto base = File ("~/Library/Application Support");
   #else
    const auto xdg = SystemStats::getEnvironmentVariable ("XDG_DATA_HOME", {});
    const auto base = xdg.isNotEmpty() ? File (xdg) : File ("~/.local/share");
   #endif
    return base.getChildFile (kFolderName);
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
    const File wanted = places.getLast().getChildFile (fileName);
    const auto copies = places.getLast().findChildFiles (File::findFiles, false, wanted.getFileNameWithoutExtension() + "*(*)" + wanted.getFileExtension());
    return copies.isEmpty() ? File() : copies.getFirst();
}

Shared::Shared()
{
    levelsOn = ! SystemStats::getEnvironmentVariable ("SUBLIME7_LEVELS", {}).equalsIgnoreCase ("off");
    settings = std::make_unique<PropertiesFile> (settingsOptions());
    lightTheme = settings->getBoolValue ("lightTheme", false);
    colour = jlimit (0, ambience::AmbienceGui::kNumAccents, settings->getIntValue ("colour", 0));
    wetByDefault = settings->getBoolValue ("wetByDefault", false);
    vaporFile = findVapor (File (settings->getValue ("vaporFile")), "Vapor7.irdata", "SUBLIME7_VAPOR");
    packFile = findVapor (File (settings->getValue ("packFile")), "Vapor7.irpack", "SUBLIME7_PACK");
    ready = loadVapor();
}

bool Shared::loadVapor()
{
    if (! vapor.getPrograms().empty()) return true;
    String error;
    auto bank = VaporBank::open (vaporFile, packFile, error);
    if ((bank == nullptr || bank->getPack() == nullptr) && SystemStats::getEnvironmentVariable ("SUBLIME7_PACK", {}).isEmpty())
        for (const auto& other : { packTarget(), findVapor ({}, "Vapor7.irpack", "SUBLIME7_PACK") })
        {
            String problem;
            if (other == packFile || ! other.existsAsFile()) continue;
            if (bank == nullptr) bank = VaporBank::open ({}, other, problem);
            else if (! bank->usePack (VaporPack::open (other, problem))) continue;
            if (bank == nullptr) continue;
            packFile = other;
            remember ("packFile", other);
            break;
        }
    if (bank != nullptr)
    {
        vapor.useVapor (bank);
        vaporBank = bank;
    }
    else if (error.isEmpty()) error = "Vapor7 is not on this computer yet.";
    std::lock_guard<std::mutex> lk (lock);
    vaporError = error;
    return bank != nullptr;
}

void Shared::remember (const String& key, const File& file)
{
    std::lock_guard<std::mutex> lk (lock);
    vaporError.clear();
    settings->setValue (key, file.getFullPathName());
    settings->saveIfNeeded();
}

String Shared::getVaporError() const
{
    std::lock_guard<std::mutex> lk (lock);
    return vaporError;
}

String Shared::addVapor (const File& file)
{
    std::lock_guard<std::mutex> one (adding);
    const bool isPack = file.hasFileExtension ("irpack");
    const char* const key = isPack ? "packFile" : "vaporFile";
    String error;
    const auto bank = VaporBank::open (isPack ? File() : file, isPack ? file : File(), error);
    if (bank == nullptr) return error;
    if (! hasPrograms())
    {
        vapor.useVapor (bank);
        vaporBank = bank;
        (isPack ? packFile : vaporFile) = file;
        remember (key, file);
        ready.store (true, std::memory_order_release);
        return {};
    }
    if (file == (isPack ? packFile : vaporFile)) return {};
    if (isPack && vaporBank->canGenerate())
    {
        if (! vaporBank->usePack (bank->getPack())) return file.getFileName() + " was made from another version of the Vapor7 data.";
        packFile = file;
        remember (key, file);
        return {};
    }
    remember (key, file);
    return file.getFileName() + " will be used the next time the host starts.";
}

File Shared::packTarget()
{
    const auto env = SystemStats::getEnvironmentVariable ("SUBLIME7_PACK_TARGET", {});
    return env.isNotEmpty() ? File (env) : userFolder().getChildFile ("Vapor7.irpack");
}

void Shared::downloadPack()
{
    download.start (packTarget(), [this] (const File& file) { return addVapor (file); });
}

void Shared::lookAgain()
{
    if (hasPrograms() || download.isBusy()) return;
    for (const auto& [name, variable] : { std::pair { "Vapor7.irpack", "SUBLIME7_PACK" }, std::pair { "Vapor7.irdata", "SUBLIME7_VAPOR" } })
        if (const auto found = findVapor ({}, name, variable); found != File() && addVapor (found).isEmpty()) return;
}

File Shared::getPlayingFile() const
{
    if (! hasPrograms()) return {};
    const auto pack = vaporBank->getPack();
    return pack != nullptr ? pack->getFile() : vaporFile;
}

const FactorySettings* Shared::levelsFor (const Program& program) const
{
    return levelsOn ? &program.factory : nullptr;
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
