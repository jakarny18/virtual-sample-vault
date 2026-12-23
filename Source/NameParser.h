#pragma once
#include "SampleData.h"
#include <string_view>

// Déduit BPM, tonalité et catégorie à partir des noms (en UTF-8, sans extension).
namespace NameParser
{
    struct Music
    {
        double bpm = 0.0;         // 0 : inconnu
        juce::uint8 key = 0;      // voir Key
    };

    Music parseMusic (std::string_view name, double durationSeconds);
    int guessCategory (std::string_view text);     // -1 si rien ne correspond
}
