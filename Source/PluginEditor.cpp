#include "PluginEditor.h"

namespace
{
    constexpr int minWidth = 860, minHeight = 600, maxWidth = 3000, maxHeight = 2000;
    constexpr int headerHeight = 48, footerHeight = 132, maxFilesPerDrag = 1000;
}

void VaultEditor::StatusBar::set (const juce::String& newText, double newProgress, bool isError)
{
    if (text != newText || error != isError || ! juce::exactlyEqual (progress, newProgress) || juce::exactlyEqual (newProgress, -1.0))
    {
        text = newText;
        progress = newProgress;
        error = isError;
        repaint();
    }
}

void VaultEditor::StatusBar::paint (juce::Graphics& g)
{
    auto area = getLocalBounds();

    if (progress > -2.0)
    {
        const auto bar = area.removeFromLeft (120).toFloat().withSizeKeepingCentre (120.0f, 6.0f);
        area.removeFromLeft (10);
        g.setColour (Theme::line);
        g.fillRoundedRectangle (bar, 3.0f);
        g.setColour (Theme::accent);

        if (progress >= 0.0)
        {
            g.fillRoundedRectangle (bar.withWidth (juce::jmax (6.0f, bar.getWidth() * (float) progress)), 3.0f);
        }
        else
        {
            const auto phase = (float) (juce::Time::getMillisecondCounter() % 1400) / 1400.0f;
            const auto sweep = 0.5f - 0.5f * std::cos (phase * juce::MathConstants<float>::twoPi);
            g.fillRoundedRectangle (bar.withWidth (34.0f).translated (sweep * (bar.getWidth() - 34.0f), 0.0f), 3.0f);
        }
    }

    g.setColour (error ? Theme::danger : Theme::dim);
    g.setFont (Theme::font (14.0f));
    g.drawText (text, area, juce::Justification::centredLeft, true);
}

void VaultEditor::SearchBox::paintOverChildren (juce::Graphics& g)
{
    juce::TextEditor::paintOverChildren (g);
    const float cy = (float) getHeight() * 0.5f;
    g.setColour (hasKeyboardFocus (true) ? Theme::accent : Theme::dim);
    g.drawEllipse (11.0f, cy - 6.0f, 9.0f, 9.0f, 1.5f);
    g.drawLine (18.8f, cy + 1.9f, 22.5f, cy + 5.6f, 1.8f);
}

bool VaultEditor::SearchBox::keyPressed (const juce::KeyPress& key)
{
    if (key == juce::KeyPress::downKey && onDownKey)
    {
        onDownKey();
        return true;
    }

    return juce::TextEditor::keyPressed (key);
}

//==============================================================================
VaultEditor::VaultEditor (VaultProcessor& p)
    : juce::AudioProcessorEditor (p),
      processor (p),
      library (*p.library),
      table (library),
      previewBar (p.preview),
      volumeAttachment (p.parameters, "previewVolume", volume),
      loopAttachment (p.parameters, "previewLoop", loopButton),
      syncAttachment (p.parameters, "previewSync", syncButton)
{
    setLookAndFeel (&lookAndFeel);
    setOpaque (true);
    setWantsKeyboardFocus (true);           // à l'ouverture, les flèches vont au tableau, pas à la recherche

    search.setFont (Theme::font (15.0f));
    search.setTextToShowWhenEmpty (utf8 ("Rechercher : nom, dossier, tag, tonalité…"), Theme::dim);
    search.setIndents (30, 0);
    search.setJustification (juce::Justification::centredLeft);
    search.setTooltip (utf8 ("Ctrl+F. Plusieurs mots affinent la recherche, dans n'importe quel ordre."));
    search.onTextChange = [this] { updateFilter(); };
    search.onReturnKey = search.onDownKey = [this] { table.focusTable(); };
    search.onEscapeKey = [this] { search.clear(); updateFilter(); };
    addAndMakeVisible (search);

    foldersButton.onClick = [this] { showFoldersMenu(); };
    rescanButton.onClick = [this] { library.rescan(); };
    rescanButton.setTooltip (utf8 ("Met l'index à jour. Favoris, catégories et tags sont conservés."));
    addAndMakeVisible (foldersButton);
    addAndMakeVisible (rescanButton);

    filters.onChange = [this] { updateFilter(); };
    filters.onReset = [this] { search.clear(); updateFilter(); };
    addAndMakeVisible (filters);

    table.onPreview = [this] (int row) { previewRow (row); };
    table.onPrefetch = [this] (const juce::StringArray& paths) { processor.preview.prefetch (paths); };
    table.onStop = [this] { processor.preview.stop(); };
    table.onAddFolders = [this] { chooseFolders(); };
    addAndMakeVisible (table);

    previewBar.onSeek = [this] (float position)
    {
        auto request = lastRequest;
        request.start = position;
        processor.preview.play (request);
    };
    addAndMakeVisible (previewBar);

    stopButton.onClick = [this] { processor.preview.stop(); };
    stopButton.setTooltip (utf8 ("Échap"));
    loopButton.setClickingTogglesState (true);
    syncButton.setClickingTogglesState (true);
    syncButton.setTooltip (utf8 ("Cale les boucles sur le tempo et la position du projet. La hauteur change avec la vitesse."));

    // Un clic sur ces boutons ne doit pas voler les flèches Haut/Bas au tableau.
    for (juce::Component* c : { (juce::Component*) &stopButton, (juce::Component*) &loopButton, (juce::Component*) &syncButton,
                                (juce::Component*) &volume, (juce::Component*) &rescanButton })
    {
        c->setMouseClickGrabsKeyboardFocus (false);
        addAndMakeVisible (c);
    }

    volume.setTitle (utf8 ("Volume de pré-écoute"));
    volume.setTooltip (utf8 ("Volume de pré-écoute (double-clic : -6 dB)"));
    volume.setDoubleClickReturnValue (true, -6.0);
    volume.setPopupDisplayEnabled (true, true, this);

    volumeLabel.setText ("Volume", juce::dontSendNotification);
    volumeLabel.setFont (Theme::font (14.0f));
    volumeLabel.setColour (juce::Label::textColourId, Theme::dim);
    volumeLabel.setJustificationType (juce::Justification::centredRight);
    addAndMakeVisible (volumeLabel);
    hostBpm.setFont (Theme::font (15.0f, true));
    hostBpm.setJustificationType (juce::Justification::centredRight);
    hostBpm.setTooltip (utf8 ("Tempo du projet"));
    addAndMakeVisible (hostBpm);
    addAndMakeVisible (status);

    library.addChangeListener (this);
    library.ensureLoaded();
    updateFilter();

    // La taille de la fenêtre est mémorisée avec le projet.
    const auto& state = processor.parameters.state;
    const int width = state.getProperty ("editorWidth", 1140), height = state.getProperty ("editorHeight", 720);
    setResizable (true, true);
    setResizeLimits (minWidth, minHeight, maxWidth, maxHeight);
    setSize (juce::jlimit (minWidth, maxWidth, width), juce::jlimit (minHeight, maxHeight, height));
    timerCallback();
}

VaultEditor::~VaultEditor()
{
    library.removeChangeListener (this);
    setLookAndFeel (nullptr);
}

//==============================================================================
void VaultEditor::paint (juce::Graphics& g)
{
    g.fillAll (Theme::background);

    g.setColour (Theme::panel);
    g.fillRect (getLocalBounds().removeFromTop (headerHeight));
    g.fillRect (footer);

    g.setColour (Theme::line);
    g.fillRect (0, headerHeight - 1, getWidth(), 1);
    g.fillRect (footer.withHeight (1));

    Theme::drawLogo (g, { 13.0f, 12.0f, 23.0f, 23.0f });
    juce::AttributedString title;
    title.setJustification (juce::Justification::centredLeft);
    title.append ("VirtualSample", Theme::font (17.0f), Theme::text.withAlpha (0.85f));
    title.append ("Vault", Theme::font (17.0f, true), Theme::text);
    title.draw (g, { 45.0f, 0.0f, 165.0f, (float) headerHeight - 1.0f });
}

void VaultEditor::paintOverChildren (juce::Graphics& g)
{
    if (! folderHovering)
        return;

    g.fillAll (Theme::background.withAlpha (0.85f));
    g.setColour (Theme::accent);
    g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (8.0f), 6.0f, 2.0f);
    g.setFont (Theme::font (22.0f, true));
    g.drawText (utf8 ("Dépose le dossier pour l'ajouter"), getLocalBounds(), juce::Justification::centred);
}

void VaultEditor::resized()
{
    auto area = getLocalBounds();
    processor.parameters.state.setProperty ("editorWidth", getWidth(), nullptr);
    processor.parameters.state.setProperty ("editorHeight", getHeight(), nullptr);

    auto header = area.removeFromTop (headerHeight).reduced (12, 9);
    header.removeFromLeft (200);
    rescanButton.setBounds (header.removeFromRight (92));
    header.removeFromRight (8);
    foldersButton.setBounds (header.removeFromRight (92));
    header.removeFromRight (12);
    search.setBounds (header);

    footer = area.removeFromBottom (footerHeight);
    auto bottom = footer.reduced (12, 8);
    auto transport = bottom.removeFromBottom (28);
    bottom.removeFromBottom (8);
    previewBar.setBounds (bottom);

    stopButton.setBounds (transport.removeFromLeft (56));
    transport.removeFromLeft (6);
    loopButton.setBounds (transport.removeFromLeft (56));
    transport.removeFromLeft (6);
    syncButton.setBounds (transport.removeFromLeft (100));
    transport.removeFromLeft (16);
    transport.removeFromRight (8);
    hostBpm.setBounds (transport.removeFromRight (90));
    transport.removeFromRight (4);
    volume.setBounds (transport.removeFromRight (120));
    volumeLabel.setBounds (transport.removeFromRight (62));
    transport.removeFromRight (8);
    status.setBounds (transport);

    filters.setBounds (area.removeFromLeft (212));
    table.setBounds (area);
}

bool VaultEditor::keyPressed (const juce::KeyPress& key)
{
    if (key == juce::KeyPress ('f', juce::ModifierKeys::commandModifier, 0))
    {
        search.grabKeyboardFocus();
        search.selectAll();
        return true;
    }

    if (key == juce::KeyPress::downKey || key == juce::KeyPress::upKey)
    {
        table.focusTable();
        return true;
    }

    return false;
}

//==============================================================================
void VaultEditor::previewRow (int row, float start)
{
    const auto& catalog = library.getCatalog();
    const auto& meta = library.getMeta (row);

    lastRequest = {};
    lastRequest.path = catalog.path (row);
    lastRequest.start = start;
    lastRequest.bpm = meta.bpm;
    lastRequest.isLoop = meta.isLoop();
    processor.preview.play (lastRequest);

    juce::StringArray details { categoryName (library.getCategory (row)) };

    if (meta.state == Meta::ready)
    {
        details.add (meta.isLoop() ? "Loop" : "One-Shot");
        if (meta.bpm > 0.0f)
            details.add (juce::String (juce::roundToInt (meta.bpm)) + " BPM");
        if (meta.key != 0)
            details.add (Key::name (meta.key));
        details.add (Theme::duration (meta.duration));
        details.add (Theme::number (meta.sampleRate / 1000.0, meta.sampleRate % 1000 == 0 ? 0 : 1) + " kHz");
    }

    details.add (catalog.folderOf (row).name);
    previewBar.show ({ lastRequest.path, catalog.displayName (row), details.joinIntoString (utf8 ("  ·  ")), library.getCategory (row) });
    timerCallback();
}

void VaultEditor::changeListenerCallback (juce::ChangeBroadcaster*)
{
    table.libraryChanged();
    filters.setCounts (table.getView().categoryCounts());
    timerCallback();
}

void VaultEditor::updateFilter()
{
    Filter f;
    filters.applyTo (f);
    f.text = search.getText();
    table.setFilter (f);
    filters.setCounts (table.getView().categoryCounts());
    updateStatus();
}

void VaultEditor::timerCallback()
{
    if (const auto error = processor.preview.takeError(); error.isNotEmpty())
        showMessage (error);

    const double bpm = processor.getHostBpm();
    hostBpm.setText ((bpm > 0.0 ? Theme::number (bpm, 1) : utf8 ("–")) + " BPM", juce::dontSendNotification);
    hostBpm.setColour (juce::Label::textColourId, bpm > 0.0 ? Theme::text : Theme::dim);
    previewBar.update();
    updateStatus();

    // Au repos, l'interface ne consomme presque rien.
    const int interval = processor.preview.isPlaying() || library.getStatus().state != Library::State::idle ? 33 : 100;
    if (getTimerInterval() != interval || ! isTimerRunning())
        startTimer (interval);
}

void VaultEditor::showMessage (const juce::String& m)
{
    message = m;
    messageUntil = juce::Time::getMillisecondCounter() + 5000;
    updateStatus();
}

juce::String VaultEditor::remainingTime (const Library::Status& s) const
{
    const double elapsed = (juce::Time::getMillisecondCounter() - s.startTime) / 1000.0;

    if (elapsed < 4.0 || s.done < 50)
        return {};

    const int seconds = juce::roundToInt (elapsed * (s.total - s.done) / s.done);

    if (seconds < 60)
        return utf8 ("  ·  moins d'une minute");
    if (seconds < 3600)
        return utf8 ("  ·  encore ") + juce::String (seconds / 60 + 1) + " min";
    return utf8 ("  ·  encore ") + juce::String (seconds / 3600) + " h " + juce::String (seconds % 3600 / 60).paddedLeft ('0', 2);
}

void VaultEditor::updateStatus()
{
    const auto s = library.getStatus();
    const bool scanning = s.state == Library::State::listing || s.state == Library::State::analysing;
    rescanButton.setEnabled (library.isLoaded() && ! scanning);
    foldersButton.setEnabled (library.isLoaded());

    if (message.isNotEmpty() && juce::Time::getMillisecondCounter() < messageUntil)
    {
        status.set (message, -2.0, true);
    }
    else if (library.lastSaveFailed())
    {
        status.set (utf8 ("Enregistrement impossible : vérifie l'espace disque et les droits d'écriture."), -2.0, true);
    }
    else if (s.state == Library::State::loading)
    {
        status.set ("Ouverture...", -1.0, false);
    }
    else if (s.state == Library::State::listing)
    {
        status.set (utf8 ("Inventaire : ") + Theme::number (s.total) + " fichiers", -1.0, false);
    }
    else if (s.state == Library::State::analysing && s.total > 0)
    {
        status.set ("Analyse " + Theme::number (s.done) + " / " + Theme::number (s.total) + remainingTime (s),
                    (double) s.done / s.total, false);
    }
    else
    {
        const int shown = (int) table.getView().rows().size(), all = library.size() - library.getNumUnreadable();
        juce::String text = Theme::number (shown);
        text << (shown == all ? juce::String() : " sur " + Theme::number (all)) << (shown > 1 ? " samples" : " sample");

        if (const int n = table.getNumSelected(); n > 1)
            text << utf8 ("  ·  ") << Theme::number (n) << utf8 (" sélectionnés");
        if (const int n = library.getNumUnreadable(); n > 0)
            text << utf8 ("  ·  ") << Theme::number (n) << (n > 1 ? " illisibles" : " illisible");

        status.set (text, -2.0, false);
    }
}

//==============================================================================
void VaultEditor::showFoldersMenu()
{
    const auto roots = library.getRoots();
    juce::PopupMenu menu;
    menu.setLookAndFeel (&lookAndFeel);
    menu.addItem (1, utf8 ("Ajouter des dossiers…"));

    if (! roots.isEmpty())
    {
        menu.addSeparator();
        menu.addSectionHeader (utf8 ("Ne plus suivre (rien n'est supprimé du disque)"));

        for (int i = 0; i < roots.size(); ++i)
            menu.addItem (100 + i, roots[i] + (juce::File (roots[i]).isDirectory() ? juce::String()
                                                                                   : utf8 ("  (indisponible)")));
    }

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (foldersButton).withParentComponent (this),
                        [safe = juce::Component::SafePointer<VaultEditor> (this), roots] (int result)
    {
        if (safe == nullptr)
            return;

        if (result == 1)
            safe->chooseFolders();
        else if (result >= 100)
            safe->library.removeRoot (roots[result - 100]);
    });
}

void VaultEditor::chooseFolders()
{
    chooser = std::make_unique<juce::FileChooser> (utf8 ("Dossiers de samples à ajouter"));
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories
                            | juce::FileBrowserComponent::canSelectMultipleItems,
                          [safe = juce::Component::SafePointer<VaultEditor> (this)] (const juce::FileChooser& c)
    {
        if (safe != nullptr && ! c.getResults().isEmpty())
            safe->addFolders (c.getResults());
    });
}

void VaultEditor::addFolders (const juce::Array<juce::File>& folders)
{
    if (library.addRoots (folders) == 0)
        showMessage (utf8 ("Ce dossier est déjà suivi."));
}

bool VaultEditor::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (const auto& f : files)
        if (juce::File (f).isDirectory())
            return library.isLoaded();

    return false;
}

void VaultEditor::fileDragEnter (const juce::StringArray&, int, int)  { folderHovering = true;  repaint(); }
void VaultEditor::fileDragExit (const juce::StringArray&)             { folderHovering = false; repaint(); }

void VaultEditor::filesDropped (const juce::StringArray& files, int, int)
{
    folderHovering = false;
    repaint();

    juce::Array<juce::File> folders;
    for (const auto& f : files)
        if (juce::File (f).isDirectory())
            folders.add (juce::File (f));

    addFolders (folders);
}

//==============================================================================
bool VaultEditor::shouldDropFilesWhenDraggedExternally (const juce::DragAndDropTarget::SourceDetails& details,
                                                        juce::StringArray& files, bool& canMoveFiles)
{
    // JUCE transmet ces chemins à performExternalDragDropOfFiles. Avec false,
    // Windows n'autorise que DROPEFFECT_COPY : la cible ne peut pas déplacer l'original.
    canMoveFiles = false;

    juce::StringArray paths;

    if (details.description == juce::var (PreviewBar::dragId))
        paths.add (previewBar.getInfo().path);
    else if (details.description == juce::var (SampleTable::dragId))
        paths = table.getSelectedPaths();
    else
        return false;

    if (paths.size() > maxFilesPerDrag)
    {
        showMessage (utf8 ("Sélection trop grande : ") + Theme::number (maxFilesPerDrag) + " samples au maximum par glisser.");
        return false;
    }

    for (const auto& path : paths)
        if (juce::File (path).existsAsFile())
            files.add (path);

    if (files.isEmpty())
        showMessage ("Fichier introuvable. Clique sur Rescanner.");

    return ! files.isEmpty();
}
