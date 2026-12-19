#include "PluginEditor.h"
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
    const juce::Colour meterGreen { 0xff2ee66b };
    const juce::Colour meterOrange { 0xffffa31a };
    const juce::Colour meterRed { 0xffff3b3b };

    bool isBoxChar (juce::juce_wchar c)
    {
        return c >= 0x2500 && c <= 0x257F;
    }

    float toDb (float gain)
    {
        return gain > 1.0e-5f ? juce::Decibels::gainToDecibels (gain) : -100.0f;
    }
} // namespace

bool CmdrEditor::Prompt::keyPressed (const juce::KeyPress& key)
{
    if (key.getKeyCode() != juce::KeyPress::tabKey)
        owner.completionIndex = -1;

    if (key == juce::KeyPress::returnKey)
    {
        owner.submit();
        return true;
    }
    if (key == juce::KeyPress::tabKey)
    {
        owner.complete();
        return true;
    }
    if (key == juce::KeyPress::upKey)
    {
        owner.recall (-1);
        return true;
    }
    if (key == juce::KeyPress::downKey)
    {
        owner.recall (1);
        return true;
    }
    if (key == juce::KeyPress::pageDownKey || key == juce::KeyPress::pageUpKey)
    {
        owner.engine.scroll (key == juce::KeyPress::pageDownKey ? 10 : -10);
        return true;
    }
    if (key == juce::KeyPress::escapeKey)
    {
        setText ({}, false);
        owner.engine.goHome();
        return true;
    }

    return juce::TextEditor::keyPressed (key);
}

CmdrEditor::CmdrEditor (CmdrProcessor& p)
    : AudioProcessorEditor (p), processor (p), engine (p.getEngine())
{
    typeface = juce::Typeface::createSystemTypefaceFor (CmdrAssets::DejaVuSansMono_ttf, (size_t) CmdrAssets::DejaVuSansMono_ttfSize);

    prompt.setMultiLine (false);
    prompt.setReturnKeyStartsNewLine (false);
    prompt.setTabKeyUsedAsCharacter (false);
    prompt.setScrollbarsShown (false);
    prompt.setPopupMenuEnabled (true);
    prompt.setSelectAllWhenFocused (false);
    prompt.setIndents (0, 0);
    prompt.setBorder ({});
    prompt.setColour (juce::TextEditor::backgroundColourId, juce::Colours::transparentBlack);
    prompt.setColour (juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
    prompt.setColour (juce::TextEditor::focusedOutlineColourId, juce::Colours::transparentBlack);
    prompt.setColour (juce::TextEditor::shadowColourId, juce::Colours::transparentBlack);
    addAndMakeVisible (prompt);

    // Le « / » est mis d'office dès qu'on commence à écrire.
    prompt.onTextChange = [this]
    {
        const auto text = prompt.getText();
        if (text.isNotEmpty() && ! text.startsWithChar ('/'))
        {
            prompt.setText ("/" + text.trimStart(), false);
            prompt.moveCaretToEnd();
        }
    };

    setWantsKeyboardFocus (false);
    setOpaque (true);
    applyTheme();

    screen = engine.render (processor.getHostInfo(), meter, {}, 0.0);
    applyZoom();

    startTimerHz (30);
}

CmdrEditor::~CmdrEditor()
{
    stopTimer();
    monitWindow.reset();
    processor.monitorTap.enabled.store (false);
}

void CmdrEditor::updateMonitWindow()
{
    // La fenêtre /monit suit l'état du moteur ; elle se ferme avec le plugin
    // et revient à sa réouverture.
    processor.monitorTap.source.store (engine.monit.source);
    processor.monitorTap.enabled.store (engine.monitOpen);

    if (engine.monitOpen && monitWindow == nullptr && isShowing())
    {
        monitWindow = std::make_unique<MonitorWindow> (processor, typeface, [this] { engine.monitOpen = false; });
        monitWindow->placeBeside (getTopLevelComponent());
        monitWindow->setVisible (true);
    }
    else if (! engine.monitOpen && monitWindow != nullptr)
    {
        monitWindow.reset();
    }

    // Au premier plan seulement quand Ableton l'est (et que le plugin est affiché) :
    // après un Alt+Tab vers une autre appli, la fenêtre se cache, puis revient.
    if (monitWindow != nullptr)
    {
        const bool show = isShowing() && juce::Process::isForegroundProcess();
        if (monitWindow->isVisible() != show)
            monitWindow->setVisible (show);
    }
}

juce::Colour CmdrEditor::themeColour() const
{
    return engine.settings.theme == "amber" ? amber : green;
}

void CmdrEditor::applyTheme()
{
    // Ne touche à la ligne de saisie que si le thème change : la recolorer
    // à chaque image la faisait redessiner en boucle et ralentissait la frappe.
    if (engine.settings.theme == appliedTheme)
        return;
    appliedTheme = engine.settings.theme;
    repaint();

    const auto c = themeColour();
    prompt.setColour (juce::TextEditor::textColourId, c);
    prompt.setColour (juce::TextEditor::highlightColourId, c.withAlpha (0.3f));
    prompt.setColour (juce::TextEditor::highlightedTextColourId, c);
    prompt.setColour (juce::CaretComponent::caretColourId, c);
    prompt.applyColourToAllText (c);
}

void CmdrEditor::applyZoom()
{
    lastZoom = engine.settings.zoom;
    const float scale = (float) lastZoom / 100.0f;

    font = juce::Font (juce::FontOptions (typeface).withHeight (baseFontSize * scale));
    charWidth = juce::GlyphArrangement::getStringWidth (font, "0000000000") / 10.0f;
    lineHeight = std::ceil (font.getHeight() * 1.18f);
    margin = std::round (10.0f * scale);

    prompt.setFont (font);
    prompt.applyFontToAllText (font);
    rowCache.clear();

    const int rows = (int) screen.lines.size();
    setSize ((int) std::ceil (margin * 2.0f + charWidth * (float) columns),
             (int) std::ceil (margin * 2.0f + lineHeight * (float) rows));
}

void CmdrEditor::resized()
{
    const float x = margin + charWidth * (float) screen.promptCol;
    const float y = margin + lineHeight * (float) screen.promptRow;
    const float width = charWidth * (float) (columns - 1 - screen.promptCol);
    prompt.setBounds (juce::Rectangle<float> (x, y, width, lineHeight).toNearestInt());
}

void CmdrEditor::timerCallback()
{
    const double now = juce::Time::getMillisecondCounterHiRes();

    // Vumètre : monte tout de suite, redescend doucement (environ 20 dB/s).
    for (int ch = 0; ch < 2; ++ch)
    {
        const float peakGain = processor.levels.peak[ch].exchange (0.0f);
        const float rmsDb = toDb (processor.levels.rms[ch].load());
        const float peakDb = toDb (peakGain);

        meter.rmsDb[ch] = rmsDb >= meter.rmsDb[ch] ? rmsDb : std::max (rmsDb, meter.rmsDb[ch] - 0.7f);

        if (peakDb >= meter.peakHoldDb[ch] || now - peakHoldTime[ch] > 2000.0)
        {
            if (peakDb >= meter.peakHoldDb[ch])
                peakHoldTime[ch] = now;
            meter.peakHoldDb[ch] = peakDb >= meter.peakHoldDb[ch] ? peakDb : std::max (peakDb, meter.peakHoldDb[ch] - 1.0f);
        }

        if (peakGain >= 1.0f)
            clipUntil = now + 1500.0;
    }
    meter.clip = now < clipUntil;

    if (engine.settings.zoom != lastZoom)
        applyZoom();
    applyTheme();

    const auto& active = dragId.empty() ? hoverId : dragId;
    auto next = engine.render (processor.getHostInfo(), meter, active, now);
    const bool layoutChanged = next.promptRow != screen.promptRow || next.lines.size() != screen.lines.size();
    const bool highlightChanged = active != paintedActive || next.hotspots.size() != screen.hotspots.size();
    paintedActive = active;

    if (layoutChanged)
    {
        screen = std::move (next);
        resized();
        repaint();
    }
    else
    {
        // Redessine seulement les lignes qui ont changé (le vumètre, l'en-tête…),
        // jamais la ligne de saisie si elle n'a pas bougé.
        for (size_t row = 0; row < next.lines.size(); ++row)
            if (highlightChanged || next.lines[row] != screen.lines[row])
                repaint (rowBounds ((int) row));
        screen = std::move (next);
    }

    updateMonitWindow();

    if (! focusedOnce && isShowing())
    {
        focusedOnce = true;
        prompt.grabKeyboardFocus();
    }
}

void CmdrEditor::paint (juce::Graphics& g)
{
    g.fillAll (background);
    g.setFont (font);

    const auto theme = themeColour();
    const float ascent = font.getAscent();

    // Surligne le potard survolé ou tourné.
    const auto& active = dragId.empty() ? hoverId : dragId;
    for (const auto& h : screen.hotspots)
    {
        if (h.paramId == active)
        {
            g.setColour (theme.withAlpha (0.12f));
            g.fillRect (margin + charWidth * (float) h.col, margin + lineHeight * (float) h.row,
                        charWidth * (float) h.width, lineHeight * (float) h.height);
        }
    }

    const auto clip = g.getClipBounds();
    for (size_t row = 0; row < screen.lines.size(); ++row)
    {
        if (! clip.intersects (rowBounds ((int) row)))
            continue;

        const juce::String line (juce::CharPointer_UTF8 (screen.lines[row].c_str()));
        const float baseline = margin + lineHeight * (float) row + (lineHeight - font.getHeight()) * 0.5f + ascent;

        // Mise en forme du texte une seule fois par ligne et par changement
        // (c'est l'étape coûteuse), puis chaque glyphe est calé sur sa colonne.
        if (rowCache.size() < screen.lines.size())
            rowCache.resize (screen.lines.size());
        auto& cache = rowCache[row];
        if (cache.text != screen.lines[row])
        {
            cache.text = screen.lines[row];
            cache.glyphs.clear();
            cache.glyphs.addLineOfText (font, line, 0.0f, 0.0f);
            cache.aligned = cache.glyphs.getNumGlyphs() == line.length();
            if (cache.aligned)
            {
                for (int i = 0; i < cache.glyphs.getNumGlyphs(); ++i)
                {
                    auto& glyph = cache.glyphs.getGlyph (i);
                    glyph.moveBy (std::round (margin + charWidth * (float) i) - glyph.getLeft(), std::round (baseline) - glyph.getBaselineY());
                }
            }
        }

        const int clipIndex = line.indexOf ("CLIP");
        const bool isMeterLine = line.containsChar (0x2595); // ▕ : seules les lignes du vumètre sont en couleurs

        auto colourFor = [&] (int col, juce::juce_wchar c) -> juce::Colour
        {
            if (isMeterLine && c == 0x2588) return meterGreen;        // █
            if (isMeterLine && c == 0x2593) return meterOrange;       // ▓
            if (isMeterLine && c == 0x2592) return meterRed;          // ▒
            if (isMeterLine && c == 0x2591) return theme.withAlpha (0.25f); // ░
            if (isBoxChar (c)) return theme.withAlpha (0.55f);
            if (isMeterLine && clipIndex >= 0 && col >= clipIndex && col < clipIndex + 4) return meterRed;
            return theme;
        };

        if (cache.aligned)
        {
            juce::Colour current = juce::Colours::transparentBlack;
            for (int col = 0; col < line.length(); ++col)
            {
                const auto c = line[col];
                if (c == ' ')
                    continue;
                const auto colour = colourFor (col, c);
                if (colour != current)
                {
                    g.setColour (colour);
                    current = colour;
                }
                cache.glyphs.getGlyph (col).draw (g);
            }
            continue;
        }

        // Secours (glyphes composés ou police de remplacement) : un caractère à la fois.
        for (int col = 0; col < line.length(); ++col)
        {
            const auto c = line[col];
            if (c == ' ')
                continue;
            g.setColour (colourFor (col, c));
            g.drawSingleLineText (juce::String::charToString (c), (int) std::round (margin + charWidth * (float) col), (int) std::round (baseline));
        }
    }
}

juce::Rectangle<int> CmdrEditor::rowBounds (int row) const
{
    return juce::Rectangle<float> (0.0f, margin + lineHeight * (float) row, (float) getWidth(), lineHeight)
        .getSmallestIntegerContainer();
}

const Hotspot* CmdrEditor::hotspotAt (juce::Point<float> position) const
{
    const int row = (int) std::floor ((position.y - margin) / lineHeight);
    const int col = (int) std::floor ((position.x - margin) / charWidth);

    for (const auto& h : screen.hotspots)
        if (row >= h.row && row < h.row + h.height && col >= h.col && col < h.col + h.width)
            return &h;

    return nullptr;
}

void CmdrEditor::mouseMove (const juce::MouseEvent& e)
{
    const auto* h = hotspotAt (e.position);
    hoverId = h != nullptr ? h->paramId : std::string();
    setMouseCursor (h == nullptr ? juce::MouseCursor::NormalCursor
                                 : (Engine::isStepId (h->paramId) || Engine::isActionId (h->paramId) ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::UpDownResizeCursor));
}

void CmdrEditor::mouseExit (const juce::MouseEvent&)
{
    hoverId.clear();
}

void CmdrEditor::mouseDown (const juce::MouseEvent& e)
{
    const auto* h = hotspotAt (e.position);
    if (h == nullptr)
    {
        prompt.grabKeyboardFocus();
        return;
    }

    if (Engine::isStepId (h->paramId))
    {
        engine.toggleStep (h->paramId);
        return;
    }

    if (Engine::isActionId (h->paramId))
    {
        engine.clickAction (h->paramId);
        return;
    }

    const auto* spec = findParam (h->paramId);
    if (spec == nullptr)
        return;

    const float current = processor.getState().getRawParameterValue (spec->id)->load();

    if (spec->isChoice())
    {
        // Un clic passe à l'option suivante.
        engine.beginEdit (spec->id);
        const float next = current + 1.0f > spec->max ? spec->min : current + 1.0f;
        engine.setFromUi (spec->id, next);
        engine.endEdit (spec->id);
        return;
    }

    dragId = spec->id;
    dragStartNormalised = spec->toNormalised (current);
    engine.beginEdit (dragId);
}

void CmdrEditor::mouseDrag (const juce::MouseEvent& e)
{
    if (dragId.empty())
        return;

    if (const auto* spec = findParam (dragId))
    {
        // 200 pixels pour toute la course, 1000 avec Maj pour le réglage fin.
        const float travel = e.mods.isShiftDown() ? 1000.0f : 200.0f;
        const float n = dragStartNormalised - (float) e.getDistanceFromDragStartY() / travel;
        engine.setFromUi (dragId, spec->fromNormalised (juce::jlimit (0.0f, 1.0f, n)));
    }
}

void CmdrEditor::mouseUp (const juce::MouseEvent&)
{
    if (! dragId.empty())
        engine.endEdit (dragId);
    dragId.clear();
    prompt.grabKeyboardFocus();
}

void CmdrEditor::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (const auto* h = hotspotAt (e.position))
        engine.resetToDefault (h->paramId);
}

void CmdrEditor::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    const auto* h = hotspotAt (e.position);
    if (h == nullptr)
    {
        engine.scroll (wheel.deltaY > 0 ? -3 : 3);
        return;
    }

    if (const auto* spec = findParam (h->paramId); spec != nullptr && ! spec->isChoice())
    {
        const float current = processor.getState().getRawParameterValue (spec->id)->load();
        const float step = (e.mods.isShiftDown() ? 0.005f : 0.03f) * (wheel.deltaY > 0 ? 1.0f : -1.0f);
        engine.beginEdit (spec->id);
        engine.setFromUi (spec->id, spec->fromNormalised (spec->toNormalised (current) + step));
        engine.endEdit (spec->id);
    }
}

void CmdrEditor::submit()
{
    const auto line = prompt.getText().trim().toStdString();
    prompt.setText ({}, false);
    historyIndex = -1;

    if (line.empty())
        return;

    if (history.empty() || history.back() != line)
        history.push_back (line);
    if (history.size() > 100)
        history.erase (history.begin());

    if (line == "/art reload" || line == "/art rescan")
    {
        processor.getArt().reload();
        engine.execute ("/art");
        return;
    }

    engine.execute (line);
}

void CmdrEditor::recall (int direction)
{
    if (history.empty())
        return;

    if (historyIndex < 0)
        historyIndex = (int) history.size();

    historyIndex = juce::jlimit (0, (int) history.size(), historyIndex + direction);
    prompt.setText (historyIndex < (int) history.size() ? juce::String (history[(size_t) historyIndex]) : juce::String(), false);
    prompt.moveCaretToEnd();
}

void CmdrEditor::complete()
{
    if (completionIndex < 0)
    {
        completionBase = prompt.getText().toStdString();
        completions = engine.complete (completionBase);
        if (completions.empty())
            return;
        completionIndex = 0;
    }
    else
    {
        completionIndex = (completionIndex + 1) % (int) completions.size();
    }

    prompt.setText (juce::String (completions[(size_t) completionIndex]), false);
    prompt.moveCaretToEnd();
}
} // namespace cmdr
