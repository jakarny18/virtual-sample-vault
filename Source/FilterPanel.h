#pragma once
#include "SampleView.h"
#include "Theme.h"

class FilterPanel : public juce::Component
{
public:
    FilterPanel();

    void applyTo (Filter&) const;         // tout sauf le texte
    void setCounts (const std::array<int, numCategories>&);
    void reset();

    std::function<void()> onChange, onReset;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    class CategoryButton : public juce::Button
    {
    public:
        explicit CategoryButton (Category);
        void paintButton (juce::Graphics&, bool over, bool down) override;
        Category category;
        int count = 0;
    };

    void changed();
    void updateBpmLabel();

    std::vector<std::unique_ptr<CategoryButton>> categoryButtons;
    juce::TextButton typeAll { "All" }, typeOneShot { "One-Shot" }, typeLoop { "Loop" };
    juce::ToggleButton favourites;
    juce::Slider bpm { juce::Slider::TwoValueHorizontal, juce::Slider::NoTextBox };
    juce::Label bpmLabel;
    juce::TextButton resetButton;
    juce::Rectangle<int> categoryTitle, typeTitle, bpmTitle;
};
