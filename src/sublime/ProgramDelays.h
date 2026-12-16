// Sublime7 - true stereo convolution reverb
// Copyright (C) 2026 chmaha, GPL-3.0-or-later

#pragma once

#include <juce_core/juce_core.h>

namespace sublime
{
/** The delay (echo) in a factory program: level in dB (<= -21 = off) and time in ms. */
struct ProgramDelay
{
    float levelDb = -21.0f;
    float timeMs = 0.0f;
    bool on() const { return levelDb > -21.0f && timeMs > 0.0f; }
};

/** The factory delay of an LS program (key as levelKey); off where the program has none or no table entry. */
ProgramDelay programDelay (const juce::String& key);
}
