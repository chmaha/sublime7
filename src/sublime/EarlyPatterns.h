// Sublime7 - true stereo convolution reverb
// Copyright (C) 2026 chmaha, GPL-3.0-or-later

#pragma once

#include <juce_core/juce_core.h>

namespace sublime
{
/** The reflection patterns (0 .. 31). */
inline constexpr int kNumEarlyPatterns = 32;

/** The pattern of a program (key as levelKey), -1 = no table entry. */
int earlyPattern (const juce::String& key);

/** The program (levelKey) whose early part plays pattern p; empty = no program has it. */
juce::String earlyPatternDonor (int pattern);
}
