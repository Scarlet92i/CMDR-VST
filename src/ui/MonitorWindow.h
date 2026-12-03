// La fenêtre /monit : spectre, scope et mesures du son, en ASCII,
// à côté de la fenêtre principale de CMDR.
#pragma once

#include "../core/Monitor.h"

#include <functional>
#include <map>
#include <juce_gui_basics/juce_gui_basics.h>

namespace cmdr
{
class CmdrProcessor;

class MonitorComponent : public juce::Component, private juce::Timer
{
public:
    // Police nulle : la police intégrée est chargée.
    MonitorComponent (CmdrProcessor&, juce::Typeface::Ptr = nullptr);
    ~MonitorComponent() override;

    void paint (juce::Graphics&) override;

    // Relit le son et redessine (aussi utilisé par l'outil de développement).
    void refreshNow();

private:
    void timerCallback() override { refreshNow(); }
    void applyZoom();
    juce::Rectangle<int> rowBounds (int row) const;
    const juce::GlyphArrangement& glyphFor (juce::juce_wchar c);

    CmdrProcessor& processor;
    juce::Typeface::Ptr typeface;
    juce::Font font { juce::FontOptions() };
    float charWidth = 8.0f, lineHeight = 16.0f, margin = 8.0f;
    int lastZoom = 0;
    std::string lastTheme;

    MonitorAnalyzer analyzer;
    std::vector<std::string> lines;
    std::vector<juce::String> decoded;
    std::map<juce::juce_wchar, juce::GlyphArrangement> glyphs;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MonitorComponent)
};

class MonitorWindow : public juce::DocumentWindow
{
public:
    MonitorWindow (CmdrProcessor&, juce::Typeface::Ptr, std::function<void()> onClose);

    void closeButtonPressed() override;
    // Place la fenêtre à droite de `beside` (la fenêtre du plugin), ou à gauche si pas de place.
    void placeBeside (juce::Component* beside);

private:
    std::function<void()> onClose;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MonitorWindow)
};
} // namespace cmdr
