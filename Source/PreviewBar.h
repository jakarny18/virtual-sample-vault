#pragma once
#include "PreviewEngine.h"
#include "Theme.h"

// Forme d'onde du sample écouté : clic pour se déplacer, glisser pour l'envoyer vers Live.
class PreviewBar : public juce::Component,
                   public juce::SettableTooltipClient
{
public:
    static const char* const dragId;

    struct Info
    {
        juce::String path, name, details;
        Category category = Category::other;
    };

    explicit PreviewBar (PreviewEngine&);

    void show (const Info&);
    const Info& getInfo() const                 { return info; }
    void update();                              // à appeler régulièrement

    std::function<void (float position)> onSeek;

    void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

private:
    juce::Rectangle<int> waveArea() const       { return getLocalBounds().withTrimmedTop (24); }

    PreviewEngine& engine;
    Info info;
    std::shared_ptr<const Waveform> waveform;
    float position = 0.0f;
    bool playing = false, dragged = false;
    int hoverX = -1;
};
