// Outil de développement (pas livré aux utilisateurs) :
//   cmdr_devtool screenshot sortie.png "/tone" "/tone level -6"
//   cmdr_devtool render sortie.wav "/tone wave square"
//   cmdr_devtool bench - "/tone"   (temps de dessin de l'écran)
// Il charge le vrai plugin, exécute des commandes, puis fait une capture de
// l'interface ou un extrait audio, pour vérifier sans ouvrir Ableton.
#include "../src/plugin/PluginProcessor.h"
#include "../src/ui/MonitorWindow.h"
#include "../src/ui/PluginEditor.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_gui_basics/juce_gui_basics.h>

namespace
{
juce::MidiBuffer notesFor (int block, int blockSize, double sampleRate)
{
    // Un petit motif : une note par temps à 174 BPM, accords sur 4 notes.
    juce::MidiBuffer midi;
    const double beat = 60.0 / 174.0 * sampleRate;
    const int pattern[] = { 45, 48, 52, 57 };
    const juce::int64 start = (juce::int64) block * blockSize;

    for (int i = 0; i < blockSize; ++i)
    {
        const juce::int64 t = start + i;
        const juce::int64 step = (juce::int64) std::floor ((double) t / beat);
        const double stepStart = std::floor ((double) step * beat);
        if (t == (juce::int64) stepStart)
            midi.addEvent (juce::MidiMessage::noteOn (1, pattern[step % 4], 0.9f), i);
        if (t == (juce::int64) (stepStart + beat * 0.5))
            midi.addEvent (juce::MidiMessage::noteOff (1, pattern[step % 4]), i);
    }
    return midi;
}

// Fausse lecture Ableton : tempo fixe, lecture lancée, position qui avance.
struct FakePlayHead : juce::AudioPlayHead
{
    double bpm = 174.0;
    double ppq = 0.0;

    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo info;
        info.setBpm (bpm);
        info.setPpqPosition (ppq);
        info.setIsPlaying (true);
        return info;
    }
};

FakePlayHead playHead;
bool withMidi = true;

void process (cmdr::CmdrProcessor& p, juce::AudioBuffer<float>& out, double sampleRate, int blockSize, double seconds)
{
    p.setPlayHead (&playHead);
    const int blocks = (int) std::ceil (seconds * sampleRate / blockSize);
    out.setSize (2, blocks * blockSize);
    juce::AudioBuffer<float> block (2, blockSize);
    for (int b = 0; b < blocks; ++b)
    {
        auto midi = withMidi ? notesFor (b, blockSize, sampleRate) : juce::MidiBuffer();
        p.processBlock (block, midi);
        playHead.ppq += blockSize * playHead.bpm / 60.0 / sampleRate;
        for (int ch = 0; ch < 2; ++ch)
            out.copyFrom (ch, b * blockSize, block, ch, 0, blockSize);
    }
}
} // namespace

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;

    if (argc < 3)
    {
        std::puts ("usage: cmdr_devtool screenshot|render|monit|bench <fichier> [commandes...]");
        return 1;
    }

    const juce::String mode (argv[1]);
    const juce::File file = juce::File::getCurrentWorkingDirectory().getChildFile (argv[2]);

    cmdr::CmdrProcessor processor;
    constexpr double sampleRate = 48000.0;
    constexpr int blockSize = 256;
    processor.setRateAndBufferSizeDetails (sampleRate, blockSize);
    processor.prepareToPlay (sampleRate, blockSize);

    juce::String typed;
    for (int i = 3; i < argc; ++i)
    {
        const juce::String arg (juce::CharPointer_UTF8 (argv[i]));
        if (arg.startsWith ("bpm:"))
            playHead.bpm = arg.fromFirstOccurrenceOf ("bpm:", false, false).getDoubleValue();
        else if (arg.startsWith ("nomidi"))
            withMidi = false;
        else if (arg.startsWith ("type:"))
            typed = arg.fromFirstOccurrenceOf ("type:", false, false);
        else
            processor.getEngine().execute (arg.toStdString());
    }

    if (mode == "render")
    {
        juce::AudioBuffer<float> audio;
        process (processor, audio, sampleRate, blockSize, 6.0);

        file.deleteFile();
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatWriter> writer (wav.createWriterFor (new juce::FileOutputStream (file), sampleRate, 2, 24, {}, 0));
        writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples());

        float peak = audio.getMagnitude (0, audio.getNumSamples());
        std::printf ("%s : %.1f s, pic %.1f dB\n", file.getFullPathName().toRawUTF8(), audio.getNumSamples() / sampleRate,
                     juce::Decibels::gainToDecibels (peak));
        return 0;
    }

    if (mode == "monit")
    {
        // Fenêtre /monit : 2 s de son pour remplir le spectre et le scope.
        processor.monitorTap.enabled.store (true);
        processor.monitorTap.source.store (processor.getEngine().monit.source);
        auto view = std::make_unique<cmdr::MonitorComponent> (processor);
        juce::AudioBuffer<float> audio;
        for (int i = 0; i < 40; ++i)
        {
            process (processor, audio, sampleRate, blockSize, 0.05);
            view->refreshNow();
        }
        const auto image = view->createComponentSnapshot (view->getLocalBounds(), true, 2.0f);
        file.deleteFile();
        juce::FileOutputStream stream (file);
        juce::PNGImageFormat().writeImageToStream (image, stream);
        std::printf ("%s : %dx%d\n", file.getFullPathName().toRawUTF8(), image.getWidth(), image.getHeight());
        return 0;
    }

    // Capture : on fait tourner un peu de son pour que le vumètre bouge.
    std::unique_ptr<cmdr::CmdrEditor> editor (dynamic_cast<cmdr::CmdrEditor*> (processor.createEditor()));
    juce::AudioBuffer<float> audio;
    for (int i = 0; i < 12; ++i)
    {
        process (processor, audio, sampleRate, blockSize, 0.05);
        editor->refreshNow();
    }
    if (typed.isNotEmpty())
        editor->typeCommand (typed);
    editor->refreshNow();

    if (mode == "bench")
    {
        // Temps pour dessiner tout l'écran, puis seulement les deux lignes du vumètre.
        juce::Image img (juce::Image::ARGB, editor->getWidth(), editor->getHeight(), true);
        auto timePaint = [&] (juce::Rectangle<int> area)
        {
            constexpr int runs = 50;
            const double t0 = juce::Time::getMillisecondCounterHiRes();
            for (int i = 0; i < runs; ++i)
            {
                juce::Graphics g (img);
                g.reduceClipRegion (area);
                editor->paintEntireComponent (g, false);
            }
            return (juce::Time::getMillisecondCounterHiRes() - t0) / runs;
        };
        const double full = timePaint (editor->getLocalBounds());
        const auto meterRows = editor->getLocalBounds().withTrimmedTop (editor->getHeight() * 3 / 4).withHeight (editor->getHeight() / 10);
        const double meterOnly = timePaint (meterRows);
        std::printf ("full screen: %.2f ms, meter rows: %.2f ms\n", full, meterOnly);
        return 0;
    }

    const auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, 2.0f);
    file.deleteFile();
    juce::FileOutputStream stream (file);
    juce::PNGImageFormat().writeImageToStream (image, stream);
    std::printf ("%s : %dx%d\n", file.getFullPathName().toRawUTF8(), image.getWidth(), image.getHeight());
    return 0;
}
