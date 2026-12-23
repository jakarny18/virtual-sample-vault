#pragma once
#include "PluginProcessor.h"
#include "FilterPanel.h"
#include "PreviewBar.h"
#include "SampleTable.h"

class VaultEditor : public juce::AudioProcessorEditor,
                    public juce::DragAndDropContainer,
                    public juce::FileDragAndDropTarget,
                    private juce::ChangeListener,
                    private juce::Timer
{
public:
    explicit VaultEditor (VaultProcessor&);
    ~VaultEditor() override;

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;

    // Glisser vers Live : copie seule, jamais de déplacement.
    bool shouldDropFilesWhenDraggedExternally (const juce::DragAndDropTarget::SourceDetails&,
                                               juce::StringArray& files, bool& canMoveFiles) override;

    // Déposer un dossier de l'Explorateur pour l'ajouter.
    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void fileDragEnter (const juce::StringArray&, int, int) override;
    void fileDragExit (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int, int) override;

private:
    // Texte d'état et barre de progression
    struct StatusBar : juce::Component
    {
        void set (const juce::String& newText, double newProgress, bool isError);
        void paint (juce::Graphics&) override;
        juce::String text;
        double progress = -2.0;            // -2 : pas de barre, -1 : durée inconnue
        bool error = false;
    };

    struct SearchBox : juce::TextEditor
    {
        void paintOverChildren (juce::Graphics&) override;
        bool keyPressed (const juce::KeyPress&) override;
        std::function<void()> onDownKey;
    };

    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;

    void previewRow (int row, float start = 0.0f);
    void updateFilter();
    void showFoldersMenu();
    void chooseFolders();
    void addFolders (const juce::Array<juce::File>&);
    void showMessage (const juce::String&);
    void updateStatus();
    juce::String remainingTime (const Library::Status&) const;

    VaultProcessor& processor;
    Library& library;
    Theme::LookAndFeel lookAndFeel;

    SearchBox search;
    juce::TextButton foldersButton { "Dossiers" }, rescanButton { "Rescanner" };
    FilterPanel filters;
    SampleTable table;
    PreviewBar previewBar;

    juce::TextButton stopButton { "Stop" }, loopButton { "Loop" }, syncButton { "Tempo projet" };
    juce::Slider volume { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox };
    juce::Label volumeLabel, hostBpm;
    StatusBar status;

    juce::AudioProcessorValueTreeState::SliderAttachment volumeAttachment;
    juce::AudioProcessorValueTreeState::ButtonAttachment loopAttachment, syncAttachment;

    std::unique_ptr<juce::FileChooser> chooser;
    juce::TooltipWindow tooltips { this, 700 };
    juce::Rectangle<int> footer;
    PreviewEngine::Request lastRequest;
    juce::String message;
    juce::uint32 messageUntil = 0;
    bool folderHovering = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VaultEditor)
};
