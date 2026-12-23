#pragma once
#include "SampleData.h"
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

// Liste compacte de tous les fichiers, conçue pour des centaines de milliers
// d'entrées : les textes sont rangés bout à bout au lieu d'une allocation par
// chaîne, et chaque chemin de dossier n'est stocké qu'une fois.
// Immuable une fois terminée, donc partageable entre threads sans verrou.
struct Catalog
{
    struct Folder
    {
        std::string path;                  // chemin absolu, UTF-8
        std::string search;                // chemin depuis la racine, normalisé pour la recherche
        juce::String name;
        juce::uint32 root = 0, firstRow = 0, count = 0, rank = 0;
    };

    struct File
    {
        juce::int64 size = 0, modified = 0;
        juce::uint32 nameStart = 0, searchStart = 0, folder = 0, rank = 0;   // rank : position par nom
        juce::uint16 nameSize = 0, searchSize = 0;
        juce::uint8 extensionSize = 0;     // point compris
    };

    std::vector<std::string> roots;
    std::vector<Folder> folders;
    std::vector<File> files;               // regroupés par dossier
    std::vector<juce::uint32> byName;      // lignes en ordre alphabétique naturel

    int size() const                                   { return (int) files.size(); }
    std::string_view fileName (int row) const          { return view (names, files[(size_t) row].nameStart, files[(size_t) row].nameSize); }
    std::string_view searchText (int row) const        { return view (searches, files[(size_t) row].searchStart, files[(size_t) row].searchSize); }
    const Folder& folderOf (int row) const             { return folders[files[(size_t) row].folder]; }

    juce::String displayName (int row) const;          // sans extension
    juce::String path (int row) const;
    int find (const juce::String& path) const;         // -1 si absent
    const Folder* findFolder (const std::string& path) const;
    size_t memoryUsage() const;

    // Construction : addFolder, puis addFile pour chacun de ses fichiers, puis finish.
    juce::uint32 addRoot (const juce::String& path);
    void addFolder (const juce::String& path, juce::uint32 root);
    void addFile (std::string_view name, juce::int64 size, juce::int64 modified);
    void finish();
    bool sameFilesAs (const Catalog&) const;

private:
    friend struct IndexFile;

    static std::string_view view (const std::string& s, size_t start, size_t length) { return { s.data() + start, length }; }
    void buildDerivedData (bool alreadySorted);

    std::string names, searches;
    std::unordered_map<std::string, juce::uint32> folderLookup;
};

// Ce que l'analyse apprend de chaque fichier (même ordre que Catalog::files).
struct Meta
{
    enum State : juce::uint8 { pending, ready, unreadable };

    float duration = 0.0f, bpm = 0.0f;                 // bpm == 0 : inconnu
    juce::uint32 sampleRate = 0;
    juce::uint8 key = 0;
    Category category = Category::other;
    State state = pending;
    juce::uint8 unused = 0;

    bool isLoop() const { return duration >= oneShotMaxSeconds; }
};

struct Index
{
    std::shared_ptr<const Catalog> catalog = std::make_shared<Catalog>();
    std::vector<Meta> meta;
};

// Cache binaire de l'index. Il ne contient que des données recalculables :
// s'il est absent, ancien ou abîmé, un rescan suffit à le reconstruire.
struct IndexFile
{
    static bool save (const juce::File&, const Index&);
    static std::unique_ptr<Index> load (const juce::File&);
};

// Minuscules sans accents : "Été" et "ete" se trouvent mutuellement.
std::string foldText (std::string_view utf8Text);
int compareNatural (std::string_view, std::string_view);   // "kick 2" avant "kick 10"
