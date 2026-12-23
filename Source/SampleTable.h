#pragma once
#include "SampleView.h"
#include "Theme.h"

// Tableau central : sélection, menus de catégorie et de tags.
class SampleTable : public juce::Component,
                    private juce::TableListBoxModel
{
public:
    explicit SampleTable (Library&);
    ~SampleTable() override;

    void libraryChanged();                 // après un scan ou une modification
    void setFilter (const Filter&);
    const SampleView& getView() const                               { return view; }
    int getNumSelected() const                                      { return numSelected; }
    juce::StringArray getSelectedPaths() const;
    void focusTable();

    std::function<void (int row)> onPreview;                        // ligne de Library
    std::function<void (const juce::StringArray&)> onPrefetch;
    std::function<void()> onStop, onAddFolders;

    static const char* const dragId;

    void paintOverChildren (juce::Graphics&) override;
    void resized() override;

private:
    int getNumRows() override                                       { return (int) view.rows().size(); }
    void paintRowBackground (juce::Graphics&, int, int, int, bool) override;
    void paintCell (juce::Graphics&, int, int, int, int, bool) override;
    juce::String getCellTooltip (int, int) override;
    void cellClicked (int, int, const juce::MouseEvent&) override;
    void selectedRowsChanged (int) override;
    void returnKeyPressed (int) override;
    void sortOrderChanged (int, bool) override;
    juce::var getDragSourceDescription (const juce::SparseSet<int>&) override { return dragId; }

    bool isValid (int tableRow) const                               { return juce::isPositiveAndBelow (tableRow, (int) view.rows().size()); }
    int libraryRow (int tableRow) const                             { return view.rows()[(size_t) tableRow]; }
    std::vector<int> selectedLibraryRows() const;
    void showView();
    void preview (int tableRow);
    void toggleFavourites();
    std::function<void (int)> addCategoryItems (juce::PopupMenu&, const std::vector<int>& libraryRows);
    void showCategoryMenu (int tableRow, juce::Rectangle<int> screenArea);
    void showContextMenu();
    void editTags (const std::vector<int>& libraryRows);

    struct Table : juce::TableListBox
    {
        using juce::TableListBox::TableListBox;
        bool keyPressed (const juce::KeyPress&) override;
        std::function<void()> onEscape, onFavourite;
    };

    Library& library;
    SampleView view;
    Table table;
    juce::TextButton addFoldersButton;
    std::vector<bool> selected;            // par ligne de Library
    int numSelected = 0, shownCatalog = -1;
    std::shared_ptr<const Catalog> selectionCatalog;
    bool restoringSelection = false;
    std::unique_ptr<juce::AlertWindow> tagWindow;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SampleTable)
};
