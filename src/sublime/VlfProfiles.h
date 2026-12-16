// Sublime7 - true stereo convolution reverb
// Copyright (C) 2026 chmaha, GPL-3.0-or-later

#pragma once

#include <juce_core/juce_core.h>
#include "dsp/IRDesigner.h"

namespace sublime
{
/** The time course Sublime7 gives a VLF change on an LS program, cutting (below the factory value) and boosting (above). */
struct VlfProfile
{
    concert7::VlfCourse cut, boost;
};

/** The profile of an LS program (key as levelKey); nullptr where there is none. */
const VlfProfile* vlfProfile (const juce::String& key);
}
