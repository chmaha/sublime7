// Sublime7 - true stereo convolution reverb
// Copyright (C) 2026 chmaha, GPL-3.0-or-later

#pragma once

#include <juce_core/juce_core.h>
#include <atomic>
#include <functional>

namespace sublime
{
class CapturesInstaller : private juce::Thread
{
public:
    enum class Phase { Idle, Checking, Unpacking, Done, Failed };

    using Finished = std::function<juce::String (const juce::File&)>;

    static constexpr const char* kFile = "https://www.liquidsonics.com/dl/serve.php?link=https://us-east-1.linodeobjects.com/liquidsonics/fusion-ir/sources/LiquidSonics_Bricasti_M7_Fusion-IR_Sources.7z";
    static constexpr const char* kPage = "https://www.liquidsonics.com/knowledge-base/";

    CapturesInstaller();
    ~CapturesInstaller() override;

    void start (const juce::File& archive, const juce::File& destination, Finished whenFinished);
    void cancel();
    bool isBusy() const { return isThreadRunning(); }

    Phase getPhase() const { return phase.load(); }
    int getDone() const { return done.load(); }
    int getTotal() const { return total.load(); }
    juce::String getMessage() const;

    static bool isArchive (const juce::File& file);
    static juce::File findArchive (const juce::Array<juce::File>& places);
    static bool listArchive (const juce::File& archive, juce::StringArray& names, juce::String& tool);
    static int countPrograms (const juce::StringArray& names);

private:
    void run() override;
    void fail (const juce::String& message);
    bool unpack (const juce::File& into, const juce::String& tool);

    juce::File archive, destination;
    Finished finished;
    juce::String message;
    std::atomic<Phase> phase { Phase::Idle };
    std::atomic<int> done { 0 }, total { 0 };
    juce::CriticalSection lock;
};
}
