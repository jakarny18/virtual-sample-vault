#pragma once
#include "Catalog.h"
#include <juce_events/juce_events.h>
#include <atomic>
#include <map>
#include <set>

// Bibliothèque virtuelle, partagée par toutes les instances du plugin.
//
// RÈGLE ABSOLUE : les fichiers audio ne sont jamais qu'ouverts en lecture.
// Seul %APPDATA%\VirtualSampleVault est écrit :
//   library.json  dossiers suivis, favoris, catégories et tags (petit, lisible, précieux)
//   index.bin     cache des infos de fichiers (gros, reconstruit par un rescan)
//
// Un scan se fait en deux temps : l'inventaire rend tous les samples visibles
// et écoutables, puis l'analyse lit durée, fréquence et BPM en parallèle.
class Library : public juce::ChangeBroadcaster,
                private juce::Thread,
                private juce::AsyncUpdater,
                private juce::Timer
{
public:
    enum class State { idle, loading, listing, analysing };

    struct Status
    {
        State state = State::idle;
        int done = 0, total = 0;
        juce::uint32 startTime = 0;                     // millisecondes, pour estimer la fin
    };

    Library();
    explicit Library (const juce::File& jsonFile);
    ~Library() override;

    static juce::File getDefaultFile();

    // Tout ce qui suit s'appelle depuis le thread message.
    void ensureLoaded();
    bool isLoaded() const                               { return loaded; }

    int addRoots (const juce::Array<juce::File>&);       // renvoie le nombre de dossiers ajoutés
    void removeRoot (const juce::String& root);
    juce::StringArray getRoots() const;
    void rescan();
    Status getStatus() const;
    bool lastSaveFailed() const                          { return saveFailed.load(); }

    const Catalog& getCatalog() const                    { return *index.catalog; }
    std::shared_ptr<const Catalog> shareCatalog() const  { return index.catalog; }
    const Meta& getMeta (int row) const                  { return index.meta[(size_t) row]; }
    int size() const                                     { return index.catalog->size(); }
    int getNumUnreadable() const                         { return unreadable; }

    // Augmentent à chaque nouvelle liste de fichiers / nouveau lot d'infos.
    int getCatalogVersion() const                        { return catalogVersion; }
    int getMetaVersion() const                           { return metaVersion; }

    bool isFavourite (int row) const                     { return (flags[(size_t) row] & favouriteFlag) != 0; }
    bool hasManualCategory (int row) const               { return (flags[(size_t) row] & manualCategoryFlag) != 0; }
    bool hasTags (int row) const                         { return (flags[(size_t) row] & tagsFlag) != 0; }
    Category getCategory (int row) const                 { return categories[(size_t) row]; }
    juce::StringArray getTags (int row) const;
    const std::string& getTagSearchText (int row) const  { return tagSearch.at (row); }

    void setFavourite (const std::vector<int>& rows, bool);
    void setCategory (const std::vector<int>& rows, int categoryOrMinusOne);
    void setTags (const std::vector<int>& rows, const juce::StringArray&);

    void saveNow();

private:
    using UserMap = std::map<juce::String, UserData>;
    enum Flags : juce::uint8 { favouriteFlag = 1, manualCategoryFlag = 2, tagsFlag = 4 };

    struct UserFile
    {
        juce::StringArray roots;
        UserMap users;
        bool valid = false;
    };

    // Thread de scan
    void run() override;
    void load();
    void rebuild();
    bool listFolders (Catalog&, std::vector<Meta>&, const juce::String& root, juce::uint32 rootIndex);
    void analyse();
    Meta analyseFile (const Catalog&, int row, Meta) const;
    void publish();
    void saveIndex();
    bool cancelled() const                               { return threadShouldExit() || rebuildRequested.load(); }

    // Thread message
    void handleAsyncUpdate() override;
    void timerCallback() override;
    void applyUserData (int row, const UserData&);
    void edit (const std::vector<int>& rows, const std::function<void (UserData&)>&);
    void markDirty();
    void requestRebuild (const juce::StringArray& rootsToRead);

    struct SaveJob
    {
        juce::StringArray roots;
        bool rootsEdited = false;
        UserMap users;
        std::set<juce::String> touched;
    };

    SaveJob makeSaveJob() const;
    void save (SaveJob);
    UserFile readUserFile() const;

    const juce::File file, indexFile;
    mutable juce::AudioFormatManager formats;            // en lecture seule après le constructeur

    mutable juce::CriticalSection lock;                  // protège les 4 champs suivants
    juce::StringArray roots, rootsToList;
    std::unique_ptr<Index> published;
    std::unique_ptr<UserMap> loadedUsers;

    std::atomic<bool> rebuildRequested { false }, loadFinished { false }, saveFailed { false };
    std::atomic<State> state { State::idle };
    std::atomic<int> done { 0 }, total { 0 };
    std::atomic<juce::uint32> startTime { 0 };

    // Thread de scan uniquement
    Index work;
    bool workUnsaved = false;

    // Thread message uniquement
    bool loaded = false, dirty = false, rootsEdited = false;
    Index index;
    UserMap users;
    std::set<juce::String> touched;                      // chemins modifiés depuis l'ouverture
    std::vector<juce::uint8> flags;
    std::vector<Category> categories;
    std::unordered_map<int, std::string> tagSearch;
    int catalogVersion = 0, metaVersion = 0, unreadable = 0;

    juce::CriticalSection saveLock;
    juce::ThreadPool savePool { 1 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Library)
};
