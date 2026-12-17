// Sublime7 - true stereo convolution reverb
// Copyright (C) 2026 chmaha, GPL-3.0-or-later

#pragma once

#include <juce_data_structures/juce_data_structures.h>
#include <atomic>
#include <mutex>
#include "Parameters.h"
#include "sublime/Library.h"
#include "CapturesInstaller.h"

namespace sublime
{
class Shared
{
public:
    Shared();

    static juce::Array<juce::File> dataLocations();
    static juce::File findCaptures (const juce::File& saved);

    juce::File getCapturesFolder() const { return getLibrary().getCapturesFolder(); }
    bool hasCaptures() const { return capturesReady.load (std::memory_order_acquire); }
    bool addCaptures (const juce::File& folder);
    CapturesInstaller& getInstaller() { return installer; }
    const CaptureLevels* levelsFor (const Program& program) const;
    int numLevelPrograms() const;
    const Library& getLibrary() const { return hasCaptures() ? captures : none; }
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
    Library none, captures;
    std::atomic<bool> capturesReady { false }, lightTheme { false }, wetByDefault { false };
    std::atomic<int> colour { 0 };
    bool levelsOn = true;
    CapturesInstaller installer;
    std::unique_ptr<juce::PropertiesFile> settings;
    mutable std::mutex lock;
};
}
