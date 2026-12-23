#include "SampleView.h"
#include <algorithm>
#include <cstring>

namespace
{
    constexpr juce::uint32 unknown = 0xffffffffu;      // critère absent : toujours en bas du tri

    // Dans les dossiers, un mot doit commencer un mot : sinon "am" trouverait tout "Samples".
    bool containsWordStart (const std::string& text, const std::string& word)
    {
        const auto letter = [] (char c) { return (c >= 'a' && c <= 'z') || (unsigned char) c >= 0x80; };

        for (auto at = text.find (word); at != std::string::npos; at = text.find (word, at + 1))
            if (at == 0 || ! letter (text[at - 1]) || ! letter (word.front()))
                return true;

        return false;
    }
}

void SampleView::setSort (int column, bool forwards)
{
    sortColumn = column;
    sortForwards = forwards;
    sortNeeded = true;
}

// Chaque ligne devient un entier : critère dans les 32 bits hauts, rang
// alphabétique (déjà calculé par le scan) dans les 32 bits bas. Trier des
// entiers est bien plus rapide que comparer des textes.
void SampleView::sort()
{
    const auto& catalog = library.getCatalog();
    const auto n = (size_t) catalog.size();
    order.resize (n);

    if (sortColumn == name)
    {
        for (size_t i = 0; i < n; ++i)
            order[i] = (int) catalog.byName[sortForwards ? i : n - 1 - i];
        return;
    }

    const auto fromFloat = [] (float v)                // l'ordre des bits d'un flottant positif suit sa valeur
    {
        if (v <= 0.0f)
            return unknown;
        juce::uint32 bits;
        std::memcpy (&bits, &v, sizeof (bits));
        return bits;
    };

    const auto criterion = [&] (int row) -> juce::uint32
    {
        const auto& m = library.getMeta (row);

        switch (sortColumn)
        {
            case favourite: return library.isFavourite (row) ? 0u : 1u;
            case category:  return (juce::uint32) library.getCategory (row);
            case type:      return m.state != Meta::ready ? unknown : (m.isLoop() ? 1u : 0u);
            case bpm:       return fromFloat (m.bpm);
            case key:       return m.key == 0 ? unknown : m.key;
            case duration:  return fromFloat (m.duration);
            case folder:    return catalog.folderOf (row).rank;
            default:        return 0u;
        }
    };

    sortKeys.resize (n);

    for (size_t i = 0; i < n; ++i)
    {
        auto c = criterion ((int) i);
        if (! sortForwards && c != unknown)
            c = unknown - 1 - c;
        sortKeys[i] = ((juce::uint64) c << 32) | catalog.files[i].rank;
    }

    std::sort (sortKeys.begin(), sortKeys.end());

    for (size_t i = 0; i < n; ++i)
        order[i] = (int) catalog.byName[(size_t) (sortKeys[i] & 0xffffffffu)];
}

void SampleView::refresh()
{
    const auto& catalog = library.getCatalog();
    const bool dependsOnMeta = sortColumn == type || sortColumn == bpm || sortColumn == key || sortColumn == duration;

    // Modifier un favori ou une catégorie ne retrie pas : la ligne sauterait sous la souris.
    if (sortNeeded || sortedCatalog != library.getCatalogVersion()
         || (dependsOnMeta && sortedMeta != library.getMetaVersion()))
    {
        sort();
        sortNeeded = false;
        sortedCatalog = library.getCatalogVersion();
        sortedMeta = library.getMetaVersion();
    }

    // Chaque mot doit se trouver dans le nom, un dossier, la catégorie, la tonalité ou un tag.
    // Dossiers, catégories et tonalités sont testés une seule fois, pas pour chaque sample.
    juce::StringArray tokens;
    tokens.addTokens (juce::String::fromUTF8 (foldText (filter.text.toStdString()).c_str()), " ", "");
    tokens.removeEmptyStrings();
    std::vector<std::string> words;
    for (int i = 0; i < juce::jmin (16, tokens.size()); ++i)
        words.push_back (tokens[i].toStdString());

    const auto allWords = (juce::uint32) ((1u << words.size()) - 1u);
    std::vector<juce::uint32> folderWords (catalog.folders.size(), 0u);
    std::array<juce::uint32, numCategories> categoryWords {};
    std::array<juce::uint32, Key::count> keyWords {};

    for (size_t w = 0; w < words.size(); ++w)
    {
        const auto bit = 1u << w;
        const auto& word = words[w];

        for (size_t f = 0; f < catalog.folders.size(); ++f)
            if (containsWordStart (catalog.folders[f].search, word))
                folderWords[f] |= bit;

        for (int c = 0; c < numCategories; ++c)
            if (foldText (categoryName ((Category) c).toStdString()).find (word) != std::string::npos)
                categoryWords[(size_t) c] |= bit;

        for (int k = 1; k < Key::count; ++k)
            if (foldText (Key::name ((juce::uint8) k).toStdString()) == word)
                keyWords[(size_t) k] |= bit;
    }

    counts.fill (0);
    visible.clear();
    visible.reserve (order.size());
    const bool bpmActive = filter.bpmActive();
    const auto bpmLow = (float) filter.bpmLow, bpmHigh = (float) filter.bpmHigh;

    for (int row : order)
    {
        const auto& m = library.getMeta (row);

        if (m.state == Meta::unreadable
             || (filter.favouritesOnly && ! library.isFavourite (row))
             || (filter.type != Filter::Type::all
                  && (m.state != Meta::ready || m.isLoop() != (filter.type == Filter::Type::loop)))
             || (bpmActive && (m.bpm < bpmLow || m.bpm > bpmHigh)))
            continue;

        const auto c = library.getCategory (row);

        if (allWords != 0)
        {
            auto missing = allWords & ~(folderWords[catalog.files[(size_t) row].folder]
                                          | categoryWords[(size_t) c] | keyWords[m.key]);
            const auto text = catalog.searchText (row);

            for (size_t w = 0; missing != 0 && w < words.size(); ++w)
                if ((missing & (1u << w)) != 0
                     && (text.find (words[w]) != std::string_view::npos
                          || (library.hasTags (row) && library.getTagSearchText (row).find (words[w]) != std::string::npos)))
                    missing &= ~(1u << w);

            if (missing != 0)
                continue;
        }

        // Compteurs : ce que donnerait chaque catégorie avec les autres filtres actifs.
        ++counts[(size_t) c];

        if (filter.categories == 0 || (filter.categories & (1u << (unsigned) c)) != 0)
            visible.push_back (row);
    }
}
