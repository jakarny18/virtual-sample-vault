#include "PreviewBar.h"

const char* const PreviewBar::dragId = "vsv-current";

PreviewBar::PreviewBar (PreviewEngine& e) : engine (e)
{
    setTooltip (utf8 ("Clic : aller à cet endroit. Glisser : envoyer le sample vers Live."));
}

void PreviewBar::show (const Info& i)
{
    info = i;
    dragged = false;
    repaint();
}

void PreviewBar::update()
{
    auto latest = engine.getWaveform();
    const bool nowPlaying = engine.isPlaying();
    const float nowAt = nowPlaying ? engine.getProgress() : 0.0f;

    if (latest != waveform || nowPlaying != playing)
    {
        waveform = std::move (latest);
        repaint();
    }
    else if (nowPlaying && ! juce::approximatelyEqual (nowAt, position))
    {
        // Seule la bande balayée est redessinée.
        const auto area = waveArea();
        const int a = area.getX() + (int) (juce::jmin (position, nowAt) * (float) area.getWidth()) - 3;
        const int b = area.getX() + (int) (juce::jmax (position, nowAt) * (float) area.getWidth()) + 4;
        repaint (a, area.getY(), b - a, area.getHeight());
    }

    playing = nowPlaying;
    position = nowAt;
}

void PreviewBar::paint (juce::Graphics& g)
{
    auto top = getLocalBounds().removeFromTop (20);

    if (info.path.isEmpty())
    {
        g.setColour (Theme::dim);
        g.setFont (Theme::font (14.0f));
        g.drawText (utf8 ("Choisis un sample pour l'écouter. Les flèches Haut et Bas passent au suivant."), getLocalBounds(),
                    juce::Justification::centred);
        return;
    }

    if (g.getClipBounds().intersects (top))
    {
        const auto nameFont = Theme::font (15.0f, true);
        const int nameWidth = juce::jmin (juce::roundToInt (std::ceil (juce::GlyphArrangement::getStringWidth (nameFont, info.name))) + 2,
                                          top.getWidth() * 3 / 5);
        g.setColour (Theme::text);
        g.setFont (nameFont);
        g.drawText (info.name, top.removeFromLeft (nameWidth), juce::Justification::centredLeft, true);
        top.removeFromLeft (12);
        g.setColour (Theme::dim);
        g.setFont (Theme::font (13.5f));
        g.drawText (info.details, top, juce::Justification::centredLeft, true);
    }

    const auto area = waveArea().toFloat();
    const float centre = area.getCentreY(), half = area.getHeight() * 0.5f - 1.0f;
    g.setColour (Theme::background);
    g.fillRoundedRectangle (area, 3.0f);

    if (waveform == nullptr || waveform->path != info.path)
        return;

    // Une colonne par pixel, normalisée pour que les samples faibles restent lisibles.
    float peak = 0.05f;
    for (int i = 0; i < waveform->binsReady; ++i)
        peak = juce::jmax (peak, -waveform->low[(size_t) i], waveform->high[(size_t) i]);

    const auto colour = Theme::categoryColour (info.category);
    const float playheadX = area.getX() + position * area.getWidth();
    const auto clip = g.getClipBounds();
    const int width = (int) area.getWidth();
    juce::RectangleList<float> before, after;

    for (int x = juce::jmax (0, clip.getX() - (int) area.getX()); x < width && (float) x + area.getX() < (float) clip.getRight(); ++x)
    {
        const int from = x * Waveform::numBins / width;
        const int to = juce::jmax (from + 1, (x + 1) * Waveform::numBins / width);

        if (to > waveform->binsReady)
            break;

        float low = 0.0f, high = 0.0f;
        for (int i = from; i < to; ++i)
        {
            low = juce::jmin (low, waveform->low[(size_t) i]);
            high = juce::jmax (high, waveform->high[(size_t) i]);
        }

        const float px = area.getX() + (float) x;
        const float y1 = centre - high / peak * half, y2 = centre - low / peak * half;
        (playing && px < playheadX ? before : after).addWithoutMerging ({ px, y1, 1.0f, juce::jmax (1.0f, y2 - y1) });
    }

    g.setColour (playing ? colour.withAlpha (0.42f) : colour.withAlpha (0.8f));
    g.fillRectList (after);
    g.setColour (colour);
    g.fillRectList (before);

    if (playing)
    {
        g.setColour (Theme::text);
        g.fillRect (playheadX, area.getY(), 1.5f, area.getHeight());
    }

    if (hoverX >= 0)
    {
        g.setColour (Theme::text.withAlpha (0.35f));
        g.fillRect ((float) hoverX, area.getY(), 1.0f, area.getHeight());
    }
}

void PreviewBar::mouseMove (const juce::MouseEvent& e)
{
    hoverX = info.path.isNotEmpty() && waveArea().contains (e.getPosition()) ? e.x : -1;
    repaint (waveArea());
}

void PreviewBar::mouseExit (const juce::MouseEvent&)
{
    hoverX = -1;
    repaint (waveArea());
}

void PreviewBar::mouseDrag (const juce::MouseEvent& e)
{
    if (info.path.isEmpty() || dragged || e.getDistanceFromDragStart() < 5)
        return;

    dragged = true;

    if (auto* container = juce::DragAndDropContainer::findParentDragContainerFor (this))
    {
        // Image de glisser : le nom du sample, plus lisible qu'une copie de la forme d'onde.
        const auto labelFont = Theme::font (14.0f, true);
        const int width = juce::jmin (360, juce::roundToInt (juce::GlyphArrangement::getStringWidth (labelFont, info.name)) + 24);
        juce::Image image (juce::Image::ARGB, width * 2, 52, true);
        {
            juce::Graphics ig (image);
            ig.addTransform (juce::AffineTransform::scale (2.0f));
            ig.setColour (Theme::categoryColour (info.category));
            ig.fillRoundedRectangle (0.0f, 0.0f, (float) width, 26.0f, 4.0f);
            ig.setColour (Theme::background);
            ig.setFont (labelFont);
            ig.drawText (info.name, 12, 0, width - 24, 26, juce::Justification::centredLeft, true);
        }
        container->startDragging (dragId, this, juce::ScaledImage (image, 2.0), true, nullptr, &e.source);
    }
}

void PreviewBar::mouseUp (const juce::MouseEvent& e)
{
    if (! std::exchange (dragged, false) && info.path.isNotEmpty() && waveArea().contains (e.getPosition()) && onSeek)
        onSeek ((float) (e.x - waveArea().getX()) / (float) juce::jmax (1, waveArea().getWidth()));
}
