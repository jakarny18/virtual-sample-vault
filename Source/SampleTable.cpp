#include "SampleTable.h"
#include <algorithm>

const char* const SampleTable::dragId = "vsv-samples";

namespace
{
    juce::String formatBpm (float bpm)
    {
        if (bpm <= 0.0f)
            return {};
        return std::abs (bpm - std::round (bpm)) < 0.05f ? juce::String (juce::roundToInt (bpm)) : Theme::number (bpm, 1);
    }
}

bool SampleTable::Table::keyPressed (const juce::KeyPress& key)
{
    if (key == juce::KeyPress::escapeKey && onEscape)
    {
        onEscape();
        return true;
    }

    if (key.getKeyCode() == 'F' && ! key.getModifiers().isAnyModifierKeyDown() && onFavourite)
    {
        onFavourite();
        return true;
    }

    return juce::TableListBox::keyPressed (key);
}

SampleTable::SampleTable (Library& l) : library (l), view (l)
{
    using Header = juce::TableHeaderComponent;
    auto& header = table.getHeader();
    constexpr int columnFlags = Header::defaultFlags;

    header.addColumn (utf8 ("★"),            SampleView::favourite, 36, 36, 36, Header::visible | Header::sortable);
    header.addColumn ("Nom",                 SampleView::name,      320, 120, -1, columnFlags);
    header.addColumn (utf8 ("Catégorie"),    SampleView::category,  108, 100, 180, columnFlags);
    header.addColumn ("Type",                SampleView::type,      74, 72, 110, columnFlags);
    header.addColumn ("BPM",                 SampleView::bpm,       58, 54, 90, columnFlags);
    header.addColumn (utf8 ("Tonalité"),     SampleView::key,       70, 66, 110, columnFlags);
    header.addColumn (utf8 ("Durée"),        SampleView::duration,  70, 66, 110, columnFlags);
    header.addColumn ("Dossier source",      SampleView::folder,    180, 110, -1, columnFlags);
    header.setSortColumnId (SampleView::name, true);
    header.setStretchToFitActive (true);

    table.setModel (this);
    table.setHeaderHeight (28);
    table.setRowHeight (24);
    table.setMultipleSelectionEnabled (true);
    table.getViewport()->setScrollBarsShown (true, false);
    table.getViewport()->setScrollBarThickness (11);
    table.setTitle ("Samples");
    table.onEscape = [this] { if (onStop) onStop(); };
    table.onFavourite = [this] { toggleFavourites(); };
    addAndMakeVisible (table);

    addFoldersButton.setButtonText (utf8 ("Ajouter des dossiers…"));
    addFoldersButton.setColour (juce::TextButton::buttonColourId, Theme::accent);
    addFoldersButton.setColour (juce::TextButton::textColourOffId, Theme::background);
    addFoldersButton.onClick = [this] { if (onAddFolders) onAddFolders(); };
    addChildComponent (addFoldersButton);
    libraryChanged();
}

SampleTable::~SampleTable()
{
    table.setModel (nullptr);
}

void SampleTable::resized()
{
    table.setBounds (getLocalBounds());
    addFoldersButton.setBounds (getLocalBounds().withSizeKeepingCentre (180, 32).translated (0, 44));
}

void SampleTable::focusTable()
{
    table.grabKeyboardFocus();

    if (table.getNumSelectedRows() == 0 && getNumRows() > 0)
        table.selectRow (0);
}

std::vector<int> SampleTable::selectedLibraryRows() const
{
    std::vector<int> result;
    const auto selection = table.getSelectedRows();

    for (int r = 0; r < selection.getNumRanges(); ++r)
        for (int i = selection.getRange (r).getStart(); i < selection.getRange (r).getEnd(); ++i)
            if (isValid (i))
                result.push_back (libraryRow (i));

    return result;
}

juce::StringArray SampleTable::getSelectedPaths() const
{
    juce::StringArray result;
    for (int row : selectedLibraryRows())
        result.add (library.getCatalog().path (row));
    return result;
}

//==============================================================================
void SampleTable::libraryChanged()
{
    if (shownCatalog != library.getCatalogVersion())
    {
        // Les numéros de ligne ont changé : on retrouve la sélection par chemin.
        std::vector<bool> updated ((size_t) library.size(), false);
        numSelected = 0;

        if (selectionCatalog != nullptr)
        {
            for (size_t i = 0; i < selected.size(); ++i)
            {
                if (! selected[i])
                    continue;

                if (const int row = library.getCatalog().find (selectionCatalog->path ((int) i)); row >= 0)
                {
                    updated[(size_t) row] = true;
                    ++numSelected;
                }
            }
        }

        selected = std::move (updated);
        selectionCatalog = library.shareCatalog();
        shownCatalog = library.getCatalogVersion();
    }

    view.refresh();
    showView();
}

void SampleTable::setFilter (const Filter& f)
{
    view.setFilter (f);
    view.refresh();
    showView();

    if (numSelected == 0)
        table.getVerticalScrollBar().setCurrentRangeStart (0.0);
    else if (table.getNumSelectedRows() > 0)
        table.scrollToEnsureRowIsOnscreen (table.getSelectedRow());
}

void SampleTable::sortOrderChanged (int column, bool forwards)
{
    view.setSort (column == 0 ? (int) SampleView::name : column, forwards);
    view.refresh();
    showView();
}

void SampleTable::showView()
{
    juce::SparseSet<int> selection;

    if (numSelected > 0)
    {
        const auto& rows = view.rows();
        int runs = 0;

        for (size_t i = 0; i < rows.size(); ++i)
        {
            if (! selected[(size_t) rows[i]])
                continue;

            const auto start = i;
            while (i < rows.size() && selected[(size_t) rows[i]])
                ++i;

            // Une énorme sélection éparpillée par un tri n'a plus de sens, et coûterait très cher.
            if (++runs > 500)
            {
                selection.clear();
                std::fill (selected.begin(), selected.end(), false);
                numSelected = 0;
                break;
            }

            selection.addRange ({ (int) start, (int) i });
        }
    }

    const juce::ScopedValueSetter<bool> guard (restoringSelection, true);
    table.updateContent();
    table.setSelectedRows (selection, juce::dontSendNotification);
    table.repaint();
    addFoldersButton.setVisible (library.isLoaded() && library.size() == 0 && library.getRoots().isEmpty());
    repaint();
}

//==============================================================================
void SampleTable::preview (int tableRow)
{
    if (! isValid (tableRow))
        return;

    if (onPreview)
        onPreview (libraryRow (tableRow));

    // Les voisins courts sont décodés d'avance : les flèches Haut/Bas répondent aussitôt.
    juce::StringArray neighbours;
    for (int offset : { 1, -1, 2, 3 })
        if (isValid (tableRow + offset) && library.getMeta (libraryRow (tableRow + offset)).duration < 20.0f)
            neighbours.add (library.getCatalog().path (libraryRow (tableRow + offset)));

    if (onPrefetch)
        onPrefetch (neighbours);
}

void SampleTable::selectedRowsChanged (int lastRow)
{
    if (restoringSelection)
        return;

    std::fill (selected.begin(), selected.end(), false);
    const auto rows = selectedLibraryRows();
    numSelected = (int) rows.size();
    for (int row : rows)
        selected[(size_t) row] = true;

    // À la souris, c'est cellClicked qui décide.
    if (! juce::ModifierKeys::getCurrentModifiers().isAnyMouseButtonDown())
        preview (lastRow);
}

void SampleTable::returnKeyPressed (int row)
{
    preview (row);
}

void SampleTable::toggleFavourites()
{
    const auto rows = selectedLibraryRows();
    if (! rows.empty())
        library.setFavourite (rows, ! std::all_of (rows.begin(), rows.end(), [this] (int r) { return library.isFavourite (r); }));
}

void SampleTable::cellClicked (int tableRow, int column, const juce::MouseEvent& e)
{
    if (! isValid (tableRow))
        return;

    if (e.mods.isPopupMenu())
        showContextMenu();
    else if (column == SampleView::favourite)
        library.setFavourite ({ libraryRow (tableRow) }, ! library.isFavourite (libraryRow (tableRow)));
    else if (column == SampleView::category)
        showCategoryMenu (tableRow, table.localAreaToGlobal (table.getCellPosition (column, tableRow, true)));
    else
        preview (tableRow);
}

//==============================================================================
// Remplit le menu et renvoie l'action à exécuter avec le choix (-1 : catégorie devinée).
std::function<void (int)> SampleTable::addCategoryItems (juce::PopupMenu& menu, const std::vector<int>& rows)
{
    const auto current = library.getCategory (rows.front());
    const bool same = std::all_of (rows.begin(), rows.end(), [&] (int r) { return library.getCategory (r) == current; });
    const bool manual = std::any_of (rows.begin(), rows.end(), [&] (int r) { return library.hasManualCategory (r); });

    for (int c = 0; c < numCategories; ++c)
        menu.addColouredItem (c + 1, categoryName ((Category) c), Theme::categoryColour ((Category) c),
                              true, same && c == (int) current);

    menu.addSeparator();
    menu.addItem (numCategories + 1, utf8 ("Revenir à la catégorie devinée"), manual);

    return [safe = juce::Component::SafePointer<SampleTable> (this), rows, version = shownCatalog] (int result)
    {
        // Si un scan a changé la liste pendant que le menu était ouvert, on s'abstient.
        if (safe != nullptr && safe->shownCatalog == version && result > 0)
            safe->library.setCategory (rows, result <= numCategories ? result - 1 : -1);
    };
}

void SampleTable::showCategoryMenu (int tableRow, juce::Rectangle<int> screenArea)
{
    juce::PopupMenu menu;
    menu.setLookAndFeel (&getLookAndFeel());
    const auto apply = addCategoryItems (menu, { libraryRow (tableRow) });
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (screenArea).withParentComponent (getTopLevelComponent()), apply);
}

void SampleTable::showContextMenu()
{
    const auto rows = selectedLibraryRows();

    if (rows.empty())
        return;

    enum { favouriteItem = 100, tagsItem, revealItem, copyItem };
    const bool makeFavourite = ! std::all_of (rows.begin(), rows.end(), [this] (int r) { return library.isFavourite (r); });

    juce::PopupMenu categories, menu;
    const auto applyCategory = addCategoryItems (categories, rows);
    menu.setLookAndFeel (&getLookAndFeel());

    if (rows.size() > 1)
        menu.addSectionHeader (Theme::number ((int) rows.size()) + utf8 (" samples sélectionnés"));

    juce::PopupMenu::Item favouriteEntry (makeFavourite ? "Ajouter aux favoris" : "Retirer des favoris");
    favouriteEntry.setID (favouriteItem);
    favouriteEntry.shortcutKeyDescription = "F";
    menu.addItem (favouriteEntry);
    menu.addSubMenu (utf8 ("Catégorie"), categories);
    menu.addItem (tagsItem, utf8 ("Tags…"));
    menu.addSeparator();
    menu.addItem (revealItem, utf8 ("Afficher dans l'Explorateur"), rows.size() == 1);
    menu.addItem (copyItem, "Copier le chemin", rows.size() == 1);

    menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition().withParentComponent (getTopLevelComponent()),
                        [safe = juce::Component::SafePointer<SampleTable> (this), rows, makeFavourite, applyCategory,
                         path = library.getCatalog().path (rows.front()), version = shownCatalog] (int result)
    {
        if (safe == nullptr || result == 0 || safe->shownCatalog != version)
            return;

        if (result == favouriteItem)    safe->library.setFavourite (rows, makeFavourite);
        else if (result == tagsItem)    safe->editTags (rows);
        else if (result == revealItem)  juce::File (path).revealToUser();
        else if (result == copyItem)    juce::SystemClipboard::copyTextToClipboard (path);
        else                            applyCategory (result);
    });
}

void SampleTable::editTags (const std::vector<int>& rows)
{
    const bool several = rows.size() > 1;

    tagWindow = std::make_unique<juce::AlertWindow> ("Tags",
        several ? Theme::number ((int) rows.size()) + utf8 (" samples : ces tags remplacent les tags existants.")
                : library.getCatalog().displayName (rows.front()),
        juce::MessageBoxIconType::NoIcon, this);
    tagWindow->setLookAndFeel (&getLookAndFeel());
    tagWindow->addTextEditor ("tags", several ? juce::String() : library.getTags (rows.front()).joinIntoString (", "),
                              utf8 ("Séparés par des virgules"));
    tagWindow->addButton ("Enregistrer", 1, juce::KeyPress (juce::KeyPress::returnKey));
    tagWindow->addButton ("Annuler", 0, juce::KeyPress (juce::KeyPress::escapeKey));

    tagWindow->enterModalState (true, juce::ModalCallbackFunction::create (
        [safe = juce::Component::SafePointer<SampleTable> (this), rows, version = shownCatalog] (int result)
    {
        if (safe == nullptr || safe->tagWindow == nullptr)
            return;

        juce::StringArray tags;
        tags.addTokens (safe->tagWindow->getTextEditorContents ("tags"), ",", "");
        tags.trim();
        tags.removeEmptyStrings();
        tags.removeDuplicates (true);
        safe->tagWindow.reset();

        if (result == 1 && safe->shownCatalog == version)
            safe->library.setTags (rows, tags);
    }));
}

//==============================================================================
juce::String SampleTable::getCellTooltip (int tableRow, int column)
{
    if (! isValid (tableRow))
        return {};

    const int row = libraryRow (tableRow);

    if (column == SampleView::folder)
        return library.getCatalog().path (row);
    if (column == SampleView::name && library.hasTags (row))
        return "Tags : " + library.getTags (row).joinIntoString (", ");
    return {};
}

void SampleTable::paintRowBackground (juce::Graphics& g, int tableRow, int width, int height, bool isSelected)
{
    if (isSelected)
        g.fillAll (Theme::selection);

    if (isSelected && tableRow == table.getLastRowSelected())
    {
        g.setColour (Theme::accent);
        g.fillRect (0, 0, 2, height);
    }

    g.setColour (Theme::line.withAlpha (0.45f));
    g.fillRect (0, height - 1, width, 1);
}

void SampleTable::paintCell (juce::Graphics& g, int tableRow, int column, int width, int height, bool isSelected)
{
    if (! isValid (tableRow))
        return;

    const int row = libraryRow (tableRow);
    const auto& catalog = library.getCatalog();
    const auto& meta = library.getMeta (row);
    const bool ready = meta.state == Meta::ready;
    auto area = juce::Rectangle<int> (width, height).reduced (8, 0);
    const auto secondary = isSelected ? Theme::text.withAlpha (0.8f) : Theme::dim;

    const auto draw = [&] (const juce::String& s, juce::Colour colour, juce::Justification j = juce::Justification::centredLeft)
    {
        g.setColour (colour);
        g.setFont (Theme::font (14.0f));
        g.drawText (s, area, j, true);
    };

    switch (column)
    {
        case SampleView::favourite:
            Theme::drawStar (g, juce::Rectangle<int> (width, height).toFloat().withSizeKeepingCentre (14.0f, 14.0f),
                             library.isFavourite (row), 0.38f);
            break;

        case SampleView::name:
            if (library.hasTags (row))
            {
                g.setColour (Theme::accent.withAlpha (0.85f));
                g.setFont (Theme::font (12.0f));
                const auto tags = library.getTags (row).joinIntoString (utf8 (" · "));
                const int tagWidth = juce::jmin (area.getWidth() / 3,
                                                 juce::roundToInt (juce::GlyphArrangement::getStringWidth (Theme::font (12.0f), tags)) + 4);
                g.drawText (tags, area.removeFromRight (tagWidth), juce::Justification::centredRight, true);
                area.removeFromRight (8);
            }
            draw (catalog.displayName (row), Theme::text);
            break;

        case SampleView::category:
        {
            const auto arrowArea = area.removeFromRight (7).toFloat().withSizeKeepingCentre (7.0f, 4.0f);
            juce::Path arrow;
            arrow.addTriangle (arrowArea.getTopLeft(), arrowArea.getTopRight(), { arrowArea.getCentreX(), arrowArea.getBottom() });
            g.setColour (Theme::dim.withAlpha (0.6f));
            g.fillPath (arrow);
            g.setColour (Theme::categoryColour (library.getCategory (row)));
            g.fillEllipse (area.removeFromLeft (8).toFloat().withSizeKeepingCentre (8.0f, 8.0f));
            area.removeFromLeft (7);
            draw (categoryName (library.getCategory (row)), Theme::text);
            break;
        }

        case SampleView::type:      draw (! ready ? utf8 ("…") : meta.isLoop() ? "Loop" : "One-Shot", secondary); break;
        case SampleView::bpm:       draw (formatBpm (meta.bpm), Theme::text, juce::Justification::centredRight); break;
        case SampleView::key:       draw (Key::name (meta.key), Theme::text); break;
        case SampleView::duration:  draw (ready ? Theme::duration (meta.duration) : utf8 ("…"), secondary, juce::Justification::centredRight); break;
        case SampleView::folder:    draw (catalog.folderOf (row).name, secondary); break;
        default:                    break;
    }
}

void SampleTable::paintOverChildren (juce::Graphics& g)
{
    if (getNumRows() > 0)
        return;

    juce::String title, detail;
    const auto state = library.getStatus().state;

    if (! library.isLoaded())
    {
        title = utf8 ("Ouverture de la bibliothèque…");
    }
    else if (library.getRoots().isEmpty() && library.size() == 0)
    {
        title = utf8 ("Ta bibliothèque est vide");
        detail = utf8 ("Ajoute tes dossiers de samples, ou dépose-les ici.\nRien n'est copié, déplacé ni modifié sur le disque.");
    }
    else if (library.size() > 0)
    {
        title = utf8 ("Aucun sample ne correspond");
        detail = "Enlève un mot de la recherche ou efface les filtres.";
    }
    else if (state != Library::State::idle)
    {
        title = utf8 ("Inventaire en cours…");
        detail = utf8 ("Tes samples apparaissent dès qu'il est terminé.");
    }
    else
    {
        title = utf8 ("Aucun fichier audio trouvé");
        detail = utf8 ("Formats lus : WAV, AIFF, FLAC et MP3.");
    }

    auto area = getLocalBounds().withSizeKeepingCentre (juce::jmin (460, getWidth() - 20), 100).translated (0, -20);
    g.setColour (Theme::text);
    g.setFont (Theme::font (20.0f, true));
    g.drawText (title, area.removeFromTop (30), juce::Justification::centred);
    g.setColour (Theme::dim);
    g.setFont (Theme::font (15.0f));
    g.drawFittedText (detail, area.removeFromTop (46), juce::Justification::centredTop, 2);
}
