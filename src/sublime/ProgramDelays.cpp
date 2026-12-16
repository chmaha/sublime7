// Sublime7 - true stereo convolution reverb
// Copyright (C) 2026 chmaha, GPL-3.0-or-later

#include "ProgramDelays.h"

#include <map>

namespace sublime
{
namespace
{
// The factory programs with a delay (echo) switched on: level (dB) and time (ms) of the factory setting, for the
// LS programs.
const std::map<juce::String, ProgramDelay>& table()
{
    static const std::map<juce::String, ProgramDelay> t {
        { "Chambers1/19 Stone Chamber", { -10.0f, 236.0f } },
        { "Chambers1/20 Tiled Chamber", { -15.0f, 260.0f } },
        { "Chambers1/21 Fat Chamber", { -12.0f, 140.0f } },
        { "Chambers1/22 Echo Chamber", { -8.0f, 348.0f } },
        { "Halls1/26 Mechanics Hall", { -20.0f, 428.0f } },
        { "Halls1/29 Pepes Hall B", { -12.0f, 300.0f } },
        { "Halls1/30 Reflect Hall A", { -18.0f, 444.0f } },
        { "Halls1/31 Reflect Hall B", { -18.0f, 300.0f } },
        { "Halls2/13 Live Hall", { -15.0f, 300.0f } },
        { "Halls2/14 Koncert Piano", { -20.0f, 236.0f } },
        { "Plates1/23 Vocal Plate B", { -12.0f, 260.0f } },
        { "Plates1/24 Repro Plate", { -10.0f, 276.0f } },
        { "Plates2/09 Vocal Plate B", { -10.0f, 276.0f } },
        { "Plates2/10 Drum Plate", { -18.0f, 196.0f } },
        { "Plates2/12 Fat Plate", { -15.0f, 204.0f } },
        { "Plates2/14 Vocal Shimmer", { -10.0f, 236.0f } },
        { "Rooms1/36 Long Wood Room", { -16.0f, 236.0f } },
        { "Rooms2/16 Guitar Room", { -14.0f, 300.0f } },
        { "Rooms2/17 Marble Room", { -16.0f, 180.0f } },
        { "Rooms2/18 Deep Chamber", { -17.0f, 364.0f } },
        { "Rooms2/19 Dark Chamber", { -17.0f, 284.0f } },
        { "Rooms2/20 Vocal Chamber", { -17.0f, 340.0f } },
        { "Rooms2/21 Wide Room", { -18.0f, 180.0f } },
        { "Rooms2/22 Lush Room", { -11.0f, 204.0f } },
        { "Spaces2/01 Open Space", { -14.0f, 500.0f } },
        { "Spaces2/06 Cathedral", { -20.0f, 500.0f } },
        { "Spaces2/10 Concert Wave", { -15.0f, 692.0f } },
        { "Spaces2/12 Dark Warm Room", { -18.0f, 204.0f } },
        { "Spaces2/13 Live Room", { -13.0f, 244.0f } },
        { "Spaces2/14 Shimmering Sky", { -12.0f, 660.0f } },
        { "Spaces2/15 Oak Ballroom", { -12.0f, 676.0f } },
        { "Spaces2/16 Ice House", { -12.0f, 660.0f } },
        { "Spaces2/18 Music Forest", { -14.0f, 100.0f } },
        { "Spaces2/19 Waving Bloom", { -6.0f, 780.0f } },
    };
    return t;
}
}

ProgramDelay programDelay (const juce::String& key)
{
    const auto it = table().find (key);
    return it != table().end() ? it->second : ProgramDelay {};
}
}
