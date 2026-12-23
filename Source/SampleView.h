#pragma once
#include "Library.h"

struct Filter
{
    enum class Type { all, oneShot, loop };

    static constexpr double bpmMin = 40.0, bpmMax = 220.0;

    juce::String text;
    unsigned categories = 0;              // un bit par catégorie ; 0 : toutes
    Type type = Type::all;
    double bpmLow = bpmMin, bpmHigh = bpmMax;
    bool favouritesOnly = false;

    bool bpmActive() const { return bpmLow > bpmMin || bpmHigh < bpmMax; }
};

// Lignes affichées : tri et filtre sur les données de Library, sans interface.
class SampleView
{
public:
    enum Column { favourite = 1, name, category, type, bpm, key, duration, folder };

    explicit SampleView (const Library& l) : library (l) {}

    void setFilter (const Filter& f)                               { filter = f; }
    const Filter& getFilter() const                                { return filter; }
    void setSort (int column, bool forwards);
    void refresh();                        // à appeler après tout changement

    const std::vector<int>& rows() const                           { return visible; }
    const std::array<int, numCategories>& categoryCounts() const   { return counts; }

private:
    void sort();

    const Library& library;
    Filter filter;
    int sortColumn = name;
    bool sortForwards = true, sortNeeded = true;
    int sortedCatalog = -1, sortedMeta = -1;
    std::vector<int> order, visible;
    std::vector<juce::uint64> sortKeys;
    std::array<int, numCategories> counts {};
};
