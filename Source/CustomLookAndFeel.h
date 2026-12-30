#pragma once
#include <juce_audio_utils/juce_audio_utils.h>

/**  Dos temas: ROJO (como la maqueta) y CIAN/AMBAR (como el texto del encargo). */
struct Theme
{
    juce::Colour primary, warm, hot;

    static Theme red()  { return { juce::Colour (0xffff3b3b), juce::Colour (0xffff5a4f), juce::Colour (0xffff3b3b) }; }
    static Theme cyan() { return { juce::Colour (0xff00e5ff), juce::Colour (0xffff9100), juce::Colour (0xffff5a1f) }; }
};

/** Todo el dibujo es vectorial: no se usa ninguna imagen externa. */
class CustomLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    CustomLookAndFeel() { setTheme (Theme::red()); }

    void setTheme (const Theme& t)
    {
        theme = t;
        setColour (juce::PopupMenu::backgroundColourId, juce::Colour (0xff15161a));
        setColour (juce::PopupMenu::highlightedBackgroundColourId, t.primary.withAlpha (0.25f));
        setColour (juce::ComboBox::textColourId, t.primary);
        setColour (juce::ComboBox::arrowColourId, t.primary);
        setColour (juce::BubbleComponent::backgroundColourId, juce::Colour (0xff0b0c0f));
        setColour (juce::BubbleComponent::outlineColourId, t.primary.withAlpha (0.7f));
        setColour (juce::TooltipWindow::textColourId, juce::Colours::white);
    }

    Theme theme;

    static juce::Font font (float height, bool bold = true)
    {
        return juce::Font (juce::FontOptions (height, bold ? juce::Font::bold : juce::Font::plain));
    }

    static void drawScrew (juce::Graphics& g, float x, float y)
    {
        g.setGradientFill ({ juce::Colour (0xff6a6d73), x - 5, y - 5, juce::Colour (0xff1b1c20), x + 5, y + 5, false });
        g.fillEllipse (x - 5, y - 5, 10, 10);
        g.setColour (juce::Colour (0xff0c0d0f));
        g.drawLine (x - 3, y + 2, x + 3, y - 2, 1.5f);
    }

    /** Segmento LED con resplandor. */
    static void drawLed (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c, bool on)
    {
        if (on)
        {
            g.setColour (c.withAlpha (0.22f));
            g.fillRoundedRectangle (r.expanded (1.5f), 2.0f);
        }
        g.setColour (on ? c : c.withAlpha (0.12f));
        g.fillRoundedRectangle (r, 1.0f);
    }

    void drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos,
                           float startAngle, float endAngle, juce::Slider& slider) override
    {
        const auto bounds = juce::Rectangle<int> (x, y, w, h).toFloat();
        const float radius = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f - 3.0f;
        const auto centre = bounds.getCentre();
        const float angle = startAngle + pos * (endAngle - startAngle);
        const auto colour = slider.findColour (juce::Slider::rotarySliderFillColourId);
        const bool big = radius > 50.0f;

        if (big)   // halo del control DRIVE
        {
            juce::ColourGradient halo (colour.withAlpha (0.35f), centre.x, centre.y,
                                       colour.withAlpha (0.0f), centre.x + radius + 3.0f, centre.y, true);
            g.setGradientFill (halo);
            g.fillEllipse (bounds.withSizeKeepingCentre ((radius + 3) * 2, (radius + 3) * 2));
        }

        const float arcR = radius - 2.0f, thickness = big ? 5.0f : 3.5f;
        juce::Path track, value;
        track.addCentredArc (centre.x, centre.y, arcR, arcR, 0.0f, startAngle, endAngle, true);
        value.addCentredArc (centre.x, centre.y, arcR, arcR, 0.0f, startAngle, angle, true);

        g.setColour (juce::Colour (0xff08090b));
        g.strokePath (track, juce::PathStrokeType (thickness + 2.0f));
        g.setColour (colour.withAlpha (0.22f));
        g.strokePath (value, juce::PathStrokeType (thickness + 4.0f));
        g.setColour (colour);
        g.strokePath (value, juce::PathStrokeType (thickness));

        const float cap = radius - (big ? 12.0f : 8.0f);
        const auto capArea = juce::Rectangle<float> (cap * 2, cap * 2).withCentre (centre);

        g.setColour (juce::Colours::black.withAlpha (0.55f));
        g.fillEllipse (capArea.translated (0, 3));
        g.setGradientFill ({ juce::Colour (0xff6b6e75), centre.x - cap * 0.6f, centre.y - cap,
                             juce::Colour (0xff17181c), centre.x + cap * 0.4f, centre.y + cap, false });
        g.fillEllipse (capArea);
        g.setGradientFill ({ juce::Colour (0xff2b2d32), centre.x, centre.y - cap,
                             juce::Colour (0xff55585f), centre.x, centre.y + cap, false });
        g.fillEllipse (capArea.reduced (cap * 0.18f));
        g.setColour (juce::Colours::white.withAlpha (0.12f));
        g.drawEllipse (capArea.reduced (0.5f), 1.0f);

        juce::Path pointer;
        pointer.addRoundedRectangle (-1.5f, -cap + 2.0f, 3.0f, cap * 0.45f, 1.5f);
        g.setColour (colour.brighter (0.3f));
        g.fillPath (pointer, juce::AffineTransform::rotation (angle).translated (centre.x, centre.y));
    }

    void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&, bool over, bool down) override
    {
        const auto r = b.getLocalBounds().toFloat().reduced (1.5f);
        const bool lit = b.getToggleState();

        if (lit)
        {
            g.setColour (theme.primary.withAlpha (0.3f));
            g.fillRoundedRectangle (r.expanded (1.5f), 5.0f);
        }
        g.setGradientFill ({ lit ? theme.primary : juce::Colour (0xff33353b), 0, r.getY(),
                             lit ? theme.primary.darker (0.35f) : juce::Colour (0xff1c1d21), 0, r.getBottom(), false });
        g.fillRoundedRectangle (r, 4.0f);
        g.setColour (juce::Colours::white.withAlpha (over || down ? 0.35f : 0.12f));
        g.drawRoundedRectangle (r, 4.0f, 1.0f);
    }

    void drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool) override
    {
        g.setFont (font (11.5f));
        const auto base = b.getToggleState() ? juce::Colour (0xff0b0c0f) : juce::Colour (0xffd6d8dc);
        g.setColour (base.withMultipliedAlpha (b.isEnabled() ? 1.0f : 0.35f));
        g.drawFittedText (b.getButtonText(), b.getLocalBounds().reduced (3), juce::Justification::centred, 1);
    }

    void drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox&) override
    {
        const auto r = juce::Rectangle<int> (w, h).toFloat().reduced (1.0f);
        g.setColour (juce::Colour (0xff08090b));
        g.fillRoundedRectangle (r, 4.0f);
        g.setColour (theme.primary.withAlpha (0.35f));
        g.drawRoundedRectangle (r, 4.0f, 1.0f);

        juce::Path arrow;
        const float cx = (float) w - 14.0f, cy = (float) h * 0.5f;
        arrow.addTriangle (cx - 5, cy - 2, cx + 5, cy - 2, cx, cy + 5);
        g.setColour (theme.primary);
        g.fillPath (arrow);
    }

    juce::Font getComboBoxFont (juce::ComboBox&) override  { return font (13.0f); }
    juce::Font getPopupMenuFont() override                 { return font (13.0f); }
    juce::Font getSliderPopupFont (juce::Slider&) override { return font (13.0f); }
};
