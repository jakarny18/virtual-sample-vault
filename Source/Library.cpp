#include "Library.h"
#include "NameParser.h"
#include <algorithm>

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX          // sinon windows.h casse std::min et std::max
 #endif
 #include <windows.h>
#endif

namespace
{
    constexpr int publishIntervalMs = 1000, indexSaveIntervalMs = 60000;

    bool isAudioFile (const juce::String& name)
    {
        if (name.startsWith ("._"))                      // fichiers fantômes de macOS
            return false;

        for (const auto* extension : { ".wav", ".mp3", ".aif", ".aiff", ".flac" })
            if (name.endsWithIgnoreCase (extension))
                return true;

        return false;
    }

    bool isIgnoredFolder (const juce::String& name)
    {
        return name.startsWithChar ('.') || name == "__MACOSX" || name.equalsIgnoreCase ("$RECYCLE.BIN")
                || name.equalsIgnoreCase ("System Volume Information");
    }

    // OneDrive, Dropbox... : ouvrir un fichier « en ligne seulement » le téléchargerait.
    // Sur 500 Go, un scan remplirait le disque : on ne touche pas à ces fichiers.
    bool isOnlineOnly (const juce::File& f)
    {
       #if JUCE_WINDOWS
        constexpr DWORD offline = 0x00001000, recallOnOpen = 0x00040000, recallOnDataAccess = 0x00400000;
        const DWORD attributes = ::GetFileAttributesW (f.getFullPathName().toWideCharPointer());
        return attributes != INVALID_FILE_ATTRIBUTES
                && (attributes & (offline | recallOnOpen | recallOnDataAccess)) != 0;
       #else
        juce::ignoreUnused (f);
        return false;
       #endif
    }

    // Tempo inscrit dans le fichier par l'éditeur de la banque (ACID ou Apple Loops).
    // Retenu seulement s'il est cohérent avec la durée : beaucoup d'outils écrivent 120 par défaut.
    double tempoFromMetadata (const juce::StringPairArray& metadata, double duration)
    {
        if (metadata[juce::WavAudioFormat::acidOneShot].getIntValue() != 0
             || metadata[juce::AiffAudioFormat::appleOneShot].getIntValue() != 0)
            return 0.0;

        double beats = metadata[juce::WavAudioFormat::acidBeats].getDoubleValue();
        double tempo = metadata[juce::WavAudioFormat::acidTempo].getDoubleValue();

        if (beats <= 0.0)
        {
            beats = metadata[juce::AiffAudioFormat::appleBeats].getDoubleValue();
            tempo = 0.0;
        }

        if (beats < 1.0 || duration <= 0.0)
            return 0.0;

        const double fromLength = beats * 60.0 / duration;

        if (tempo <= 0.0)
            tempo = std::round (fromLength * 10.0) / 10.0;

        return tempo >= 40.0 && tempo <= 260.0 && std::abs (fromLength / tempo - 1.0) < 0.03 ? tempo : 0.0;
    }
}

juce::File Library::getDefaultFile()
{
    // Sous Windows, userApplicationDataDirectory correspond à %APPDATA%.
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
              .getChildFile ("VirtualSampleVault").getChildFile ("library.json");
}

Library::Library() : Library (getDefaultFile()) {}

Library::Library (const juce::File& jsonFile)
    : juce::Thread ("VSV scanner"), file (jsonFile), indexFile (jsonFile.getSiblingFile ("index.bin"))
{
    registerReadableFormats (formats);
}

Library::~Library()
{
    stopTimer();
    signalThreadShouldExit();
    notify();
    stopThread (20000);
    cancelPendingUpdate();

    if (dirty)
        saveNow();

    savePool.removeAllJobs (false, 20000);
}

//==============================================================================
// Thread de scan
//==============================================================================
void Library::run()
{
    load();

    while (! threadShouldExit())
    {
        if (rebuildRequested.load())
            rebuild();
        else if (std::any_of (work.meta.begin(), work.meta.end(), [] (const Meta& m) { return m.state == Meta::pending; }))
            analyse();
        else
            wait (-1);
    }

    if (workUnsaved)
        saveIndex();
}

void Library::load()
{
    auto userFile = readUserFile();

    // Fichier illisible : on en garde une copie avant de repartir de zéro.
    if (! userFile.valid && file.existsAsFile())
        file.copyFileTo (file.withFileExtension ("json.bak"));

    if (auto cached = IndexFile::load (indexFile))
        work = std::move (*cached);

    // Si library.json est abîmé, le cache connaît encore la liste des dossiers.
    if (! userFile.valid && file.existsAsFile())
        for (const auto& r : work.catalog->roots)
            userFile.roots.add (juce::String::fromUTF8 (r.c_str()));

    // Dossiers sans cache (premier lancement après une mise à jour, index.bin effacé...) : à relire.
    juce::StringArray cachedRoots;
    for (const auto& r : work.catalog->roots)
        cachedRoots.add (juce::String::fromUTF8 (r.c_str()));

    {
        const juce::ScopedLock sl (lock);
        roots = userFile.roots;
        loadedUsers = std::make_unique<UserMap> (std::move (userFile.users));

        for (const auto& r : roots)
            if (! cachedRoots.contains (r))
                rootsToList.add (r);

        if (cachedRoots != roots)
            rebuildRequested = true;
        else
            published = std::make_unique<Index> (work);

        loadFinished = true;
    }

    state = State::idle;
    triggerAsyncUpdate();
}

void Library::publish()
{
    {
        const juce::ScopedLock sl (lock);

        if (rebuildRequested.load())
            return;                      // liste déjà périmée ; elle servira de base à la suivante

        published = std::make_unique<Index> (work);
    }

    triggerAsyncUpdate();
}

void Library::saveIndex()
{
    juce::InterProcessLock processLock ("VirtualSampleVault_index");
    const juce::InterProcessLock::ScopedLockType pl (processLock);

    if (IndexFile::save (indexFile, work))
        workUnsaved = false;
    else
        saveFailed = true;
}

void Library::rebuild()
{
    juce::StringArray allRoots, toList;

    {
        const juce::ScopedLock sl (lock);
        allRoots = roots;
        toList = std::exchange (rootsToList, {});
        rebuildRequested = false;
    }

    done = 0;
    total = 0;
    startTime = juce::Time::getMillisecondCounter();
    state = State::listing;
    const juce::ScopeGuard backToIdle { [this] { state = State::idle; } };

    const auto previous = work.catalog;
    auto catalog = std::make_shared<Catalog>();
    std::vector<Meta> meta;
    meta.reserve (work.meta.size());

    for (const auto& root : allRoots)
    {
        const auto rootIndex = catalog->addRoot (root);

        // Un dossier indisponible (disque débranché) garde ce que l'on savait de lui.
        if (toList.contains (root) && juce::File (root).isDirectory())
        {
            if (! listFolders (*catalog, meta, root, rootIndex))
            {
                const juce::ScopedLock sl (lock);
                for (const auto& r : toList)
                    rootsToList.addIfNotAlreadyThere (r);
                return;
            }
        }
        else
        {
            for (const auto& folder : previous->folders)
            {
                if (previous->roots[folder.root] != root.toStdString())
                    continue;

                catalog->addFolder (juce::String::fromUTF8 (folder.path.c_str()), rootIndex);

                for (auto row = folder.firstRow; row < folder.firstRow + folder.count; ++row)
                {
                    const auto& f = previous->files[row];
                    catalog->addFile (previous->fileName ((int) row), f.size, f.modified);
                    meta.push_back (work.meta[row]);
                }
            }
        }
    }

    catalog->finish();

    if (! catalog->sameFilesAs (*previous))
    {
        work.catalog = std::move (catalog);     // sinon on garde l'ancien : l'interface n'a rien à refaire
        workUnsaved = true;
    }

    work.meta = std::move (meta);
    publish();

    if (workUnsaved)
        saveIndex();
}

// Parcourt un dossier racine. Renvoie false si le scan a été interrompu.
bool Library::listFolders (Catalog& catalog, std::vector<Meta>& meta, const juce::String& root, juce::uint32 rootIndex)
{
    struct Pending
    {
        juce::File folder;
        int category;                           // devinée d'après les dossiers au-dessus
        int depth;
    };

    struct Found
    {
        std::string name;
        juce::int64 size, modified;
    };

    std::vector<Pending> stack { { juce::File (root), -1, 0 } };
    std::set<juce::String> visitedLinks;
    std::vector<Found> found;
    std::vector<juce::File> subfolders;

    while (! stack.empty())
    {
        const auto current = std::move (stack.back());
        stack.pop_back();
        found.clear();
        subfolders.clear();

        // Un lien qui pointe vers un dossier déjà vu, ou vers un parent, tournerait en rond.
        if (current.folder.isSymbolicLink())
        {
            const auto target = current.folder.getLinkedTarget();

            if (current.folder.isAChildOf (target) || ! visitedLinks.insert (target.getFullPathName()).second)
                continue;
        }

        for (const auto& item : juce::RangedDirectoryIterator (current.folder, false, "*", juce::File::findFilesAndDirectories))
        {
            if (cancelled())
                return false;

            const auto f = item.getFile();
            const auto name = f.getFileName();

            if (item.isDirectory())
            {
                if (! isIgnoredFolder (name) && current.depth < 60)
                    subfolders.push_back (f);
            }
            else if (isAudioFile (name))
            {
                found.push_back ({ name.toStdString(), item.getFileSize(), item.getModificationTime().toMilliseconds() });
            }
        }

        const auto own = NameParser::guessCategory (current.folder.getFileName().toStdString());
        const int folderCategory = own >= 0 ? own : current.category;

        if (! found.empty())
        {
            // Même ordre à chaque scan : l'ancienne liste et la nouvelle s'avancent en parallèle.
            std::sort (found.begin(), found.end(), [] (const Found& a, const Found& b) { return a.name < b.name; });

            const auto path = current.folder.getFullPathName();
            catalog.addFolder (path, rootIndex);

            const auto* old = work.catalog->findFolder (path.toStdString());
            auto oldRow = old != nullptr ? old->firstRow : 0u;
            const auto oldEnd = old != nullptr ? oldRow + old->count : 0u;

            for (const auto& f : found)
            {
                catalog.addFile (f.name, f.size, f.modified);

                while (oldRow < oldEnd && work.catalog->fileName ((int) oldRow) < f.name)
                    ++oldRow;

                if (oldRow < oldEnd && work.catalog->fileName ((int) oldRow) == f.name
                     && work.meta[oldRow].state == Meta::ready
                     && work.catalog->files[oldRow].size == f.size && work.catalog->files[oldRow].modified == f.modified)
                {
                    meta.push_back (work.meta[oldRow]);
                    continue;
                }

                Meta m;
                const auto stem = std::string_view (f.name).substr (0, f.name.rfind ('.'));
                const int guess = NameParser::guessCategory (stem);
                m.category = guess >= 0 ? (Category) guess
                           : folderCategory >= 0 ? (Category) folderCategory : Category::other;
                meta.push_back (m);
            }

            total += (int) found.size();
        }

        std::sort (subfolders.begin(), subfolders.end(),
                   [] (const juce::File& a, const juce::File& b) { return b.getFileName() < a.getFileName(); });

        for (auto& f : subfolders)
            stack.push_back ({ std::move (f), folderCategory, current.depth + 1 });
    }

    return true;
}

//==============================================================================
Meta Library::analyseFile (const Catalog& catalog, int row, Meta m) const
{
    m.state = Meta::unreadable;
    const auto name = catalog.fileName (row);
    const auto f = juce::File::createFileWithoutCheckingPath (catalog.path (row));

    if (isOnlineOnly (f))
        return m;

    const auto reader = openReadOnly (formats, f, 8192);

    if (reader == nullptr || reader->sampleRate <= 0.0 || reader->lengthInSamples <= 0 || reader->numChannels == 0)
        return m;

    const double duration = (double) reader->lengthInSamples / reader->sampleRate;
    const auto music = NameParser::parseMusic (name.substr (0, name.size() - catalog.files[(size_t) row].extensionSize), duration);

    m.state = Meta::ready;
    m.duration = (float) duration;
    m.sampleRate = (juce::uint32) reader->sampleRate;
    m.key = music.key;
    m.bpm = (float) music.bpm;

    if (m.bpm <= 0.0f && m.isLoop())
        m.bpm = (float) tempoFromMetadata (reader->metadataValues, duration);

    return m;
}

void Library::analyse()
{
    std::vector<int> rows;
    for (size_t i = 0; i < work.meta.size(); ++i)
        if (work.meta[i].state == Meta::pending)
            rows.push_back ((int) i);

    done = 0;
    total = (int) rows.size();
    startTime = juce::Time::getMillisecondCounter();
    state = State::analysing;
    const juce::ScopeGuard backToIdle { [this] { state = State::idle; } };

    using Batch = std::vector<std::pair<int, Meta>>;
    std::atomic<size_t> next { 0 };
    std::atomic<bool> stop { false };
    std::atomic<int> active { 0 };
    juce::CriticalSection resultLock;
    std::vector<Batch> results;
    juce::WaitableEvent ready;

    // Les ouvriers ne touchent jamais à work.meta : ils rendent des lots, appliqués ici.
    const auto worker = [&]
    {
        constexpr size_t batchSize = 32;

        while (! stop.load())
        {
            const auto start = next.fetch_add (batchSize);
            if (start >= rows.size())
                break;

            Batch batch;
            batch.reserve (batchSize);

            for (auto i = start; i < std::min (start + batchSize, rows.size()) && ! stop.load(); ++i)
                batch.emplace_back (rows[i], analyseFile (*work.catalog, rows[i], work.meta[(size_t) rows[i]]));

            {
                const juce::ScopedLock sl (resultLock);
                results.push_back (std::move (batch));
            }
            ready.signal();
        }

        --active;
        ready.signal();
    };

    struct Worker : juce::Thread
    {
        explicit Worker (std::function<void()> f) : juce::Thread ("VSV analyser"), job (std::move (f)) {}
        void run() override { job(); }
        std::function<void()> job;
    };

    // La moitié des cœurs, en priorité basse : Live reste prioritaire.
    const int numWorkers = juce::jlimit (1, 6, juce::SystemStats::getNumCpus() / 2);
    std::vector<std::unique_ptr<Worker>> workers;
    active = numWorkers;

    // work.meta est lu par les ouvriers : les résultats attendent dans une copie.
    auto updated = work.meta;

    for (int i = 0; i < numWorkers; ++i)
    {
        workers.push_back (std::make_unique<Worker> (worker));

        if (! workers.back()->startThread (juce::Thread::Priority::low))
            --active;
    }

    auto lastPublish = juce::Time::getMillisecondCounter(), lastSave = lastPublish;

    const auto collect = [&]
    {
        std::vector<Batch> batches;
        {
            const juce::ScopedLock sl (resultLock);
            batches.swap (results);
        }

        for (const auto& batch : batches)
        {
            for (const auto& [row, m] : batch)
                updated[(size_t) row] = m;
            done += (int) batch.size();
            workUnsaved = true;
        }
    };

    const auto send = [&]
    {
        {
            const juce::ScopedLock sl (lock);
            if (rebuildRequested.load())
                return;
            published = std::make_unique<Index>();
            published->catalog = work.catalog;
            published->meta = updated;
        }
        triggerAsyncUpdate();
    };

    while (active.load() > 0)
    {
        ready.wait (50);
        collect();

        if (cancelled())
            stop = true;

        const auto now = juce::Time::getMillisecondCounter();

        if (now - lastPublish > (juce::uint32) publishIntervalMs)
        {
            send();
            lastPublish = now;
        }

        // Une coupure de courant ne fait jamais perdre plus d'une minute d'analyse.
        if (now - lastSave > (juce::uint32) indexSaveIntervalMs)
        {
            juce::InterProcessLock processLock ("VirtualSampleVault_index");
            const juce::InterProcessLock::ScopedLockType pl (processLock);
            Index snapshot;
            snapshot.catalog = work.catalog;
            snapshot.meta = updated;
            IndexFile::save (indexFile, snapshot);
            lastSave = juce::Time::getMillisecondCounter();
        }
    }

    for (auto& w : workers)
        w->stopThread (-1);

    collect();
    work.meta = std::move (updated);
    publish();

    if (workUnsaved && ! cancelled())
        saveIndex();
}

//==============================================================================
// Thread message
//==============================================================================
void Library::ensureLoaded()
{
    if (loaded || isThreadRunning())
        return;

    state = State::loading;
    startThread (juce::Thread::Priority::low);
}

juce::StringArray Library::getRoots() const
{
    const juce::ScopedLock sl (lock);
    return roots;
}

void Library::requestRebuild (const juce::StringArray& rootsToRead)
{
    {
        const juce::ScopedLock sl (lock);
        for (const auto& r : rootsToRead)
            rootsToList.addIfNotAlreadyThere (r);
        rebuildRequested = true;
    }
    notify();
}

int Library::addRoots (const juce::Array<juce::File>& folders)
{
    if (! loaded)
        return 0;

    juce::StringArray added;

    {
        const juce::ScopedLock sl (lock);

        for (const auto& folder : folders)
        {
            if (! folder.isDirectory())
                continue;

            const bool covered = std::any_of (roots.begin(), roots.end(), [&] (const juce::String& r)
            {
                return folder == juce::File (r) || folder.isAChildOf (juce::File (r));
            });

            if (covered)
                continue;

            // Un nouveau dossier parent remplace ses sous-dossiers déjà suivis.
            for (int i = roots.size(); --i >= 0;)
                if (juce::File (roots[i]).isAChildOf (folder))
                    roots.remove (i);

            roots.add (folder.getFullPathName());
            added.add (folder.getFullPathName());
        }
    }

    if (! added.isEmpty())
    {
        rootsEdited = true;
        markDirty();
        requestRebuild (added);
        sendChangeMessage();
    }

    return added.size();
}

void Library::removeRoot (const juce::String& root)
{
    {
        const juce::ScopedLock sl (lock);

        if (! roots.contains (root))
            return;

        roots.removeString (root);
        rootsToList.removeString (root);
    }

    // Seul l'index oublie ces fichiers ; favoris et tags restent dans users.
    rootsEdited = true;
    markDirty();
    requestRebuild ({});
    sendChangeMessage();
}

void Library::rescan()
{
    if (loaded)
        requestRebuild (getRoots());
}

Library::Status Library::getStatus() const
{
    return { state.load(), done.load(), total.load(), startTime.load() };
}

juce::StringArray Library::getTags (int row) const
{
    if (! hasTags (row))
        return {};

    const auto it = users.find (index.catalog->path (row));
    return it != users.end() ? it->second.tags : juce::StringArray();
}

void Library::handleAsyncUpdate()
{
    std::unique_ptr<Index> fresh;

    {
        const juce::ScopedLock sl (lock);

        if (loadedUsers != nullptr)
        {
            users = std::move (*loadedUsers);
            loadedUsers.reset();
        }

        fresh = std::move (published);
    }

    loaded = loadFinished.load();

    if (fresh != nullptr)
    {
        const bool newCatalog = fresh->catalog != index.catalog;
        index = std::move (*fresh);
        ++metaVersion;
        unreadable = (int) std::count_if (index.meta.begin(), index.meta.end(),
                                          [] (const Meta& m) { return m.state == Meta::unreadable; });

        if (newCatalog || flags.size() != index.meta.size())
        {
            ++catalogVersion;
            flags.assign (index.meta.size(), 0);
            categories.resize (index.meta.size());
            tagSearch.clear();

            for (size_t i = 0; i < index.meta.size(); ++i)
                categories[i] = index.meta[i].category;

            // Coût proportionnel aux fichiers annotés, pas à la taille de la bibliothèque.
            for (const auto& [path, data] : users)
                if (const int row = index.catalog->find (path); row >= 0)
                    applyUserData (row, data);
        }
    }

    sendChangeMessage();
}

void Library::applyUserData (int row, const UserData& data)
{
    const auto i = (size_t) row;
    flags[i] = (juce::uint8) ((data.favourite ? favouriteFlag : 0) | (data.category >= 0 ? manualCategoryFlag : 0)
                                | (data.tags.isEmpty() ? 0 : tagsFlag));
    categories[i] = data.category >= 0 ? (Category) data.category : index.meta[i].category;

    if (data.tags.isEmpty())
        tagSearch.erase (row);
    else
        tagSearch[row] = foldText (data.tags.joinIntoString (" ").toStdString());
}

void Library::edit (const std::vector<int>& rows, const std::function<void (UserData&)>& change)
{
    for (int row : rows)
    {
        if (! juce::isPositiveAndBelow (row, size()))
            continue;

        const auto path = index.catalog->path (row);
        auto& data = users[path];
        change (data);
        applyUserData (row, data);
        touched.insert (path);

        if (data.isEmpty())
            users.erase (path);
    }

    markDirty();
    sendChangeMessage();
}

void Library::setFavourite (const std::vector<int>& rows, bool on)
{
    edit (rows, [on] (UserData& d) { d.favourite = on; });
}

void Library::setCategory (const std::vector<int>& rows, int category)
{
    edit (rows, [category] (UserData& d) { d.category = category; });
}

void Library::setTags (const std::vector<int>& rows, const juce::StringArray& tags)
{
    edit (rows, [&tags] (UserData& d) { d.tags = tags; });
}

//==============================================================================
// library.json
//==============================================================================
void Library::markDirty()
{
    dirty = true;
    startTimer (500);                // regroupe les modifications rapprochées
}

Library::SaveJob Library::makeSaveJob() const
{
    return { getRoots(), rootsEdited, users, touched };
}

void Library::timerCallback()
{
    stopTimer();

    if (std::exchange (dirty, false))
        savePool.addJob ([this, job = makeSaveJob()] { save (job); });
}

void Library::saveNow()
{
    stopTimer();
    dirty = false;
    savePool.removeAllJobs (false, 20000);
    save (makeSaveJob());
}

Library::UserFile Library::readUserFile() const
{
    UserFile result;

    if (! file.existsAsFile())
        return result;

    const auto json = juce::JSON::parse (file.loadFileAsString());

    if (! json.isObject())
        return result;

    result.valid = true;

    if (auto* list = json["roots"].getArray())
        for (const auto& r : *list)
            if (juce::File::isAbsolutePath (r.toString()))
                result.roots.addIfNotAlreadyThere (r.toString());

    if (auto* list = json["user"].getArray())
    {
        for (const auto& u : *list)
        {
            UserData d;
            d.favourite = u["favourite"];

            if (u.hasProperty ("category"))
                d.category = (int) categoryFromName (u["category"].toString());

            if (auto* tags = u["tags"].getArray())
                for (const auto& tag : *tags)
                    d.tags.add (tag.toString());

            if (! d.isEmpty())
                result.users[u["path"].toString()] = d;
        }
    }

    return result;
}

void Library::save (SaveJob job)
{
    const juce::ScopedLock sl (saveLock);
    juce::InterProcessLock processLock ("VirtualSampleVault_library");
    const juce::InterProcessLock::ScopedLockType pl (processLock);

    // Live et le Standalone peuvent être ouverts ensemble : on part de ce qui est
    // sur le disque et on n'y applique que ce qui a été modifié ici.
    auto onDisk = readUserFile();

    if (onDisk.valid)
    {
        for (const auto& path : job.touched)
        {
            if (const auto it = job.users.find (path); it != job.users.end())
                onDisk.users[path] = it->second;
            else
                onDisk.users.erase (path);
        }

        job.users = std::move (onDisk.users);

        if (! job.rootsEdited)
            job.roots = onDisk.roots;
    }

    juce::Array<juce::var> rootList, userList;
    for (const auto& r : job.roots)
        rootList.add (r);

    for (const auto& [path, data] : job.users)
    {
        auto o = std::make_unique<juce::DynamicObject>();
        o->setProperty ("path", path);
        o->setProperty ("favourite", data.favourite);

        if (data.category >= 0)
            o->setProperty ("category", categoryName ((Category) data.category));

        juce::Array<juce::var> tags;
        for (const auto& tag : data.tags)
            tags.add (tag);
        o->setProperty ("tags", tags);
        userList.add (juce::var (o.release()));
    }

    auto json = std::make_unique<juce::DynamicObject>();
    json->setProperty ("version", 2);
    json->setProperty ("roots", rootList);
    json->setProperty ("user", userList);

    // Écriture à côté puis remplacement : une coupure ne laisse jamais un JSON tronqué.
    file.getParentDirectory().createDirectory();
    juce::TemporaryFile temp (file);
    saveFailed = ! (temp.getFile().replaceWithText (juce::JSON::toString (juce::var (json.release())), false, false, "\n")
                      && temp.overwriteTargetFileWithTemporary());
}
