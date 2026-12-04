#include "MonitorWindow.h"
#include "../plugin/PluginProcessor.h"

#include "CmdrAssets.h"

#include <cmath>

namespace cmdr
{
namespace
{
    constexpr float baseFontSize = 14.0f;
    constexpr int columns = Screen::innerWidth + 2;

    const juce::Colour background { 0xff050806 };
    const juce::Colour green { 0xff39ff7a };
    const juce::Colour amber { 0xffffb000 };
    const juce::Colour orange { 0xffffa31a };
    const juce::Colour red { 0xffff3b3b };

    // Fraction de la case remplie (depuis le bas) par les caractères de bloc, 0 si ce n'en est pas un.
    float blockFill (juce::juce_wchar c)
    {
        if (c >= 0x2581 && c <= 0x2588)
            return (float) (c - 0x2580) / 8.0f; // ▁ … █
        return 0.0f;
    }
} // namespace

MonitorComponent::MonitorComponent (CmdrProcessor& p, juce::Typeface::Ptr face)
    : processor (p), typeface (std::move (face))
{
    if (typeface == nullptr)
        typeface = juce::Typeface::createSystemTypefaceFor (CmdrAssets::DejaVuSansMono_ttf, (size_t) CmdrAssets::DejaVuSansMono_ttfSize);
    setOpaque (true);
    lines = renderMonitor (analyzer, processor.getEngine().monit);
    applyZoom();
    startTimerHz (30);
}

MonitorComponent::~MonitorComponent()
{
    stopTimer();
}

void MonitorComponent::applyZoom()
{
    lastZoom = processor.getEngine().settings.zoom;
    const float scale = (float) lastZoom / 100.0f;
    font = juce::Font (juce::FontOptions (typeface).withHeight (baseFontSize * scale));
    charWidth = juce::GlyphArrangement::getStringWidth (font, "0000000000") / 10.0f;
    lineHeight = std::ceil (font.getHeight() * 1.18f);
    margin = std::round (10.0f * scale);
    glyphs.clear();
    setSize ((int) std::ceil (margin * 2.0f + charWidth * (float) columns),
             (int) std::ceil (margin * 2.0f + lineHeight * (float) lines.size()));
}

void MonitorComponent::refreshNow()
{
    auto& engine = processor.getEngine();
    auto view = engine.monit;
    view.bpm = processor.getHostInfo().bpm;

    if (! view.frozen)
        analyzer.update (processor.monitorTap, juce::Time::getMillisecondCounterHiRes(), view.length);

    auto next = renderMonitor (analyzer, view);

    if (engine.settings.zoom != lastZoom || next.size() != lines.size())
    {
        lines = std::move (next);
        decoded.clear();
        applyZoom();
        repaint();
        return;
    }
    if (engine.settings.theme != lastTheme)
    {
        lastTheme = engine.settings.theme;
        repaint();
    }

    for (size_t row = 0; row < next.size(); ++row)
        if (next[row] != lines[row])
            repaint (rowBounds ((int) row));
    lines = std::move (next);
    decoded.clear();
}

juce::Rectangle<int> MonitorComponent::rowBounds (int row) const
{
    return juce::Rectangle<float> (0.0f, margin + lineHeight * (float) row, (float) getWidth(), lineHeight)
        .getSmallestIntegerContainer();
}

const juce::GlyphArrangement& MonitorComponent::glyphFor (juce::juce_wchar c)
{
    auto it = glyphs.find (c);
    if (it == glyphs.end())
    {
        juce::GlyphArrangement g;
        g.addLineOfText (font, juce::String::charToString (c), 0.0f, 0.0f);
        it = glyphs.emplace (c, std::move (g)).first;
    }
    return it->second;
}

void MonitorComponent::paint (juce::Graphics& g)
{
    g.fillAll (background);

    const auto& engine = processor.getEngine();
    const auto theme = engine.settings.theme == "amber" ? amber : green;
    const float ascent = font.getAscent();
    const auto clip = g.getClipBounds();

    if (decoded.size() != lines.size())
    {
        decoded.clear();
        for (const auto& l : lines)
            decoded.emplace_back (juce::CharPointer_UTF8 (l.c_str()));
    }

    for (size_t row = 0; row < decoded.size(); ++row)
    {
        const auto cell = rowBounds ((int) row);
        if (! clip.intersects (cell))
            continue;

        const auto& line = decoded[row];
        const float top = margin + lineHeight * (float) row;
        const float baseline = std::round (top + (lineHeight - font.getHeight()) * 0.5f + ascent);
        const bool corrLine = line.contains ("CORR");
        const int frozenAt = line.indexOf ("FROZEN");

        for (int col = 0; col < line.length(); ++col)
        {
            const auto c = line[col];
            if (c == ' ')
                continue;

            // Blocs dessinés en rectangles : les barres se touchent d'une ligne à l'autre.
            const float x0 = std::round (margin + charWidth * (float) col);
            const float x1 = std::round (margin + charWidth * (float) (col + 1));
            if (const float fill = blockFill (c); fill > 0.0f)
            {
                g.setColour (theme.withAlpha (0.85f));
                const float h = std::round (lineHeight * fill);
                g.fillRect (x0, top + lineHeight - h, x1 - x0 - 1.0f, h);
                continue;
            }
            if (c == 0x2580 || c == 0x2584) // ▀ ▄
            {
                g.setColour (theme.withAlpha (0.85f));
                const float half = std::round (lineHeight * 0.5f);
                g.fillRect (x0, c == 0x2580 ? top : top + half, x1 - x0, c == 0x2580 ? half : lineHeight - half);
                continue;
            }
            if (c == 0x2594) // ▔ : crête maintenue du spectre
            {
                g.setColour (orange);
                g.fillRect (x0, top, x1 - x0 - 1.0f, std::max (2.0f, std::round (lineHeight / 8.0f)));
                continue;
            }

            juce::Colour colour = theme;
            if (c >= 0x2500 && c <= 0x257F)
                colour = theme.withAlpha (0.55f);
            else if (c == 0x00B7) // ·
                colour = theme.withAlpha (0.3f);
            else if (c == 0x25CF && corrLine) // ●
                colour = analyzer.correlation < 0.0f ? red : theme;
            else if (frozenAt >= 0 && col >= frozenAt - 3 && col < frozenAt + 6)
                colour = orange;

            g.setColour (colour);
            glyphFor (c).draw (g, juce::AffineTransform::translation (x0, baseline));
        }
    }
}

// ---------------------------------------------------------------- Fenêtre

MonitorWindow::MonitorWindow (CmdrProcessor& p, juce::Typeface::Ptr face, std::function<void()> closeCallback)
    : juce::DocumentWindow ("CMDR monit", background, juce::DocumentWindow::closeButton),
      onClose (std::move (closeCallback))
{
    setUsingNativeTitleBar (true);
    setResizable (false, false);
    setContentOwned (new MonitorComponent (p, std::move (face)), true);
    // Reste au-dessus d'Ableton, comme la fenêtre du plugin ; elle se cache
    // quand on passe à une autre appli (voir CmdrEditor::updateMonitWindow).
    setAlwaysOnTop (true);
}

void MonitorWindow::closeButtonPressed()
{
    if (onClose)
        onClose();
}

void MonitorWindow::placeBeside (juce::Component* beside)
{
    if (beside == nullptr)
    {
        centreWithSize (getWidth(), getHeight());
        return;
    }

    const auto anchor = beside->getScreenBounds();
    const auto* display = juce::Desktop::getInstance().getDisplays().getDisplayForRect (anchor);
    const auto area = display != nullptr ? display->userArea : anchor;

    auto bounds = getBounds().withPosition (anchor.getRight() + 8, anchor.getY());
    if (bounds.getRight() > area.getRight())
        bounds.setX (anchor.getX() - bounds.getWidth() - 8);
    if (bounds.getX() < area.getX())
        bounds.setX (area.getRight() - bounds.getWidth());
    setBounds (bounds.constrainedWithin (area));
}
} // namespace cmdr
