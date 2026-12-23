#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "SampleData.h"

namespace Theme
{
    const juce::Colour background { 0xff111315 }, panel { 0xff191c1f }, raised { 0xff262a2f },
                       line { 0xff2c3136 }, text { 0xffe6e8ea }, dim { 0xff969da5 },
                       accent { 0xfff0b542 }, selection { 0xff2f3a44 }, danger { 0xfff08a78 };

    juce::Colour categoryColour (Category);

    // Police embarquée (Roboto semi-condensée) : même rendu sur tous les PC,
    // chiffres alignés, et plus de place pour les longs noms de samples.
    juce::Font font (float height, bool bold = false);

    void drawStar (juce::Graphics&, juce::Rectangle<float> area, bool filled, float outlineAlpha = 0.5f);
    void drawLogo (juce::Graphics&, juce::Rectangle<float> area);

    juce::String number (int);                          // 300 000
    juce::String number (double, int decimals);         // 7,65
    juce::String duration (double seconds);

    class LookAndFeel : public juce::LookAndFeel_V4
    {
    public:
        LookAndFeel();

        juce::Font getTextButtonFont (juce::TextButton&, int) override          { return font (14.0f); }
        juce::Font getPopupMenuFont() override                                  { return font (15.0f); }
        juce::Font getAlertWindowTitleFont() override                           { return font (18.0f, true); }
        juce::Font getAlertWindowMessageFont() override                         { return font (15.0f); }
        juce::Font getAlertWindowFont() override                                { return font (14.0f); }

        void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool, bool) override;
        void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool, bool) override;
        void drawTableHeaderBackground (juce::Graphics&, juce::TableHeaderComponent&) override;
        void drawTableHeaderColumn (juce::Graphics&, juce::TableHeaderComponent&, const juce::String&,
                                    int, int, int, bool, bool, int) override;
        void drawLinearSlider (juce::Graphics&, int, int, int, int, float, float, float,
                               juce::Slider::SliderStyle, juce::Slider&) override;
        int getSliderThumbRadius (juce::Slider&) override                       { return 7; }
        void drawScrollbar (juce::Graphics&, juce::ScrollBar&, int, int, int, int, bool, int, int, bool, bool) override;
        void drawCornerResizer (juce::Graphics&, int, int, bool, bool) override;
        void fillTextEditorBackground (juce::Graphics&, int, int, juce::TextEditor&) override;
        void drawTextEditorOutline (juce::Graphics&, int, int, juce::TextEditor&) override;
    };
}
