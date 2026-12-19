// Sublime7 - true stereo convolution reverb
// Copyright (C) 2026 chmaha, GPL-3.0-or-later

#pragma once

#include <juce_data_structures/juce_data_structures.h>
#include <atomic>
#include <mutex>
#include "Parameters.h"
#include "sublime/Library.h"
#include "CapturesInstaller.h"
#include "sublime/PackBuilder.h"

namespace sublime
{
class Shared
{
public:
    Shared();

    static juce::Array<juce::File> dataLocations();
    static juce::File findCaptures (const juce::File& saved);

    static juce::File findVapor (const juce::File& saved, const char* fileName, const char* variable);

    enum class Source { None, Captures, Vapor };

    juce::File getCapturesFolder() const { return hasCaptures() ? captures.getCapturesFolder() : juce::File(); }
    bool hasCaptures() const { return capturesReady.load (std::memory_order_acquire); }
    bool hasVapor() const { return vaporFound.load (std::memory_order_acquire); }
    bool hasPrograms() const { return getSource() != Source::None; }
    Source getSource() const { return source.load (std::memory_order_acquire); }
    juce::String setSource (Source wanted);
    juce::String addVapor (const juce::File& file);
    juce::String getVaporError() const;
    const std::shared_ptr<VaporBank>& getVaporBank() const { return vaporBank; }
    PackBuilder& getPackBuilder() { return packBuilder; }
    juce::String buildPack();
    static juce::File packTarget();
    bool canCarryOnPack() const;
    void setPlaying() { if (packBuilder.isBusy()) packBuilder.setPlaying(); }
    bool addCaptures (const juce::File& folder);
    CapturesInstaller& getInstaller() { return installer; }
    const CaptureLevels* levelsFor (const Program& program) const;
    int numLevelPrograms() const;
    const Library& getLibrary() const 
    {
        const auto s = getSource();
        return s == Source::Captures ? captures : s == Source::Vapor ? vapor : none;
    }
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
    bool wantsWelcome() const { return getSource() == Source::Vapor && ! hasCaptures() && ! welcomed.load (std::memory_order_acquire); }
    void setWelcomed();

private:
    bool loadVapor();

    Library none, captures, vapor;
    juce::File vaporFile, packFile;
    std::shared_ptr<VaporBank> vaporBank;
    std::atomic<bool> newDataWaiting { false };
    juce::String vaporError;
    std::atomic<Source> source { Source::None };
    std::atomic<bool> capturesReady { false }, vaporFound { false }, lightTheme { false }, wetByDefault { false }, welcomed { false };
    std::atomic<int> colour { 0 };
    bool levelsOn = true;
    CapturesInstaller installer;
    PackBuilder packBuilder;
    std::unique_ptr<juce::PropertiesFile> settings;
    mutable std::mutex lock;
};
}
