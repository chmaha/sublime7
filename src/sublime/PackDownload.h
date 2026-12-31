// Sublime7 - true stereo convolution reverb
// Copyright (C) 2026 chmaha, GPL-3.0-or-later

#pragma once

#include <juce_core/juce_core.h>
#include <atomic>
#include <functional>

namespace sublime
{
class PackDownload : private juce::Thread
{
public:
    enum class Phase { Idle, Downloading, Checking, Stopped, Done, Failed };
    using Finished = std::function<juce::String (const juce::File&)>;

    static constexpr const char* kPage = "https://github.com/chmaha/sublime7/releases/tag/vapor7-1.0";
    static constexpr const char* kFile = "https://github.com/chmaha/sublime7/releases/download/vapor7-1.0/Vapor7.irpack";
    static constexpr juce::int64 kUsualBytes = 1351758281;

    PackDownload() : Thread ("Sublime7 download") {}
    ~PackDownload() override { stop(); stopThread (20000); }

    static juce::File unfinished (const juce::File& target) { return target.getSiblingFile (target.getFileName() + ".download"); }

    void start (const juce::File& target, Finished whenFinished);
    void stop();
    bool isBusy() const { return isThreadRunning(); }

    Phase getPhase() const { return phase.load(); }
    juce::int64 getDone() const { return done.load(); }
    juce::int64 getTotal() const { return total.load(); }
    int getSecondsLeft() const { return secondsLeft.load(); }
    juce::String getMessage() const;

private:
    enum class Result { Complete, Interrupted, Refused, NoSpace, CannotWrite };
    void run() override;
    Result fetch (const juce::File& part);
    void finish (Phase to, const juce::String& text);

    juce::File target;
    Finished finished;
    std::atomic<Phase> phase { Phase::Idle };
    std::atomic<juce::int64> done { 0 }, total { kUsualBytes };
    std::atomic<int> secondsLeft { -1 };
    juce::String message;
    juce::WebInputStream* active = nullptr;
    juce::CriticalSection lock, streamLock;
};
}
