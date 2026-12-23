// Tests en console. Tout se passe dans un dossier temporaire, sauf si un
// dossier de samples est passé en argument (il est alors seulement lu).
//   VSVTests [--samples=dossier] [--screenshot=fichier.png] [--stress=nombre]
#include "PluginEditor.h"
#include "NameParser.h"
#include <juce_cryptography/juce_cryptography.h>
#include <iostream>
#include <thread>

static int failures = 0, checks = 0;

static void check (bool ok, const juce::String& what)
{
    ++checks;
    if (! ok)
    {
        ++failures;
        std::cout << "ECHEC : " << what << std::endl;
    }
}

template <typename F>
static bool waitFor (F condition, int ms = 20000)
{
    const auto end = juce::Time::getMillisecondCounter() + (juce::uint32) ms;
    while (juce::Time::getMillisecondCounter() < end)
    {
        if (condition())
            return true;
        juce::MessageManager::getInstance()->runDispatchLoopUntil (10);
    }
    return condition();
}

static void writeSine (const juce::File& f, double seconds, double rate = 44100.0, float hz = 440.0f,
                       const std::unordered_map<juce::String, juce::String>& metadata = {})
{
    f.getParentDirectory().createDirectory();
    std::unique_ptr<juce::AudioFormat> format;
    if (f.hasFileExtension ("flac"))      format = std::make_unique<juce::FlacAudioFormat>();
    else if (f.hasFileExtension ("aiff")) format = std::make_unique<juce::AiffAudioFormat>();
    else                                  format = std::make_unique<juce::WavAudioFormat>();

    juce::AudioBuffer<float> b (2, (int) (seconds * rate));
    for (int i = 0; i < b.getNumSamples(); ++i)
        for (int c = 0; c < 2; ++c)
            b.setSample (c, i, 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * hz * i / rate));

    std::unique_ptr<juce::OutputStream> out (f.createOutputStream());
    auto writer = format->createWriterFor (out, juce::AudioFormatWriterOptions()
                                                    .withSampleRate (rate).withNumChannels (2).withBitsPerSample (16)
                                                    .withMetadataValues (metadata));
    writer->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
}

// Empreinte complète d'une arborescence : chemins, contenu et dates.
static juce::String fingerprint (const juce::File& dir)
{
    juce::StringArray lines;
    for (const auto& f : dir.findChildFiles (juce::File::findFilesAndDirectories, true))
        lines.add (f.getFullPathName() + "|" + juce::String (f.getLastModificationTime().toMilliseconds())
                     + "|" + (f.isDirectory() ? juce::String() : juce::SHA256 (f).toHexString()));
    lines.sort (false);
    return lines.joinIntoString ("\n");
}

static int findRow (const Library& l, const juce::String& name)
{
    for (int i = 0; i < l.size(); ++i)
        if (l.getCatalog().displayName (i) == name)
            return i;
    return -1;
}

// Lisibles et analysés
static int numReady (const Library& l)
{
    int n = 0;
    for (int i = 0; i < l.size(); ++i)
        n += l.getMeta (i).state == Meta::ready;
    return n;
}

static bool settled (const Library& l)
{
    for (int i = 0; i < l.size(); ++i)
        if (l.getMeta (i).state == Meta::pending)
            return false;
    return l.isLoaded() && l.getStatus().state == Library::State::idle;
}

static bool favourite (const Library& l, const juce::String& name)
{
    const int row = findRow (l, name);
    return row >= 0 && l.isFavourite (row);
}

static void rescanAndWait (Library& l)
{
    const int version = l.getMetaVersion();
    l.rescan();
    check (waitFor ([&] { return l.getMetaVersion() != version && settled (l); }), "rescan termine");
}

template <typename T>
static T* findChild (juce::Component& c)
{
    for (auto* child : c.getChildren())
    {
        if (auto* t = dynamic_cast<T*> (child)) return t;
        if (auto* t = findChild<T> (*child))    return t;
    }
    return nullptr;
}

//==============================================================================
static void testParser()
{
    struct Case { const char* name; const char* folder; double duration; double bpm; const char* key; Category category; };

    const Case cases[]
    {
        { "Kick_01", "Drums", 0.4, 0, "", Category::kick },
        { "808 Kick Hard", "", 0.6, 0, "", Category::kick },
        { "TR808_OpenHat01", "", 0.3, 0, "", Category::hat },
        { "808_F#", "", 1.8, 0, "F#", Category::bass },
        { "Clap 909", "", 0.3, 0, "", Category::clap },
        { "SnareRoll_140bpm", "", 3.4, 140, "", Category::snare },
        { "CH 02", "Hats", 0.1, 0, "", Category::hat },
        { "02", "Hi-Hats", 0.1, 0, "", Category::hat },
        { "Bass_Loop_128_Am", "", 7.5, 128, "Am", Category::bass },
        { "Synth Lead 174.5 BPM C#min", "", 11.0, 174.5, "C#m", Category::synth },
        { "BPM_90_Vocal_Chop_G", "", 5.3, 90, "", Category::vocal },
        { "120_C_Pad", "", 8.0, 120, "C", Category::synth },
        { "Pad A minor 100", "", 9.64, 100, "Am", Category::synth },
        { "Riser_Bb_maj", "", 6.0, 0, "Bb", Category::fx },
        { "Kick_A", "", 0.4, 0, "", Category::kick },
        { "Drum_Loop_101", "", 5.2, 0, "", Category::perc },
        { "Shaker_120", "", 0.2, 0, "", Category::perc },
        { "Bride of FM", "", 0.2, 0, "", Category::other },
        { "Sharp Thing", "Misc", 0.2, 0, "", Category::other },
        { "Chat perdu", "", 0.2, 0, "", Category::other },
        { "Reese_Dmin_170bpm", "", 5.6, 170, "Dm", Category::bass },
        { "2024 texture", "", 12.0, 0, "", Category::fx },
    };

    for (const auto& c : cases)
    {
        const auto m = NameParser::parseMusic (c.name, c.duration);
        int guess = NameParser::guessCategory (c.name);
        if (guess < 0) guess = NameParser::guessCategory (c.folder);
        const auto category = guess < 0 ? Category::other : (Category) guess;
        check (std::abs (m.bpm - c.bpm) < 0.01, juce::String (c.name) + " : BPM = " + juce::String (m.bpm));
        check (Key::name (m.key) == c.key, juce::String (c.name) + " : tonalite = '" + Key::name (m.key) + "'");
        check (category == c.category, juce::String (c.name) + " : categorie = " + categoryName (category));
    }

    check (foldText ("ÉTÉ à Łódź") == "ete a lodz", "accents ignores");
    check (foldText ("e\xcc\x81te\xcc\x81") == "ete", "accents decomposes (macOS)");
    check (compareNatural ("kick 2", "kick 10") < 0 && compareNatural ("kick 02", "kick 2") == 0, "ordre naturel");
}

static void testLibrary (const juce::File& work)
{
    const auto samples = work.getChildFile ("Mes samples"), second = work.getChildFile ("Second");
    const auto json = work.getChildFile ("appdata").getChildFile ("library.json");

    writeSine (samples.getChildFile ("Kicks/Kick_01.wav"), 0.3);
    writeSine (samples.getChildFile ("Kicks/Kick_02.wav"), 0.3);
    writeSine (samples.getChildFile (utf8 ("Été/Été à la plage.wav")), 0.5);
    writeSine (samples.getChildFile ("Loops/Bass_Loop_120_Am.flac"), 4.0, 48000.0);
    writeSine (samples.getChildFile ("Loops/Synth.aiff"), 2.5);
    writeSine (samples.getChildFile ("Loops/Boucle acid.wav"), 5.0, 44100.0, 440.0f,
               { { juce::WavAudioFormat::acidBeats, "8" }, { juce::WavAudioFormat::acidTempo, "96" },
                 { juce::WavAudioFormat::acidNumerator, "4" }, { juce::WavAudioFormat::acidDenominator, "4" } });
    samples.getChildFile ("casse.wav").replaceWithText ("ceci n'est pas un wav");
    samples.getChildFile ("notes.txt").replaceWithText ("ignore");
    writeSine (second.getChildFile ("Clap.wav"), 0.2);

    const auto before = fingerprint (samples) + fingerprint (second);

    {
        Library l (json);
        l.ensureLoaded();
        check (waitFor ([&] { return l.isLoaded(); }), "chargement a vide");
        check (l.addRoots ({ samples, second }) == 2, "ajout de deux dossiers");
        check (l.addRoots ({ samples.getChildFile ("Kicks") }) == 0, "sous-dossier deja couvert");
        check (waitFor ([&] { return numReady (l) == 7 && settled (l); }), "7 samples trouves");
        check (l.getNumUnreadable() == 1, "fichier corrompu compte comme illisible");

        const int bass = findRow (l, "Bass_Loop_120_Am");
        check (bass >= 0, "flac indexe");
        const auto& e = l.getMeta (bass);
        check (juce::exactlyEqual (e.bpm, 120.0f) && Key::name (e.key) == "Am" && e.isLoop() && e.sampleRate == 48000
                 && std::abs (e.duration - 4.0f) < 0.001f, "infos du flac");
        check (l.getMeta (findRow (l, "Synth")).isLoop(), "2.5 s pile = Loop");
        check (! l.getMeta (findRow (l, "Kick_01")).isLoop(), "0.3 s = One-Shot");
        check (juce::exactlyEqual (l.getMeta (findRow (l, "Boucle acid")).bpm, 96.0f), "tempo lu dans les metadonnees ACID");
        check (juce::exactlyEqual (l.getMeta (findRow (l, "Synth")).bpm, 0.0f), "pas de BPM invente");
        check (l.getCatalog().find (l.getCatalog().path (bass)) == bass, "recherche par chemin");
        check (findRow (l, utf8 ("Été à la plage")) >= 0, "accents");

        l.setFavourite ({ findRow (l, "Kick_01"), findRow (l, "Clap") }, true);
        l.setCategory ({ findRow (l, "Kick_01") }, (int) Category::perc);
        l.setTags ({ findRow (l, utf8 ("Été à la plage")) }, { utf8 ("été"), "chill" });

        rescanAndWait (l);
        check (favourite (l, "Kick_01") && l.getCategory (findRow (l, "Kick_01")) == Category::perc, "favori et categorie conserves apres rescan");
        check (l.getTags (findRow (l, utf8 ("Été à la plage"))).joinIntoString (",") == utf8 ("été,chill"), "tags conserves");

        // Recherche : accents, tags, dossiers, tonalité, plusieurs mots
        SampleView view (l);
        const auto count = [&] (const char* text)
        {
            Filter f;
            f.text = utf8 (text);
            view.setFilter (f);
            view.refresh();
            return (int) view.rows().size();
        };
        check (count ("ete plage") == 1 && count ("ÉTÉ") == 1, "recherche sans accents");
        check (count ("chill") == 1, "recherche par tag");
        check (count ("loops am") == 1, "recherche par dossier et tonalite");
        check (count ("02 kicks") == 1, "mots dans le desordre");
        check (count ("introuvable") == 0 && count ("") == 7, "recherche vide");
        view.setSort (SampleView::bpm, false);
        view.refresh();
        check (l.getMeta (view.rows()[0]).bpm > 100.0f && l.getMeta (view.rows()[1]).bpm > 90.0f
                 && l.getMeta (view.rows()[2]).bpm <= 0.0f, "tri par BPM, inconnus en bas");

        l.removeRoot (second.getFullPathName());
        check (waitFor ([&] { return findRow (l, "Clap") < 0; }) && numReady (l) == 6, "retrait d'un dossier");
        for (int i = 0; i < l.size(); ++i)
            check (juce::File (l.getCatalog().path (i)).existsAsFile(), "chemin valide : " + l.getCatalog().path (i));
    }

    check (before == fingerprint (samples) + fingerprint (second), "LECTURE SEULE : fichiers et dates inchanges");
    check (json.existsAsFile() && json.getSiblingFile ("index.bin").existsAsFile(), "library.json et index.bin ecrits");

    // Réouverture, dossier remis, fichiers ajoutés / retirés par l'utilisateur.
    {
        Library l (json);
        l.ensureLoaded();
        check (waitFor ([&] { return l.isLoaded(); }) && numReady (l) == 6, "relecture sans rescan");
        check (favourite (l, "Kick_01"), "favori relu");
        l.addRoots ({ second });
        check (waitFor ([&] { return numReady (l) == 7 && settled (l); }), "dossier remis");
        check (favourite (l, "Clap"), "favori retrouve apres retrait puis ajout du dossier");

        writeSine (samples.getChildFile ("Kicks/Kick_03.wav"), 0.3);
        samples.getChildFile ("Kicks/Kick_02.wav").deleteFile();
        rescanAndWait (l);
        check (findRow (l, "Kick_03") >= 0 && findRow (l, "Kick_02") < 0, "rescan : ajout et disparition");

        // Disque débranché
        const auto away = work.getChildFile ("Second_debranche");
        second.moveFileTo (away);
        rescanAndWait (l);
        check (findRow (l, "Clap") >= 0, "dossier indisponible : index conserve");
        away.moveFileTo (second);
    }

    // Deux applications ouvertes en même temps : aucune n'efface les favoris de l'autre.
    {
        Library a (json), b (json);
        a.ensureLoaded();
        b.ensureLoaded();
        waitFor ([&] { return a.isLoaded() && b.isLoaded(); });
        a.setFavourite ({ findRow (a, "Kick_03") }, true);
        a.saveNow();
        juce::Thread::sleep (20);
        b.setFavourite ({ findRow (b, "Synth") }, true);
        b.saveNow();
    }
    {
        Library l (json);
        l.ensureLoaded();
        waitFor ([&] { return l.isLoaded(); });
        check (favourite (l, "Kick_03") && favourite (l, "Synth"),
               "favoris fusionnes entre deux applications");
    }

    // Index abîmé, à n'importe quel endroit : reconstruit tout seul, favoris intacts.
    const auto indexFile = json.getSiblingFile ("index.bin");
    juce::MemoryBlock good;
    indexFile.loadFileAsData (good);
    for (const double position : { 0.0, 0.3, 0.7, 1.0, 2.0 })
    {
        auto bad = good;
        if (position > 1.0) bad.setSize (good.getSize() / 2);
        else                bad[(size_t) (position * (double) (good.getSize() - 1))] ^= 0x55;
        indexFile.replaceWithData (bad.getData(), bad.getSize());
        check (IndexFile::load (indexFile) == nullptr, "index abime refuse");
    }
    {
        Library l (json);
        l.ensureLoaded();
        check (waitFor ([&] { return numReady (l) == 7 && settled (l); }) && favourite (l, "Kick_01"), "index abime : reconstruit");
    }

    // Analyse interrompue : elle reprend au lancement suivant, sans nouvel inventaire.
    {
        auto partial = IndexFile::load (indexFile);
        for (auto& m : partial->meta)
            m.state = Meta::pending;
        IndexFile::save (indexFile, *partial);
        Library l (json);
        l.ensureLoaded();
        check (waitFor ([&] { return numReady (l) == 7 && settled (l); }), "reprise de l'analyse");
    }

    json.replaceWithText ("{ tronque");
    {
        Library l (json);
        l.ensureLoaded();
        check (waitFor ([&] { return l.isLoaded() && l.size() > 0; }), "JSON casse : dossiers retrouves grace a l'index");
        check (json.withFileExtension ("json.bak").loadFileAsString() == "{ tronque", "JSON casse : copie de secours");
    }
}

static void testPreview (const juce::File& work)
{
    const auto file = work.getChildFile ("tone.wav");
    writeSine (file, 0.5, 48000.0, 1000.0f);

    PreviewEngine p;
    p.prepare (44100.0);
    juce::AudioBuffer<float> block (2, 512);
    const auto render = [&] (bool loop) { block.clear(); p.render (block, 1.0f, loop, {}); return block.getMagnitude (0, 512); };

    render (false);
    p.play ({ file.getFullPathName() });
    int tries = 0;
    while (render (false) < 0.01f && ++tries < 500)
        juce::Thread::sleep (2);
    check (p.isPlaying(), "la lecture demarre");

    // 48 kHz -> 44.1 kHz : la hauteur doit rester à 1000 Hz et la durée à 0.5 s.
    int blocks = 1, crossings = 0;
    float last = 0.0f, peak = 0.0f;
    while (p.isPlaying() && blocks < 200)
    {
        render (false);
        ++blocks;
        for (int i = 0; i < 512; ++i)
        {
            const float x = block.getSample (0, i);
            crossings += (last < 0.0f && x >= 0.0f);
            peak = juce::jmax (peak, std::abs (x));
            last = x;
        }
    }
    check (std::abs (blocks * 512 / 44100.0 - 0.5) < 0.03, "duree correcte apres conversion");
    check (std::abs (crossings - 488) < 8, "hauteur correcte apres conversion : " + juce::String (crossings));
    check (peak > 0.48f && peak < 0.52f, "niveau correct");

    p.play ({ file.getFullPathName() });
    for (int i = 0; i < 200; ++i)
        render (true);
    check (p.isPlaying(), "la boucle continue");
    p.stop();
    render (true);
    render (true);
    check (render (true) < 1.0e-6f && ! p.isPlaying(), "stop");

    p.play ({ work.getChildFile ("absent.wav").getFullPathName() });
    juce::String error;
    waitFor ([&] { error = p.takeError(); return error.isNotEmpty(); }, 3000);
    check (error.isNotEmpty(), "fichier absent signale");

    // Forme d'onde complète, puis départ au milieu
    p.play ({ file.getFullPathName(), 0.5f });
    check (waitFor ([&] { const auto w = p.getWaveform(); return w != nullptr && w->path == file.getFullPathName()
                                                                    && w->binsReady == Waveform::numBins; }, 3000), "forme d'onde");
    render (false);
    check (std::abs (p.getProgress() - 0.52f) < 0.02f, "depart au milieu");

    // Long fichier : le son arrive avant la fin du décodage.
    const auto longFile = work.getChildFile ("long.flac");
    writeSine (longFile, 170.0, 44100.0, 300.0f);
    p.stop();
    while (p.isPlaying()) render (false);
    const auto t0 = juce::Time::getMillisecondCounterHiRes();
    p.play ({ longFile.getFullPathName() });
    while (render (false) < 0.01f && juce::Time::getMillisecondCounterHiRes() - t0 < 5000.0) {}
    const auto latency = juce::Time::getMillisecondCounterHiRes() - t0;
    std::cout << "depart d'un fichier de 170 s : " << juce::String (latency, 1) << " ms" << std::endl;
    check (latency < 250.0, "depart immediat d'un long fichier");
    p.stop();

    // Tempo projet : boucle à 120 BPM de 8 temps, projet en lecture à d'autres tempos.
    const auto loopFile = work.getChildFile ("loop.wav");
    writeSine (loopFile, 4.0, 44100.0, 441.0f);
    for (const double hostBpm : { 90.0, 126.0, 60.0 })
    {
        PreviewEngine q;
        q.prepare (44100.0);
        q.play ({ loopFile.getFullPathName(), 0.0f, 120.0, true });
        PreviewEngine::HostState host;
        host.sync = host.playing = true;
        host.bpm = hostBpm;
        host.ppq = 5.0;
        waitFor ([&] { const auto w = q.getWaveform(); return w != nullptr && w->binsReady == Waveform::numBins; }, 3000);

        const double beats = hostBpm < 80.0 ? 4.0 : 8.0;      // 60 BPM = demi-tempo de 120
        double worst = 0.0;
        float jump = 0.0f, previous = 0.0f;
        for (int i = 0; i < 1500; ++i)
        {
            block.clear();
            q.render (block, 1.0f, true, host);
            host.ppq += 512.0 / 44100.0 * hostBpm / 60.0;
            const double expected = std::fmod (host.ppq, beats) / beats;
            const double drift = std::abs (expected - q.getProgress());
            worst = juce::jmax (worst, juce::jmin (drift, 1.0 - drift));
            for (int n = 0; n < 512; ++n)
            {
                jump = juce::jmax (jump, std::abs (block.getSample (0, n) - previous));
                previous = block.getSample (0, n);
            }
        }
        check (worst < 0.002, "calage sur le projet a " + juce::String (hostBpm) + " BPM, ecart " + juce::String (worst, 5));
        check (jump < 0.06f, "pas de clic, saut max " + juce::String (jump, 3));
    }

    // Changements frénétiques pendant que l'audio tourne.
    juce::StringArray many;
    for (int i = 0; i < 80; ++i)
    {
        const auto f = work.getChildFile ("many/s" + juce::String (i) + ".wav");
        writeSine (f, 0.1);
        many.add (f.getFullPathName());
    }
    std::atomic<bool> stop { false };
    std::thread audio ([&] { juce::AudioBuffer<float> b (2, 64); while (! stop) { b.clear(); p.render (b, 0.5f, true, {}); } });
    for (int i = 0; i < 4000; ++i)
    {
        p.play ({ many[(i * 7) % many.size()] });
        if (i % 5 == 0) p.prefetch ({ many[(i + 1) % many.size()], many[(i + 2) % many.size()] });
        if (i % 50 == 0) juce::Thread::sleep (1);
    }
    stop = true;
    audio.join();
    check (true, "changements rapides");
}

struct FakePlayHead : juce::AudioPlayHead
{
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo i;
        i.setBpm (126.0);
        return i;
    }
};

static void capture (juce::Component& c, const juce::File& base, const juce::String& suffix)
{
    if (base == juce::File())
        return;

    const auto out = base.getSiblingFile (base.getFileNameWithoutExtension() + "_" + suffix + ".png");
    out.deleteFile();
    juce::FileOutputStream stream (out);
    juce::PNGImageFormat().writeImageToStream (c.createComponentSnapshot (c.getLocalBounds(), true, 1.5f), stream);
}

static juce::MouseEvent mouseAt (juce::Component& c, juce::Point<float> at, juce::ModifierKeys mods)
{
    const auto now = juce::Time::getCurrentTime();
    return { juce::Desktop::getInstance().getMainMouseSource(), at, mods, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &c, &c, now, at, now, 1, false };
}

static void testPlugin (const juce::File& work, const juce::File& samples, const juce::File& screenshot)
{
    // Le plugin utilise sa vraie bibliothèque : on le lance seulement si elle n'existe pas déjà.
    if (Library::getDefaultFile().existsAsFile())
    {
        std::cout << "library.json existe deja : test de l'interface saute pour ne pas y toucher." << std::endl;
        return;
    }

    const auto demo = work.getChildFile ("demo");
    if (samples == juce::File())
    {
        writeSine (demo.getChildFile ("Kicks/Kick_01.wav"), 0.3);
        writeSine (demo.getChildFile ("Kicks/Kick_02.wav"), 0.3);
        writeSine (demo.getChildFile ("Loops/Bass_Loop_120_Am.wav"), 4.0);
    }
    const auto folder = samples == juce::File() ? demo : samples;
    const auto before = fingerprint (folder);

    {
        VaultProcessor processor;
        FakePlayHead host;
        processor.setPlayHead (&host);
        processor.prepareToPlay (44100.0, 512);
        std::unique_ptr<juce::AudioProcessorEditor> editorPtr (processor.createEditor());
        auto& editor = dynamic_cast<VaultEditor&> (*editorPtr);
        auto& library = *processor.library;
        check (waitFor ([&] { return library.isLoaded(); }), "editeur : bibliotheque chargee");
        const bool realWindow = juce::SystemStats::getEnvironmentVariable ("VSV_TEST_WINDOW", {}).isNotEmpty();
        if (realWindow)
            editor.addToDesktop (0);
        editor.setVisible (true);
        waitFor ([] { return false; }, 300);
        if (auto* peer = editor.getPeer())
            peer->grabFocus();
        waitFor ([] { return false; }, 150);
        capture (editor, screenshot, "vide");
        editor.filesDropped ({ folder.getFullPathName() }, 0, 0);
        check (waitFor ([&] { return library.size() > 0 && settled (library); }), "editeur : dossier depose et scanne");
        waitFor ([] { return false; }, 200);

        auto* table = findChild<juce::TableListBox> (editor);
        auto* model = table->getTableListBoxModel();
        check (model->getNumRows() == library.size() - library.getNumUnreadable(), "tableau rempli");

        juce::AudioBuffer<float> block (2, 512);
        juce::MidiBuffer midi;
        const auto audible = [&]
        {
            processor.processBlock (block, midi);
            return block.getMagnitude (0, 512) > 0.001f;
        };

        editor.keyPressed (juce::KeyPress (juce::KeyPress::downKey));
        check (waitFor (audible, 3000) && table->getSelectedRow() == 0, "premiere fleche = premier sample");
        processor.preview.stop();
        waitFor ([&] { return ! audible(); }, 1000);
        table->keyPressed (juce::KeyPress (juce::KeyPress::downKey));
        check (table->getSelectedRow() == 1, "fleche bas");
        check (waitFor (audible, 3000), "fleche bas = lecture");
        check (juce::exactlyEqual (processor.getHostBpm(), 126.0), "BPM de l'hote");

        // Clics : nom, étoile, catégorie, clic droit, forme d'onde
        const juce::ModifierKeys left (juce::ModifierKeys::leftButtonModifier), right (juce::ModifierKeys::rightButtonModifier);
        processor.preview.stop();
        waitFor ([&] { return ! audible(); }, 1000);
        model->cellClicked (0, SampleView::name, mouseAt (*table, {}, left));
        check (waitFor (audible, 3000), "clic sur le nom = lecture");
        model->cellClicked (0, SampleView::favourite, mouseAt (*table, {}, left));
        model->cellClicked (0, SampleView::favourite, mouseAt (*table, {}, left));
        check (library.getNumUnreadable() == 0 && ! library.isFavourite (0), "clic sur l'etoile");

        model->cellClicked (1, SampleView::category, mouseAt (*table, {}, left));
        waitFor ([] { return false; }, 300);
        capture (editor, screenshot, "categorie");
        check (juce::PopupMenu::dismissAllActiveMenus() || ! realWindow, "menu des categories ouvert");
        waitFor ([] { return false; }, 200);
        table->selectRangeOfRows (0, 2);
        model->cellClicked (1, SampleView::name, mouseAt (*table, {}, right));
        waitFor ([] { return false; }, 300);
        capture (editor, screenshot, "menu");
        check (juce::PopupMenu::dismissAllActiveMenus() || ! realWindow, "menu contextuel ouvert");
        waitFor ([] { return false; }, 200);

        auto* wave = findChild<PreviewBar> (editor);
        check (wave->getInfo().path.isNotEmpty(), "forme d'onde renseignee");
        const auto middle = wave->getLocalBounds().toFloat().getCentre().translated (0.0f, 15.0f);
        wave->mouseUp (mouseAt (*wave, middle, left));
        check (waitFor ([&] { audible(); return processor.preview.isPlaying() && processor.preview.getProgress() >= 0.49f; }, 3000),
               "clic au milieu de la forme d'onde");

        // Glisser : plusieurs fichiers, copie seule.
        table->deselectAllRows();
        table->selectRangeOfRows (0, 1);
        juce::StringArray files;
        bool canMove = true;
        const juce::DragAndDropTarget::SourceDetails details (SampleTable::dragId, table, {});
        check (editor.shouldDropFilesWhenDraggedExternally (details, files, canMove), "glisser accepte");
        check (files.size() == 2 && ! canMove, "glisser : 2 fichiers, deplacement interdit");

        const juce::DragAndDropTarget::SourceDetails fromWave (PreviewBar::dragId, table, {});
        files.clear();
        canMove = true;
        check (editor.shouldDropFilesWhenDraggedExternally (fromWave, files, canMove) && files.size() == 1 && ! canMove,
               "glisser depuis la forme d'onde");

        const auto favourites = [&] { int n = 0; for (int i = 0; i < library.size(); ++i) n += library.isFavourite (i); return n; };
        table->keyPressed (juce::KeyPress ('F'));
        check (favourites() == 2, "touche F = favori");
        table->keyPressed (juce::KeyPress ('F'));
        check (favourites() == 0, "touche F = retire");

        // Tri puis recherche : la sélection suit les fichiers.
        table->getHeader().setSortColumnId (SampleView::duration, false);
        waitFor ([] { return false; }, 100);
        files.clear();
        editor.shouldDropFilesWhenDraggedExternally (details, files, canMove);
        check (files.size() == 2, "selection conservee apres tri");

        auto* search = findChild<juce::TextEditor> (editor);
        search->setText ("kick");
        waitFor ([] { return false; }, 100);
        check (model->getNumRows() > 0 && model->getNumRows() < library.size(), "recherche instantanee");
        search->setText ("");
        waitFor ([] { return false; }, 100);

        juce::MemoryBlock state;
        processor.parameters.getParameter ("previewLoop")->setValueNotifyingHost (1.0f);
        processor.getStateInformation (state);
        processor.parameters.getParameter ("previewLoop")->setValueNotifyingHost (0.0f);
        processor.setStateInformation (state.getData(), (int) state.getSize());
        check (processor.parameters.getRawParameterValue ("previewLoop")->load() > 0.5f, "etat du plugin restaure");

        if (screenshot != juce::File())
        {
            table->getHeader().setSortColumnId (SampleView::name, true);
            library.setFavourite ({ 0, 3, 5, 8, 12 }, true);
            library.setTags ({ 2 }, { "sombre", "warehouse" });
            table->selectRow (juce::jmin (6, model->getNumRows() - 1));
            waitFor (audible, 1000);
            for (int i = 0; i < 180; ++i) audible();
            waitFor ([] { return false; }, 200);

            for (const auto& size : { juce::Point<int> (1140, 720), juce::Point<int> (860, 600) })
            {
                editor.setSize (size.x, size.y);
                waitFor ([] { return false; }, 100);
                capture (editor, screenshot, juce::String (size.x));
            }
        }
    }

    check (before == fingerprint (folder), "LECTURE SEULE apres usage complet du plugin");
    Library::getDefaultFile().getParentDirectory().deleteRecursively();   // créé par ce test
}

static void stress (const juce::File& work, int count)
{
    const auto dir = work.getChildFile ("stress");
    const char* words[] { "Kick", "Snare", "Bass", "Pad", "Vocal", "Texture", "Hat", "Synth" };
    juce::MemoryBlock tone;
    writeSine (work.getChildFile ("src.wav"), 0.02);
    work.getChildFile ("src.wav").loadFileAsData (tone);
    for (int i = 0; i < count; ++i)
    {
        const auto sub = dir.getChildFile ("Label " + juce::String (i / 5000)).getChildFile ("Pack " + juce::String (i / 100));
        if (i % 100 == 0) sub.createDirectory();
        juce::FileOutputStream out (sub.getChildFile (juce::String (words[(i * 7) % 8]) + "_" + juce::String (i) + "_Am_120.wav"));
        out.write (tone.getData(), tone.getSize());
    }

    const auto json = work.getChildFile ("data/library.json");
    const auto now = [] { return juce::Time::getMillisecondCounterHiRes(); };
    double worstTurn = 0.0;

    // Mesure aussi le plus long blocage du thread de l'interface.
    const auto pump = [&] (auto condition)
    {
        const auto end = now() + 580000.0;
        while (! condition() && now() < end)
        {
            const auto t = now();
            juce::MessageManager::getInstance()->runDispatchLoopUntil (1);
            worstTurn = juce::jmax (worstTurn, now() - t);
        }
    };
    const auto show = [] (const juce::String& what, double ms) { std::cout << what << " : " << juce::String (ms, 1) << " ms" << std::endl; };
    const auto finished = [] (Library& l) { return l.getStatus().state == Library::State::idle && settled (l); };
    {
        Library l (json);
        l.ensureLoaded();
        pump ([&] { return l.isLoaded(); });
        SampleTable table (l);
        struct Listener : juce::ChangeListener
        {
            explicit Listener (SampleTable& s) : t (s) {}
            void changeListenerCallback (juce::ChangeBroadcaster*) override { t.libraryChanged(); }
            SampleTable& t;
        } listener (table);
        l.addChangeListener (&listener);

        auto t = now();
        l.addRoots ({ dir });
        pump ([&] { return l.size() == count; });
        show ("samples visibles et ecoutables", now() - t);
        pump ([&] { return finished (l); });
        show ("analyse complete", now() - t);
        show ("plus long blocage de l'interface pendant le scan", worstTurn);

        t = now();
        const int version = l.getMetaVersion();
        l.rescan();
        pump ([&] { return l.getMetaVersion() != version && finished (l); });
        show ("rescan", now() - t);
        std::cout << "catalogue en memoire : " << (l.getCatalog().memoryUsage() + (size_t) l.size() * sizeof (Meta)) / 1048576 << " Mo" << std::endl;

        for (const char* text : { "k", "kick 12", "zzz" })
        {
            t = now();
            Filter f;
            f.text = text;
            table.setFilter (f);
            show (juce::String ("recherche \"") + text + "\" (" + juce::String (table.getView().rows().size()) + ")", now() - t);
        }
        for (const int column : { SampleView::name, SampleView::bpm, SampleView::folder, SampleView::duration })
        {
            SampleView v (l);
            v.setSort (column, false);
            t = now();
            v.refresh();
            show ("tri colonne " + juce::String (column), now() - t);
        }
        t = now();
        l.setFavourite ({ 1, 2, 3 }, true);
        l.saveNow();
        show ("favori + enregistrement", now() - t);
        l.removeChangeListener (&listener);
    }
    std::cout << "library.json " << json.getSize() / 1024 << " Ko, index.bin " << json.getSiblingFile ("index.bin").getSize() / 1024 << " Ko" << std::endl;
    Library l (json);
    const auto t = now();
    l.ensureLoaded();
    pump ([&] { return l.isLoaded(); });
    show ("ouverture", now() - t);
}

int main (int argc, char* argv[])
{
    const juce::ScopedJuceInitialiser_GUI gui;
    const juce::ArgumentList args (argc, argv);
    const auto work = juce::File::getSpecialLocation (juce::File::tempDirectory)
                          .getNonexistentChildFile ("vsv_tests", "");
    work.createDirectory();

    const auto fileArg = [&args] (const char* option)
    {
        const auto v = args.getValueForOption (option);
        return v.isEmpty() ? juce::File() : juce::File::getCurrentWorkingDirectory().getChildFile (v);
    };

    testParser();
    testLibrary (work);
    testPreview (work);
    testPlugin (work, fileArg ("--samples"), fileArg ("--screenshot"));

    if (const int n = args.getValueForOption ("--stress").getIntValue(); n > 0)
        stress (work, n);

    work.deleteRecursively();
    std::cout << checks - failures << " / " << checks << " verifications reussies" << std::endl;
    return failures == 0 ? 0 : 1;
}
