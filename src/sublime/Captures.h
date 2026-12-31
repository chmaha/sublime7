// Sublime7 - true stereo convolution reverb
// Copyright (C) 2026 chmaha, GPL-3.0-or-later

#pragma once

#include "Library.h"

namespace sublime
{
bool looksLikeCaptures (const juce::File& folder);
juce::File capturesIn (const juce::File& folder);
juce::Array<juce::File> findCaptures (const juce::Array<juce::File>& places);
juce::Array<juce::File> captureContents (const juce::File& root);
std::shared_ptr<const CaptureFiles> captureFilesIn (const juce::File& folder);

std::shared_ptr<concert7::SourceIR> loadCaptures (const Program& program, double hostRate, juce::String& error, bool allTakes,
                                                  const FactorySettings* levels, const StopCheck& stop);
}
