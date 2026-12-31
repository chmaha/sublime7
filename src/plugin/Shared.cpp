// Sublime7 - true stereo convolution reverb
// Copyright (C) 2026 chmaha, GPL-3.0-or-later

#include "Shared.h"
#include "sublime/Captures.h"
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

File downloads() { return File::getSpecialLocation (File::userHomeDirectory).getChildFile ("Downloads"); }

Array<File> searchPlaces()
{
    auto places = Shared::dataLocations();
    places.addIfNotAlreadyThere (Shared::userFolder());
    places.addIfNotAlreadyThere (downloads());
    return places;
}

Array<File> allNamed (const char* fileName)
{
    Array<File> found;
    for (const auto& place : searchPlaces())
        if (const auto f = place.getChildFile (fileName); f.existsAsFile()) found.addIfNotAlreadyThere (f);
    const File wanted = downloads().getChildFile (fileName);
    for (const auto& f : downloads().findChildFiles (File::findFiles, false, wanted.getFileNameWithoutExtension() + "*(*)" + wanted.getFileExtension()))
        found.addIfNotAlreadyThere (f);
    return found;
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
    return allNamed (fileName)[0];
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
    if (settings->getValue ("playing") == "captures") wanted = Source::Captures;
    loadVapor();
    if (const auto folder = findCapturesFolder(); folder != File()) addCaptures (folder);
}

// Which programs play

void Shared::publish (Source source, std::unique_ptr<const Library> library)
{
    sets[(size_t) source].store (library.get(), std::memory_order_release);
    if (library != nullptr) kept.push_back (std::move (library));
    const auto* first = sets[(size_t) wanted.load()].load();
    const auto* other = sets[wanted.load() == Source::Vapor7 ? 1 : 0].load();
    active.store (first != nullptr ? first : other != nullptr ? other : &none, std::memory_order_release);
}

Source Shared::getSource() const
{
    const auto* captures = sets[(size_t) Source::Captures].load (std::memory_order_acquire);
    return captures != nullptr && active.load (std::memory_order_acquire) == captures ? Source::Captures : Source::Vapor7;
}

void Shared::setSource (Source source)
{
    std::lock_guard<std::mutex> one (adding);
    const auto* library = sets[(size_t) source].load();
    if (library == nullptr) return;
    wanted = source;
    active.store (library, std::memory_order_release);
    std::lock_guard<std::mutex> lk (lock);
    settings->setValue ("playing", source == Source::Captures ? "captures" : "vapor7");
    settings->saveIfNeeded();
}

Array<File> Shared::filesOf (Source source) const
{
    Array<File> files;
    std::lock_guard<std::mutex> lk (lock);
    if (source == Source::Captures)
    {
        auto roots = SystemStats::getEnvironmentVariable ("SUBLIME7_LS", {}).isEmpty() ? findCaptures (searchPlaces()) : Array<File>();
        if (looksLikeCaptures (capturesFolder)) roots.addIfNotAlreadyThere (capturesFolder);
        for (const auto& root : roots) files.addArray (captureContents (root));
        return files;
    }
    for (const auto& [file, name, variable] : { std::tuple { packFile, "Vapor7.irpack", "SUBLIME7_PACK" }, std::tuple { vaporFile, "Vapor7.irdata", "SUBLIME7_VAPOR" } })
    {
        if (file.existsAsFile()) files.addIfNotAlreadyThere (file);
        if (SystemStats::getEnvironmentVariable (variable, {}).isEmpty())
            for (const auto& f : allNamed (name)) files.addIfNotAlreadyThere (f);
    }
    return files;
}

String Shared::remove (Source source)
{
    if (source == Source::Vapor7 && download.isBusy()) return "Stop the download first.";
    StringArray failed;
    {
        std::lock_guard<std::mutex> one (adding);
        const auto files = filesOf (source);
        const auto other = source == Source::Vapor7 ? Source::Captures : Source::Vapor7;
        if (has (other)) wanted = other;
        publish (source, nullptr);
        for (const auto& file : files)
        {
            bool gone = false;
            for (int i = 0; i < 10 && ! gone; ++i)
            {
                if (i > 0) Thread::sleep (100);
                gone = file.moveToTrash();
            }
            if (! gone) failed.add (file.getFullPathName());
        }
        std::lock_guard<std::mutex> lk (lock);
        if (source == Source::Vapor7) { vaporBank = nullptr; vaporFile = packFile = File(); }
        else capturesFolder = File();
        for (const char* key : source == Source::Vapor7 ? std::array { "vaporFile", "packFile" } : std::array { "capturesFolder", "capturesFolder" })
            settings->removeValue (key);
        if (has (other)) settings->setValue ("playing", other == Source::Captures ? "captures" : "vapor7");
        settings->saveIfNeeded();
    }
    if (failed.isEmpty()) return {};
    lookAgain();
    return "Could not move to the trash:\n" + failed.joinIntoString ("\n");
}

void Shared::lookAgain()
{
    if (! has (Source::Vapor7) && ! download.isBusy())
        for (const auto& [name, variable] : { std::pair { "Vapor7.irpack", "SUBLIME7_PACK" }, std::pair { "Vapor7.irdata", "SUBLIME7_VAPOR" } })
            if (const auto found = findVapor ({}, name, variable); found != File() && addVapor (found).isEmpty()) break;
    if (! has (Source::Captures) && ! installer.isBusy())
        if (const auto folder = findCapturesFolder(); folder != File()) addCaptures (folder);
}

File Shared::filePlayedFrom (Source source) const
{
    std::lock_guard<std::mutex> lk (lock);
    if (source == Source::Captures) return capturesFolder;
    const auto pack = vaporBank != nullptr ? vaporBank->getPack() : nullptr;
    return pack != nullptr ? pack->getFile() : vaporFile;
}

void Shared::remember (const String& key, const File& file)
{
    std::lock_guard<std::mutex> lk (lock);
    vaporError.clear();
    settings->setValue (key, file.getFullPathName());
    settings->saveIfNeeded();
}

// LiquidSonics captures

File Shared::findCapturesFolder() const
{
    const auto env = SystemStats::getEnvironmentVariable ("SUBLIME7_LS", {});
    if (env.equalsIgnoreCase ("off")) return {};
    if (env.isNotEmpty()) return looksLikeCaptures (File (env)) ? File (env) : File();
    String saved;
    {
        std::lock_guard<std::mutex> lk (lock);
        saved = settings->getValue ("capturesFolder");
    }
    if (saved.isNotEmpty() && looksLikeCaptures (File (saved))) return File (saved);
    return findCaptures (searchPlaces())[0];
}

String Shared::addCaptures (const File& folder)
{
    const auto root = capturesIn (folder);
    if (root == File()) return folder.getFileName() + " does not hold the LiquidSonics captures: bank folders such as Halls1, with a folder for each program.";
    std::lock_guard<std::mutex> one (adding);
    if (has (Source::Captures)) return {};
    auto library = std::make_unique<Library>();
    if (const auto problem = library->useCaptures (root); problem.isNotEmpty()) return problem;
    {
        std::lock_guard<std::mutex> lk (lock);
        capturesFolder = root;
        if (settings->getValue ("capturesFolder") != root.getFullPathName())
        {
            settings->setValue ("capturesFolder", root.getFullPathName());
            settings->saveIfNeeded();
        }
    }
    publish (Source::Captures, std::move (library));
    return {};
}

File Shared::findArchive() const
{
    return CapturesInstaller::findArchive ({ downloads(), userFolder() });
}

void Shared::unpackCaptures (const File& archive)
{
    installer.start (archive, userFolder(), [this] (const File& folder) { return addCaptures (folder); });
}

// Vapor7

void Shared::loadVapor()
{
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
        auto library = std::make_unique<Library>();
        library->useVapor (bank);
        vaporBank = bank;
        publish (Source::Vapor7, std::move (library));
    }
    else if (error.isEmpty()) error = "Sublime7 has no programs yet.";
    std::lock_guard<std::mutex> lk (lock);
    vaporError = error;
}

std::shared_ptr<VaporBank> Shared::getVaporBank() const
{
    std::lock_guard<std::mutex> lk (lock);
    return vaporBank;
}

String Shared::getVaporError() const
{
    std::lock_guard<std::mutex> lk (lock);
    return vaporError.isEmpty() && ! hasPrograms() ? String ("Sublime7 has no programs yet.") : vaporError;
}

String Shared::addVapor (const File& file)
{
    std::lock_guard<std::mutex> one (adding);
    const bool isPack = file.hasFileExtension ("irpack");
    const char* const key = isPack ? "packFile" : "vaporFile";
    String error;
    const auto bank = VaporBank::open (isPack ? File() : file, isPack ? file : File(), error);
    if (bank == nullptr) return error;
    if (! has (Source::Vapor7))
    {
        auto library = std::make_unique<Library>();
        library->useVapor (bank);
        {
            std::lock_guard<std::mutex> lk (lock);
            vaporBank = bank;
            (isPack ? packFile : vaporFile) = file;
        }
        remember (key, file);
        publish (Source::Vapor7, std::move (library));
        return {};
    }
    if (file == (isPack ? packFile : vaporFile)) return {};
    if (isPack && vaporBank->canGenerate())
    {
        if (! vaporBank->usePack (bank->getPack())) return file.getFileName() + " was made from another version of the Vapor7 data.";
        { std::lock_guard<std::mutex> lk (lock); packFile = file; }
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
