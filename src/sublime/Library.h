// Sublime7 - true stereo convolution reverb
// Copyright (C) 2026 chmaha, GPL-3.0-or-later

#pragma once

#include <juce_core/juce_core.h>
#include <cmath>
#include <map>
#include <memory>
#include <vector>
#include "dsp/IRDesigner.h"
#include "VaporSource.h"

namespace sublime
{
struct Captures
{
    juce::File folder;
    juce::String bank;
    juce::String name;
    std::vector<juce::File> heads, tails;

    bool isValid() const { return ! heads.empty() && heads.size() == tails.size(); }
};

/** Gain (dB) of the LiquidSonics captures, which keep their own level per program. */
inline constexpr float kCaptureLevelDb = -34.0f;

struct CaptureLevels
{
    float headDb = 0.0f, tailDb = 0.0f, masterDb = 0.0f;

    // The factory settings of the program. After a program change
    // the controls show these values and act relative to them, so the factory setting plays the capture unchanged.
    // 0 = none (no table entry, or not used by the program; the control keeps its own default and meaning).
    float reverbTime = 0.0f;             // s
    float predelayMs = -1.0f;            // ms, < 0 = none
    float vlfDb = 1.0f;                  // Very Low Freq: -21 = Off, -20 .. 0 dB; > 0 = none
    float lowMult = 0.0f, lowFreq = 0.0f;   // LF RT multiplier and its crossover (Hz)
    float highMult = 0.0f, highFreq = 0.0f; // HF RT multiplier and its crossover (Hz)
    float erRolloffHz = 0.0f, lateRolloffHz = 0.0f;
    // Very Low Freq: the response below ~76 Hz is a floor VLF does not touch plus a VLF
    // layer the control scales, P(v) = floor + layer * 10^(slope v / 10) relative to the factory setting (dB power);
    // layer < -90 = none (no table entry)
    float vlfFloorDb = 0.0f, vlfLayerDb = -100.0f, vlfSlope = 1.0f;
    bool secondBank = false;             // a second bank (Halls2, Plates2, ...): its own roll-off and decay curves
    int earlyPattern = -1;               // reflection pattern (0 .. 31), -1 = none
    // the VLF change's time course: the share s(t) in r(t) = 1 + (P(v) / P(factory) - 1) s(t), cut below the factory
    // value, boost above
    bool vlfTimed = false;
    concert7::VlfCourse vlfCut, vlfBoost;
    // the delay (echo) in the factory program, level (dB, <= -21 = off) and time (ms); the capture already holds
    // it, so its factory setting adds nothing
    float delayDb = -21.0f, delayMs = 0.0f;

    static float gain (float db) { return db <= -100.0f || db == -20.0f ? 0.0f : std::pow (10.0f, db * 0.05f); }
    float headGain() const { return gain (headDb) * gain (masterDb); }
    float tailGain() const { return gain (tailDb) * gain (masterDb); }
};

using LevelTable = std::map<juce::String, CaptureLevels>;

struct Program
{
    juce::String id;
    juce::String category;
    int categoryOrder = 99;
    int number = 0;
    juce::String name;
    juce::String key, sourceId;
    Captures captures;
    std::shared_ptr<VaporBank> vapor;
    int vaporIndex = -1;
};

class Library
{
public:
    static std::vector<Captures> scanCaptures (const juce::File& root);
    static bool looksLikeCaptures (const juce::File& root);
    void useCaptures (const juce::File& root);
    void useVapor (std::shared_ptr<VaporBank> bank);
    bool usesCaptures() const { return capturesFolder != juce::File(); }
    juce::File getCapturesFolder() const { return capturesFolder; }

    const std::vector<Program>& getPrograms() const { return programs; }
    const Program* find (const juce::String& id) const;
    int indexOf (const juce::String& id) const;
    juce::StringArray getCategories() const;

    static int categoryOrderOf (const juce::String& category);

private:
    void add (const juce::String& bank, const juce::String& folderName, Program program);
    void sort();

    juce::File capturesFolder;
    std::vector<Program> programs;
};

std::shared_ptr<concert7::SourceIR> loadProgram (const Program& program, double hostRate,
                                                 juce::String& error, bool allCaptures = true,
                                                 const CaptureLevels* levels = nullptr,
                                                 const StopCheck& stop = {});

juce::String levelKey (const Program& program);

bool readProgramFile (const juce::File& source, std::array<std::vector<float>, 4>& channels, double& sampleRate,
                      juce::String& error);
}
