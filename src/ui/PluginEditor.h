// La fenêtre de CMDR : l'écran ASCII façon terminal et l'invite de commande.
#pragma once

#include "../core/Engine.h"
#include "MonitorWindow.h"

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

namespace cmdr
{
class CmdrProcessor;

class CmdrEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit CmdrEditor (CmdrProcessor&);
    ~CmdrEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    // Pour l'outil de développement : rafraîchit l'écran sans attendre le minuteur.
    void refreshNow() { timerCallback(); }
    void typeCommand (const juce::String& text) { prompt.setText (text, false); if (prompt.onTextChange) prompt.onTextChange(); }

private:
    // Ligne de saisie : gère Entrée, Tab, flèches et Échap avant Ableton.
    class Prompt : public juce::TextEditor
    {
    public:
        explicit Prompt (CmdrEditor& e) : owner (e) {}
        bool keyPressed (const juce::KeyPress& key) override;

    private:
        CmdrEditor& owner;
    };

    void timerCallback() override;
    void submit();
    void complete();
    void recall (int direction);
    void applyZoom();
    void applyTheme();
    const Hotspot* hotspotAt (juce::Point<float> position) const;
    juce::Rectangle<int> rowBounds (int row) const;
    juce::Colour themeColour() const;

    CmdrProcessor& processor;
    Engine& engine;
    Prompt prompt { *this };

    juce::Typeface::Ptr typeface;
    juce::Font font { juce::FontOptions() };
    float charWidth = 8.0f;
    float lineHeight = 16.0f;
    float margin = 8.0f;

    Screen screen;
    MeterState meter;
    double peakHoldTime[2] { 0.0, 0.0 };
    double clipUntil = 0.0;

    std::vector<std::string> history;
    int historyIndex = -1;
    std::vector<std::string> completions;
    int completionIndex = -1;
    std::string completionBase;

    std::string hoverId;
    std::string dragId;
    float dragStartNormalised = 0.0f;
    int lastZoom = 0;
    bool focusedOnce = false;
    std::string appliedTheme;
    std::string paintedActive;

    std::unique_ptr<MonitorWindow> monitWindow;
    void updateMonitWindow();

    struct RowCache
    {
        std::string text;
        juce::GlyphArrangement glyphs;
        bool aligned = false;
    };
    std::vector<RowCache> rowCache;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CmdrEditor)
};
} // namespace cmdr
