// Sublime7 - true stereo convolution reverb
// Copyright (C) 2026 chmaha, GPL-3.0-or-later

#pragma once

#include <juce_data_structures/juce_data_structures.h>
#include <atomic>
#include <mutex>
#include "Parameters.h"
#include "sublime/Library.h"
#include "sublime/PackBuilder.h"

namespace sublime
{
class Shared
{
public:
    Shared();

    static juce::Array<juce::File> dataLocations();
    static juce::File userFolder();
    static juce::File findVapor (const juce::File& saved, const char* fileName, const char* variable);

    bool hasPrograms() const { return ready.load (std::memory_order_acquire); }
    juce::String addVapor (const juce::File& file);
    juce::String getVaporError() const;
    const std::shared_ptr<VaporBank>& getVaporBank() const { return vaporBank; }
    PackBuilder& getPackBuilder() { return packBuilder; }
    juce::String buildPack();
    static juce::File packTarget();
    bool canCarryOnPack() const;
    void setPlaying() { if (packBuilder.isBusy()) packBuilder.setPlaying(); }
    const FactorySettings* levelsFor (const Program& program) const;
    const Library& getLibrary() const { return hasPrograms() ? vapor : none; }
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
    bool loadVapor();
    void remember (const juce::String& key, const juce::File& file);

    Library none, vapor;
    juce::File vaporFile, packFile;
    std::shared_ptr<VaporBank> vaporBank;
    std::atomic<bool> newDataWaiting { false };
    juce::String vaporError;
    std::atomic<bool> ready { false }, lightTheme { false }, wetByDefault { false };
    std::atomic<int> colour { 0 };
    bool levelsOn = true;
    PackBuilder packBuilder;
    std::unique_ptr<juce::PropertiesFile> settings;
    mutable std::mutex lock;
};
}
