// Sublime7 - true stereo convolution reverb
// Copyright (C) 2026 chmaha, GPL-3.0-or-later

#pragma once

#include <juce_data_structures/juce_data_structures.h>
#include <array>
#include <atomic>
#include <mutex>
#include "Parameters.h"
#include "sublime/Library.h"
#include "sublime/PackDownload.h"
#include "sublime/CapturesInstaller.h"

namespace sublime
{
enum class Source { Vapor7, Captures };

class Shared
{
public:
    Shared();

    static juce::Array<juce::File> dataLocations();
    static juce::File userFolder();
    static juce::File findVapor (const juce::File& saved, const char* fileName, const char* variable);

    bool hasPrograms() const { return active.load (std::memory_order_acquire) != &none; }
    bool has (Source source) const { return sets[(size_t) source].load (std::memory_order_acquire) != nullptr; }
    const Library& getLibrary() const { return *active.load (std::memory_order_acquire); }
    Source getSource() const;
    void setSource (Source source);
    juce::Array<juce::File> filesOf (Source source) const;
    juce::String remove (Source source);
    void lookAgain();
    juce::File filePlayedFrom (Source source) const;
    juce::File getPlayingFile() const { return hasPrograms() ? filePlayedFrom (getSource()) : juce::File(); }

    juce::String addVapor (const juce::File& file);
    juce::String getVaporError() const;
    std::shared_ptr<VaporBank> getVaporBank() const;
    PackDownload& getDownload() { return download; }
    void downloadPack();
    static juce::File packTarget();

    juce::String addCaptures (const juce::File& folder);
    juce::File findArchive() const;
    CapturesInstaller& getInstaller() { return installer; }
    void unpackCaptures (const juce::File& archive);

    const FactorySettings* levelsFor (const Program& program) const;
    juce::String getDefaultProgramId() const;

    concert7::GroupMask getKeptGroups() const;
    void setKeptGroups (concert7::GroupMask mask);
    bool isLightTheme() const { return lightTheme.load (std::memory_order_relaxed); }
    void setLightTheme (bool on);
    int getColour() const { return colour.load (std::memory_order_relaxed); }
    void setColour (int c);
    bool isKept (concert7::ParamGroup g) const { return (getKeptGroups() & concert7::groupBit (g)) != 0; }
    // program a new instance starts with (empty = the built-in default, Amsterdam Hall)
    juce::String getStartProgramId() const;
    void setStartProgramId (const juce::String& id);
    // Mix at 100 % wet for new instances and on program changes that reset Mix
    bool isWetByDefault() const { return wetByDefault.load (std::memory_order_relaxed); }
    void setWetByDefault (bool on);

private:
    void loadVapor();
    void remember (const juce::String& key, const juce::File& file);
    void publish (Source source, std::unique_ptr<const Library> library);
    juce::File findCapturesFolder() const;

    const Library none;
    std::vector<std::unique_ptr<const Library>> kept;
    std::array<std::atomic<const Library*>, 2> sets {};
    std::atomic<const Library*> active { &none };
    std::atomic<Source> wanted { Source::Vapor7 };
    juce::File capturesFolder;
    juce::File vaporFile, packFile;
    std::shared_ptr<VaporBank> vaporBank;
    juce::String vaporError;
    std::atomic<bool> lightTheme { false }, wetByDefault { false };
    std::atomic<int> colour { 0 };
    bool levelsOn = true;
    std::unique_ptr<juce::PropertiesFile> settings;
    mutable std::mutex lock;
    std::mutex adding;
    PackDownload download;
    CapturesInstaller installer;
};
}
