// Sublime7 - true stereo convolution reverb
// Copyright (C) 2026 chmaha, GPL-3.0-or-later

#pragma once

#include <juce_core/juce_core.h>
#include <atomic>

namespace sublime
{
class CapturesInstaller : private juce::Thread
{
public:
    enum class Phase { Idle, Checking, Unpacking, Done, Failed };

    CapturesInstaller();
    ~CapturesInstaller() override;

    void start (const juce::File& archive, const juce::File& destination);
    void cancel();
    bool isBusy() const { return isThreadRunning(); }

    Phase getPhase() const { return phase.load(); }
    int getDone() const { return done.load(); }
    int getTotal() const { return total.load(); }
    juce::String getMessage() const;
    juce::File getResult() const;
    juce::File getArchive() const;

    static juce::File findArchive();
    static juce::File installFolder();
    static juce::File findCapturesIn (const juce::File& folder);
    static bool listArchive (const juce::File& archive, juce::StringArray& names, juce::String& tool);
    static int countPrograms (const juce::StringArray& names);

private:
    void run() override;
    void fail (const juce::String& message);
    bool unpack (const juce::File& into, const juce::String& tool);

    juce::File archive, destination, result;
    juce::String message;
    std::atomic<Phase> phase { Phase::Idle };
    std::atomic<int> done { 0 }, total { 0 };
    juce::CriticalSection lock;
};
}
