#include "FilterPanel.h"

FilterPanel::CategoryButton::CategoryButton (Category c) : juce::Button (categoryName (c)), category (c)
{
    setClickingTogglesState (true);
}

void FilterPanel::CategoryButton::paintButton (juce::Graphics& g, bool over, bool)
{
    auto area = getLocalBounds();
    const auto colour = Theme::categoryColour (category);

    if (getToggleState() || over || hasKeyboardFocus (false))
    {
        g.setColour (getToggleState() ? colour.withAlpha (0.24f) : Theme::raised);
        g.fillRoundedRectangle (area.toFloat(), 4.0f);
    }

    area.reduce (8, 0);
    g.setColour (colour);
    g.fillEllipse (area.removeFromLeft (9).toFloat().withSizeKeepingCentre (9.0f, 9.0f));
    area.removeFromLeft (9);

    g.setFont (Theme::font (14.0f));
    g.setColour (count > 0 ? Theme::dim : Theme::dim.withAlpha (0.45f));
    g.drawText (Theme::number (count), area.removeFromRight (56), juce::Justification::centredRight);
    g.setColour (Theme::text);
    g.drawText (getName(), area, juce::Justification::centredLeft);
}

FilterPanel::FilterPanel()
{
    for (int i = 0; i < numCategories; ++i)
    {
        auto& b = categoryButtons.emplace_back (std::make_unique<CategoryButton> ((Category) i));
        b->onClick = [this] { changed(); };
        addAndMakeVisible (*b);
    }

    for (auto* b : { &typeAll, &typeOneShot, &typeLoop })
    {
        b->setClickingTogglesState (true);
        b->setRadioGroupId (1);
        b->onClick = [this] { changed(); };
        addAndMakeVisible (b);
    }
    typeAll.setToggleState (true, juce::dontSendNotification);

    bpm.setRange (Filter::bpmMin, Filter::bpmMax, 1.0);
    bpm.setMinAndMaxValues (Filter::bpmMin, Filter::bpmMax, juce::dontSendNotification);
    bpm.setTitle ("Plage de BPM");
    bpm.onValueChange = [this] { changed(); };
    addAndMakeVisible (bpm);
    bpmLabel.setFont (Theme::font (13.0f));
    bpmLabel.setJustificationType (juce::Justification::centredRight);
    addAndMakeVisible (bpmLabel);

    favourites.setButtonText ("Favoris uniquement");
    favourites.onClick = [this] { changed(); };
    addAndMakeVisible (favourites);

    resetButton.setButtonText (utf8 ("Effacer les filtres"));
    resetButton.onClick = [this] { reset(); if (onReset) onReset(); };
    addAndMakeVisible (resetButton);
    updateBpmLabel();
}

void FilterPanel::reset()
{
    for (auto& b : categoryButtons)
        b->setToggleState (false, juce::dontSendNotification);

    typeAll.setToggleState (true, juce::dontSendNotification);
    typeOneShot.setToggleState (false, juce::dontSendNotification);
    typeLoop.setToggleState (false, juce::dontSendNotification);
    favourites.setToggleState (false, juce::dontSendNotification);
    bpm.setMinAndMaxValues (Filter::bpmMin, Filter::bpmMax, juce::dontSendNotification);
    changed();
}

void FilterPanel::changed()
{
    updateBpmLabel();

    if (onChange)
        onChange();
}

void FilterPanel::updateBpmLabel()
{
    Filter f;
    applyTo (f);
    bpmLabel.setText (f.bpmActive() ? juce::String ((int) f.bpmLow) + utf8 (" – ") + juce::String ((int) f.bpmHigh) : "Tous",
                      juce::dontSendNotification);
    bpmLabel.setColour (juce::Label::textColourId, f.bpmActive() ? Theme::accent : Theme::dim);
}

void FilterPanel::applyTo (Filter& f) const
{
    f.categories = 0;
    for (const auto& b : categoryButtons)
        if (b->getToggleState())
            f.categories |= 1u << (unsigned) b->category;

    f.type = typeOneShot.getToggleState() ? Filter::Type::oneShot
           : typeLoop.getToggleState()    ? Filter::Type::loop
                                          : Filter::Type::all;
    f.bpmLow = bpm.getMinValue();
    f.bpmHigh = bpm.getMaxValue();
    f.favouritesOnly = favourites.getToggleState();
}

void FilterPanel::setCounts (const std::array<int, numCategories>& counts)
{
    for (size_t i = 0; i < counts.size(); ++i)
    {
        if (categoryButtons[i]->count != counts[i])
        {
            categoryButtons[i]->count = counts[i];
            categoryButtons[i]->repaint();
        }
    }
}

void FilterPanel::paint (juce::Graphics& g)
{
    g.fillAll (Theme::panel);
    g.setColour (Theme::line);
    g.fillRect (getLocalBounds().removeFromRight (1));

    g.setColour (Theme::dim);
    g.setFont (Theme::font (13.0f, true));
    g.drawText (utf8 ("Catégorie"), categoryTitle, juce::Justification::centredLeft);
    g.drawText ("Type", typeTitle, juce::Justification::centredLeft);
    g.drawText ("BPM", bpmTitle, juce::Justification::centredLeft);
}

void FilterPanel::resized()
{
    auto area = getLocalBounds().reduced (12, 10);

    favourites.setBounds (area.removeFromTop (26));
    area.removeFromTop (8);

    categoryTitle = area.removeFromTop (20);
    const int rowHeight = juce::jlimit (21, 27, (area.getHeight() - 140) / numCategories);
    for (auto& b : categoryButtons)
        b->setBounds (area.removeFromTop (rowHeight).reduced (0, 1));

    area.removeFromTop (8);
    typeTitle = area.removeFromTop (20);
    auto types = area.removeFromTop (26);
    typeAll.setBounds (types.removeFromLeft (44));
    types.removeFromLeft (3);
    typeLoop.setBounds (types.removeFromRight (52));
    types.removeFromRight (3);
    typeOneShot.setBounds (types);

    area.removeFromTop (8);
    auto bpmRow = area.removeFromTop (20);
    bpmTitle = bpmRow.removeFromLeft (60);
    bpmLabel.setBounds (bpmRow);
    bpm.setBounds (area.removeFromTop (24));

    area.removeFromTop (8);
    resetButton.setBounds (area.removeFromTop (26));
}
