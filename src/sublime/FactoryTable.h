// Sublime7 - true stereo convolution reverb
// Copyright (C) 2026 chmaha, GPL-3.0-or-later

#pragma once

#include <map>
#include "Library.h"

namespace sublime
{
using FactoryTable = std::map<juce::String, FactorySettings>;

const FactoryTable& factoryTable();
}
