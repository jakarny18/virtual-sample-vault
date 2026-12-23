#include "Theme.h"
#include <BinaryData.h>

juce::Colour Theme::categoryColour (Category c)
{
    static const std::array<juce::uint32, numCategories> colours
        { 0xffe8705a, 0xffeca04f, 0xffe6cd5c, 0xffa6cf62, 0xff57c08d,
          0xff4fb3c9, 0xff6f9be8, 0xffa586ea, 0xffdb7fc0, 0xff8a929b };
    return juce::Colour (colours[(size_t) c]);
}

juce::Font Theme::font (float height, bool bold)
{
    struct Faces
    {
        juce::Typeface::Ptr regular  = juce::Typeface::createSystemTypefaceFor (BinaryData::VaultSansRegular_ttf,
                                                                                BinaryData::VaultSansRegular_ttfSize);
        juce::Typeface::Ptr semiBold = juce::Typeface::createSystemTypefaceFor (BinaryData::VaultSansSemiBold_ttf,
                                                                                BinaryData::VaultSansSemiBold_ttfSize);
    };

    // Partagées par toutes les fenêtres, et libérées avec la dernière.
    static juce::SharedResourcePointer<Faces> faces;
    return juce::Font (juce::FontOptions (bold ? faces->semiBold : faces->regular).withHeight (height));
}

juce::String Theme::number (int value)
{
    const auto digits = juce::String (value);
    juce::String out;

    for (int i = 0; i < digits.length(); ++i)
    {
        if (i > 0 && (digits.length() - i) % 3 == 0)
            out << juce::String::charToString (0xa0);
        out << digits.substring (i, i + 1);
    }

    return out;
}

juce::String Theme::number (double value, int decimals)
{
    return juce::String (value, decimals).replaceCharacter ('.', ',');
}

juce::String Theme::duration (double seconds)
{
    if (seconds < 60.0)
        return number (seconds, 2) + " s";

    const int s = juce::roundToInt (seconds);
    return juce::String (s / 60) + ":" + juce::String (s % 60).paddedLeft ('0', 2);
}

// Porte de coffre : un anneau, des crans et une forme d'onde au centre.
void Theme::drawLogo (juce::Graphics& g, juce::Rectangle<float> area)
{
    const auto centre = area.getCentre();
    const float r = juce::jmin (area.getWidth(), area.getHeight()) * 0.5f;
    g.setColour (accent);
    g.drawEllipse (area.withSizeKeepingCentre (r * 1.72f, r * 1.72f), r * 0.16f);

    for (int i = 0; i < 8; ++i)
    {
        const float angle = juce::MathConstants<float>::twoPi * (float) i / 8.0f;
        g.drawLine ({ centre.getPointOnCircumference (r * 0.86f, angle), centre.getPointOnCircumference (r, angle) }, r * 0.22f);
    }

    const float bars[] { 0.35f, 0.85f, 0.55f };
    for (int i = 0; i < 3; ++i)
        g.fillRoundedRectangle (juce::Rectangle<float> (r * 0.18f, r * bars[i])
                                    .withCentre (centre.translated ((float) (i - 1) * r * 0.36f, 0.0f)), r * 0.09f);
}

void Theme::drawStar (juce::Graphics& g, juce::Rectangle<float> area, bool filled, float outlineAlpha)
{
    const auto radius = juce::jmin (area.getWidth(), area.getHeight()) * 0.5f;
    juce::Path star;
    star.addStar (area.getCentre(), 5, radius * 0.45f, radius);

    g.setColour (filled ? accent : dim.withAlpha (outlineAlpha));

    if (filled)
        g.fillPath (star);
    else
        g.strokePath (star, juce::PathStrokeType (1.0f));
}

Theme::LookAndFeel::LookAndFeel()
{
    using namespace juce;
    setColour (ResizableWindow::backgroundColourId, background);
    setColour (DocumentWindow::textColourId, text);
    setColour (Label::textColourId, text);
    setColour (TextButton::buttonColourId, raised);
    setColour (TextButton::buttonOnColourId, accent);
    setColour (TextButton::textColourOffId, text);
    setColour (TextButton::textColourOnId, background);
    setColour (TextEditor::backgroundColourId, background);
    setColour (TextEditor::textColourId, text);
    setColour (TextEditor::outlineColourId, line);
    setColour (TextEditor::focusedOutlineColourId, accent);
    setColour (TextEditor::highlightColourId, accent.withAlpha (0.35f));
    setColour (TextEditor::highlightedTextColourId, text);
    setColour (CaretComponent::caretColourId, accent);
    setColour (ListBox::backgroundColourId, background);
    setColour (ListBox::outlineColourId, line);
    setColour (PopupMenu::headerTextColourId, dim);
    setColour (ScrollBar::thumbColourId, dim.withAlpha (0.5f));
    setColour (PopupMenu::backgroundColourId, raised);
    setColour (PopupMenu::textColourId, text);
    setColour (PopupMenu::highlightedBackgroundColourId, selection);
    setColour (PopupMenu::highlightedTextColourId, text);
    setColour (AlertWindow::backgroundColourId, panel);
    setColour (AlertWindow::textColourId, text);
    setColour (AlertWindow::outlineColourId, line);
    setColour (TooltipWindow::backgroundColourId, raised);
    setColour (TooltipWindow::textColourId, text);
    setColour (TooltipWindow::outlineColourId, line);
}

void Theme::LookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour& colour,
                                               bool over, bool down)
{
    auto c = colour;
    if (down)      c = c.brighter (0.2f);
    else if (over) c = c.brighter (0.1f);

    const auto area = b.getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (c.withMultipliedAlpha (b.isEnabled() ? 1.0f : 0.5f));
    g.fillRoundedRectangle (area, 4.0f);

    if (b.hasKeyboardFocus (false))
    {
        g.setColour (accent);
        g.drawRoundedRectangle (area, 4.0f, 1.0f);
    }
}

void Theme::LookAndFeel::drawTableHeaderBackground (juce::Graphics& g, juce::TableHeaderComponent& h)
{
    g.fillAll (panel);
    g.setColour (line);
    g.fillRect (h.getLocalBounds().removeFromBottom (1));
}

void Theme::LookAndFeel::drawTableHeaderColumn (juce::Graphics& g, juce::TableHeaderComponent&, const juce::String& name,
                                                int, int width, int height, bool over, bool, int flags)
{
    using Header = juce::TableHeaderComponent;
    const bool sorted = (flags & (Header::sortedForwards | Header::sortedBackwards)) != 0;
    auto area = juce::Rectangle<int> (width, height).reduced (8, 0);

    if (name == utf8 ("★"))
    {
        g.setColour (text);
        drawStar (g, juce::Rectangle<int> (width, height).toFloat().withSizeKeepingCentre (13.0f, 13.0f), sorted, over ? 1.0f : 0.6f);
        return;
    }

    const bool numeric = name == "BPM" || name == utf8 ("Durée");
    const auto labelFont = font (13.0f, sorted);
    g.setFont (labelFont);
    g.setColour (sorted || over ? text : dim);

    if (sorted)
    {
        const int labelWidth = juce::roundToInt (std::ceil (juce::GlyphArrangement::getStringWidth (labelFont, name)));
        const auto a = (numeric ? area.withRight (juce::jmax (area.getX() + 8, area.getRight() - labelWidth - 5)).removeFromRight (8)
                                : area.withX (juce::jmin (area.getRight() - 8, area.getX() + labelWidth + 5)).removeFromLeft (8))
                           .toFloat().withSizeKeepingCentre (8.0f, 5.0f);
        const bool up = (flags & Header::sortedForwards) != 0;
        juce::Path arrow;
        arrow.addTriangle (a.getX(), up ? a.getBottom() : a.getY(),
                           a.getRight(), up ? a.getBottom() : a.getY(),
                           a.getCentreX(), up ? a.getY() : a.getBottom());
        g.setColour (accent);
        g.fillPath (arrow);
        g.setColour (text);
    }

    g.drawText (name, area, numeric ? juce::Justification::centredRight : juce::Justification::centredLeft, true);
}

void Theme::LookAndFeel::drawLinearSlider (juce::Graphics& g, int x, int y, int width, int height,
                                           float pos, float minPos, float maxPos,
                                           juce::Slider::SliderStyle style, juce::Slider& s)
{
    const float cy = (float) y + (float) height * 0.5f;
    const bool range = style == juce::Slider::TwoValueHorizontal;
    const float start = range ? minPos : (float) x;
    const float end = range ? maxPos : pos;

    g.setColour (line);
    g.fillRoundedRectangle ((float) x, cy - 2.0f, (float) width, 4.0f, 2.0f);
    g.setColour (accent.withMultipliedAlpha (s.isEnabled() ? 1.0f : 0.4f));
    g.fillRoundedRectangle (start, cy - 2.0f, juce::jmax (0.0f, end - start), 4.0f, 2.0f);

    const auto thumb = [&] (float px)
    {
        g.setColour (text);
        g.fillEllipse (juce::Rectangle<float> (12.0f, 12.0f).withCentre ({ px, cy }));
    };

    if (range)
    {
        thumb (minPos);
        thumb (maxPos);
    }
    else
    {
        thumb (pos);
    }
}

void Theme::LookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool over, bool)
{
    auto area = b.getLocalBounds().toFloat();
    const bool on = b.getToggleState();

    if (over || b.hasKeyboardFocus (false))
    {
        g.setColour (raised);
        g.fillRoundedRectangle (area, 4.0f);
    }

    area.removeFromLeft (5.0f);
    drawStar (g, area.removeFromLeft (15.0f).withSizeKeepingCentre (15.0f, 15.0f), on, 0.9f);
    area.removeFromLeft (6.0f);
    g.setColour (on ? accent : text);
    g.setFont (font (14.0f));
    g.drawText (b.getButtonText(), area, juce::Justification::centredLeft);
}

void Theme::LookAndFeel::drawScrollbar (juce::Graphics& g, juce::ScrollBar&, int x, int y, int width, int height,
                                        bool vertical, int thumbStart, int thumbSize, bool over, bool down)
{
    const auto thumb = vertical ? juce::Rectangle<int> (x, thumbStart, width, thumbSize)
                                : juce::Rectangle<int> (thumbStart, y, thumbSize, height);
    g.setColour (dim.withAlpha (down ? 0.75f : over ? 0.55f : 0.32f));
    g.fillRoundedRectangle (thumb.toFloat().reduced (2.0f), 3.0f);
}

void Theme::LookAndFeel::drawCornerResizer (juce::Graphics& g, int w, int h, bool over, bool)
{
    g.setColour (dim.withAlpha (over ? 0.9f : 0.45f));
    for (float d : { 5.0f, 9.0f })
        g.drawLine ((float) w - d - 2.0f, (float) h - 3.0f, (float) w - 3.0f, (float) h - d - 2.0f, 1.0f);
}

void Theme::LookAndFeel::fillTextEditorBackground (juce::Graphics& g, int w, int h, juce::TextEditor& e)
{
    g.setColour (e.findColour (juce::TextEditor::backgroundColourId));
    g.fillRoundedRectangle (0.0f, 0.0f, (float) w, (float) h, 4.0f);
}

void Theme::LookAndFeel::drawTextEditorOutline (juce::Graphics& g, int w, int h, juce::TextEditor& e)
{
    g.setColour (e.findColour (e.hasKeyboardFocus (true) ? juce::TextEditor::focusedOutlineColourId
                                                         : juce::TextEditor::outlineColourId));
    g.drawRoundedRectangle (0.5f, 0.5f, (float) w - 1.0f, (float) h - 1.0f, 4.0f, 1.0f);
}
