#include "Monitor.h"
#include "Engine.h"
#include "Text.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>

namespace cmdr
{
namespace
{
    constexpr double pi = 3.14159265358979323846;
    constexpr std::int64_t mask = MonitorTap::capacity - 1;
    // Marge de sécurité : on ne lit pas ce que le son est peut-être en train d'écraser.
    constexpr int readMargin = 8192;

    float toDb (double gain)
    {
        return gain > 1.0e-5 ? (float) (20.0 * std::log10 (gain)) : -100.0f;
    }

    // FFT radix-2 en place.
    void fft (std::vector<std::complex<float>>& x)
    {
        const size_t n = x.size();
        for (size_t i = 1, j = 0; i < n; ++i)
        {
            size_t bit = n >> 1;
            for (; (j & bit) != 0; bit >>= 1)
                j ^= bit;
            j ^= bit;
            if (i < j)
                std::swap (x[i], x[j]);
        }
        for (size_t len = 2; len <= n; len <<= 1)
        {
            const double angle = -2.0 * pi / (double) len;
            const std::complex<float> step ((float) std::cos (angle), (float) std::sin (angle));
            for (size_t i = 0; i < n; i += len)
            {
                std::complex<float> w (1.0f, 0.0f);
                for (size_t k = 0; k < len / 2; ++k)
                {
                    const auto u = x[i + k];
                    const auto v = x[i + k + len / 2] * w;
                    x[i + k] = u + v;
                    x[i + k + len / 2] = u - v;
                    w *= step;
                }
            }
        }
    }

    std::string fixed (float v, int width, int decimals, bool sign = false)
    {
        char buf[32];
        std::snprintf (buf, sizeof (buf), sign ? "%+*.*f" : "%*.*f", width, decimals, (double) v);
        return buf;
    }

    std::string dbText (float db)
    {
        return db <= -99.0f ? "  -inf" : fixed (db, 6, 1);
    }
} // namespace

// ---------------------------------------------------------------- MonitorTap

MonitorTap::MonitorTap()
    : left (new std::atomic<float>[capacity]), right (new std::atomic<float>[capacity])
{
    for (int i = 0; i < capacity; ++i)
    {
        left[(size_t) i].store (0.0f, std::memory_order_relaxed);
        right[(size_t) i].store (0.0f, std::memory_order_relaxed);
    }
}

void MonitorTap::push (const float* l, const float* r, int numSamples, double sampleRate,
                       bool playing, double ppq, double samplesPerBeat)
{
    const std::int64_t start = written.load (std::memory_order_relaxed);
    for (int i = 0; i < numSamples; ++i)
    {
        const auto index = (size_t) ((start + i) & mask);
        left[index].store (l[i], std::memory_order_relaxed);
        right[index].store (r[i], std::memory_order_relaxed);
    }

    rate.store (sampleRate);
    beatLength.store (playing ? samplesPerBeat : 0.0);

    if (playing && samplesPerBeat > 1.0)
    {
        // Les temps qui tombent dans ce bloc (une noire = 1 ppq ; mesure 4/4).
        for (auto k = (long long) std::ceil (ppq - 1.0e-9); (double) k < ppq + numSamples / samplesPerBeat; ++k)
        {
            const auto position = start + (std::int64_t) std::llround (((double) k - ppq) * samplesPerBeat);
            beatStart.store (position);
            if (((k % 4) + 4) % 4 == 0)
                barStart.store (position);
        }
    }
    else
    {
        beatStart.store (-1);
        barStart.store (-1);
    }

    written.store (start + numSamples, std::memory_order_release);
}

bool MonitorTap::read (std::int64_t endPosition, int count, float* l, float* r) const
{
    const std::int64_t now = writePosition();
    if (count <= 0 || endPosition > now || endPosition - count < 0 || now - (endPosition - count) > capacity - readMargin)
        return false;

    const std::int64_t from = endPosition - count;
    for (int i = 0; i < count; ++i)
    {
        const auto index = (size_t) ((from + i) & mask);
        l[i] = left[index].load (std::memory_order_relaxed);
        r[i] = right[index].load (std::memory_order_relaxed);
    }
    return true;
}

// ----------------------------------------------------------- MonitorAnalyzer

MonitorAnalyzer::MonitorAnalyzer()
{
    spectrumDb.fill (-100.0f);
    peakDb.fill (-100.0f);
    fftL.resize (fftSize);
    fftR.resize (fftSize);
    scopeMin.assign ((size_t) scopeColumns, 0.0f);
    scopeMax.assign ((size_t) scopeColumns, 0.0f);
}

float MonitorAnalyzer::columnFrequency (int column)
{
    return 20.0f * std::pow (1000.0f, ((float) column + 0.5f) / (float) spectrumColumns);
}

std::vector<float> MonitorAnalyzer::magnitudesDb (const float* mono)
{
    std::vector<std::complex<float>> x ((size_t) fftSize);
    for (int i = 0; i < fftSize; ++i)
    {
        const float w = 0.5f - 0.5f * (float) std::cos (2.0 * pi * i / (fftSize - 1));
        x[(size_t) i] = { mono[i] * w, 0.0f };
    }
    fft (x);

    // Une sinusoïde pleine échelle donne 0 dB (fenêtre de Hann : gain 1/2).
    std::vector<float> db ((size_t) fftSize / 2);
    for (size_t k = 0; k < db.size(); ++k)
        db[k] = toDb (std::abs (x[k]) * 4.0 / fftSize);
    return db;
}

void MonitorAnalyzer::update (const MonitorTap& tap, double nowMs, ScopeLength length)
{
    const double dt = lastUpdateMs > 0.0 ? std::clamp ((nowMs - lastUpdateMs) / 1000.0, 0.0, 0.5) : 0.0;
    lastUpdateMs = nowMs;

    const std::int64_t end = tap.writePosition();
    const double sr = tap.sampleRate();

    // --- Spectre
    std::vector<float> mono ((size_t) fftSize, 0.0f);
    if (tap.read (end, fftSize, fftL.data(), fftR.data()))
        for (int i = 0; i < fftSize; ++i)
            mono[(size_t) i] = 0.5f * (fftL[(size_t) i] + fftR[(size_t) i]);
    const auto bins = magnitudesDb (mono.data());
    const double binHz = sr / fftSize;

    for (int c = 0; c < spectrumColumns; ++c)
    {
        const double lo = 20.0 * std::pow (1000.0, (double) c / spectrumColumns);
        const double hi = 20.0 * std::pow (1000.0, (double) (c + 1) / spectrumColumns);
        const int k0 = std::max (1, (int) std::ceil (lo / binHz));
        const int k1 = std::min ((int) bins.size() - 1, (int) std::floor (hi / binHz));

        float raw = -100.0f;
        if (k1 >= k0)
        {
            for (int k = k0; k <= k1; ++k)
                raw = std::max (raw, bins[(size_t) k]);
        }
        else
        {
            // Colonne plus étroite qu'une case FFT : interpolation entre les deux voisines.
            const double pos = std::sqrt (lo * hi) / binHz;
            const int k = std::clamp ((int) pos, 1, (int) bins.size() - 2);
            const double t = std::clamp (pos - k, 0.0, 1.0);
            raw = (float) (bins[(size_t) k] * (1.0 - t) + bins[(size_t) k + 1] * t);
        }
        // Pente +3 dB/octave autour de 1 kHz : un mix équilibré paraît à peu près plat.
        raw += 3.0f * std::log2 (columnFrequency (c) / 1000.0f);

        auto& shown = spectrumDb[(size_t) c];
        shown = raw >= shown ? raw : std::max (raw, shown - (float) (40.0 * dt));

        auto& peak = peakDb[(size_t) c];
        if (raw >= peak)
        {
            peak = raw;
            peakTime[(size_t) c] = nowMs;
        }
        else if (nowMs - peakTime[(size_t) c] > 1500.0)
        {
            peak = std::max (raw, peak - (float) (20.0 * dt));
        }
    }

    // --- Mesures sur 300 ms
    const int window = std::min ((int) (0.3 * sr), MonitorTap::capacity / 4);
    scopeL.resize ((size_t) window);
    scopeR.resize ((size_t) window);
    if (tap.read (end, window, scopeL.data(), scopeR.data()))
    {
        double peak[2] { 0.0, 0.0 }, sum[2] { 0.0, 0.0 }, lr = 0.0, mid = 0.0, side = 0.0;
        for (int i = 0; i < window; ++i)
        {
            const double l = scopeL[(size_t) i], r = scopeR[(size_t) i];
            peak[0] = std::max (peak[0], std::abs (l));
            peak[1] = std::max (peak[1], std::abs (r));
            sum[0] += l * l;
            sum[1] += r * r;
            lr += l * r;
            mid += 0.25 * (l + r) * (l + r);
            side += 0.25 * (l - r) * (l - r);
        }
        hasSignal = sum[0] + sum[1] > 1.0e-9 * window;
        for (int ch = 0; ch < 2; ++ch)
        {
            rmsDb[ch] = toDb (std::sqrt (sum[ch] / window));
            const float p = toDb (peak[ch]);
            if (p >= peakHoldDb[ch])
            {
                peakHoldDb[ch] = p;
                peakHoldTime[ch] = nowMs;
            }
            else if (nowMs - peakHoldTime[ch] > 1500.0)
            {
                peakHoldDb[ch] = std::max (p, peakHoldDb[ch] - (float) (20.0 * dt));
            }
        }
        correlation = hasSignal && sum[0] > 0.0 && sum[1] > 0.0 ? (float) std::clamp (lr / std::sqrt (sum[0] * sum[1]), -1.0, 1.0) : 1.0f;
        widthPercent = mid > 1.0e-12 ? (float) std::min (999.0, 100.0 * std::sqrt (side / mid)) : (side > 1.0e-12 ? 999.0f : 0.0f);
    }

    // --- Scope : la dernière période complète (temps ou mesure), sinon le son libre.
    const double beat = tap.samplesPerBeat();
    std::int64_t anchor = -1;
    double span = beat > 1.0 ? beat : 0.25 * sr;
    if (length == ScopeLength::bar)
        span *= 4.0;
    if (beat > 1.0 && length != ScopeLength::free)
        anchor = length == ScopeLength::bar ? tap.lastBar() : tap.lastBeat();

    const int count = std::clamp ((int) span, scopeColumns, MonitorTap::capacity - readMargin - 1);
    const std::int64_t scopeEnd = anchor >= count ? anchor : end;
    scopeSynced = anchor >= count;
    scopeL.resize ((size_t) count);
    scopeR.resize ((size_t) count);
    scopeMin.assign ((size_t) scopeColumns, 0.0f);
    scopeMax.assign ((size_t) scopeColumns, 0.0f);
    if (tap.read (scopeEnd, count, scopeL.data(), scopeR.data()))
    {
        for (int c = 0; c < scopeColumns; ++c)
        {
            const int a = (int) ((long long) c * count / scopeColumns);
            const int b = std::max (a + 1, (int) ((long long) (c + 1) * count / scopeColumns));
            float lo = 1.0e9f, hi = -1.0e9f;
            for (int i = a; i < b; ++i)
            {
                const float v = 0.5f * (scopeL[(size_t) i] + scopeR[(size_t) i]);
                lo = std::min (lo, v);
                hi = std::max (hi, v);
            }
            scopeMin[(size_t) c] = lo;
            scopeMax[(size_t) c] = hi;
        }
    }
}

// ------------------------------------------------------------------- Dessin

const char* monitorSourceName (int source)
{
    switch (source)
    {
        case 1: return "kick";
        case 2: return "bass";
        case 3: return "perc";
        case 4: return "arp";
        default: return "out";
    }
}

namespace
{
    constexpr int width = Screen::innerWidth;
    constexpr int plotColumns = MonitorAnalyzer::spectrumColumns;
    const char* const eighths[] = { " ", "▁", "▂", "▃", "▄", "▅", "▆", "▇", "█" };

    std::string framed (const std::string& content)
    {
        return "║" + text::padRight (content, width) + "║";
    }

    std::string label (const std::string& s)
    {
        return text::padRight (std::string (std::max (0, 4 - (int) s.size()), ' ') + s, 5) + "│";
    }

    void spectrumRows (const MonitorAnalyzer& a, int rows, std::vector<std::string>& out)
    {
        const float dbPerRow = -MonitorAnalyzer::floorDb / (float) rows;
        std::vector<std::string> labels ((size_t) rows);
        for (int db = 0; db > (int) MonitorAnalyzer::floorDb; db -= 12)
        {
            const int row = (int) std::lround ((float) -db / dbPerRow);
            if (row < rows)
                labels[(size_t) row] = std::to_string (db);
        }

        for (int r = 0; r < rows; ++r)
        {
            const float top = -(float) r * dbPerRow;
            const float bottom = top - dbPerRow;
            std::string line = " " + label (labels[(size_t) r]);
            for (int c = 0; c < plotColumns; ++c)
            {
                const float v = a.spectrumDb[(size_t) c];
                const float p = a.peakDb[(size_t) c];
                const int level = (int) std::lround (std::clamp ((v - bottom) / dbPerRow, 0.0f, 1.0f) * 8.0f);
                if (level > 0)
                    line += eighths[level];
                else if (p > bottom && p <= top + 0.01f && p > MonitorAnalyzer::floorDb)
                    line += "▔";
                else if (! labels[(size_t) r].empty() && c % 4 == 0)
                    line += "·";
                else
                    line += " ";
            }
            out.push_back (framed (line));
        }

        // Axe des fréquences.
        std::string axis (plotColumns, ' ');
        const std::pair<float, const char*> marks[] = { { 30.0f, "30" }, { 50.0f, "50" }, { 100.0f, "100" }, { 200.0f, "200" },
                                                        { 500.0f, "500" }, { 1000.0f, "1k" }, { 2000.0f, "2k" },
                                                        { 5000.0f, "5k" }, { 10000.0f, "10k" } };
        int freeFrom = 0;
        for (const auto& [f, name] : marks)
        {
            const int col = (int) std::lround (std::log (f / 20.0f) / std::log (1000.0f) * plotColumns);
            const int len = (int) std::string (name).size();
            const int start = std::clamp (col - len / 2, 0, plotColumns - len);
            if (start < freeFrom)
                continue;
            axis.replace ((size_t) start, (size_t) len, name);
            freeFrom = start + len + 1;
        }
        out.push_back (framed ("   Hz └" + axis));
    }

    void scopeRows (const MonitorAnalyzer& a, int rows, std::vector<std::string>& out)
    {
        const int subRows = rows * 2;
        for (int r = 0; r < rows; ++r)
        {
            std::string name;
            if (r == 0)
                name = "+1";
            else if (r == rows / 2)
                name = "0";
            else if (r == rows - 1)
                name = "-1";
            std::string line = " " + label (name);

            for (int c = 0; c < a.scopeColumns && c < plotColumns; ++c)
            {
                // Rangées de demi-cases : 0 en haut (+1), subRows en bas (-1).
                const float hi = std::clamp (a.scopeMax[(size_t) c], -1.0f, 1.0f);
                const float lo = std::clamp (a.scopeMin[(size_t) c], -1.0f, 1.0f);
                int first = (int) std::floor ((1.0f - hi) * 0.5f * (float) subRows);
                int last = (int) std::floor ((1.0f - lo) * 0.5f * (float) subRows);
                first = std::clamp (first, 0, subRows - 1);
                last = std::clamp (last, first, subRows - 1);

                const bool upper = 2 * r >= first && 2 * r <= last;
                const bool lower = 2 * r + 1 >= first && 2 * r + 1 <= last;
                if (upper && lower)
                    line += "█";
                else if (upper)
                    line += "▀";
                else if (lower)
                    line += "▄";
                else if (r == rows / 2 && c % 4 == 0)
                    line += "·";
                else
                    line += " ";
            }
            out.push_back (framed (line));
        }
    }
} // namespace

std::vector<std::string> renderMonitor (const MonitorAnalyzer& a, const MonitorView& view)
{
    constexpr int body = 24;
    std::vector<std::string> lines;
    const std::string bar = text::repeat ("═", width);
    const std::string rule = "╟" + text::repeat ("─", width) + "╢";

    // En-tête.
    const char* lengthName = view.length == MonitorAnalyzer::ScopeLength::bar ? "1 bar"
                           : view.length == MonitorAnalyzer::ScopeLength::beat ? "1 beat" : "free";
    std::string left = " MONIT · source " + std::string (monitorSourceName (view.source));
    if (view.mode != MonitorView::Mode::spectrum)
        left += " · scope " + std::string (lengthName) + (a.scopeSynced || view.length == MonitorAnalyzer::ScopeLength::free ? "" : " (waiting for play)");
    std::string right = view.frozen ? "❚❚ FROZEN " : (view.bpm > 0.0 ? fixed ((float) view.bpm, 0, 0) + " BPM " : "");
    lines.push_back ("╔" + bar + "╗");
    lines.push_back ("║" + text::padRight (left, width - text::displayLength (right)) + right + "║");
    lines.push_back ("╠" + bar + "╣");

    switch (view.mode)
    {
        case MonitorView::Mode::all:
            spectrumRows (a, 12, lines);
            lines.push_back (rule);
            scopeRows (a, body - 14, lines);
            break;
        case MonitorView::Mode::spectrum:
            spectrumRows (a, body - 1, lines);
            break;
        case MonitorView::Mode::scope:
            scopeRows (a, body, lines);
            break;
    }

    // Mesures.
    lines.push_back (rule);
    const float crest = std::max (a.peakHoldDb[0], a.peakHoldDb[1]) - std::max (a.rmsDb[0], a.rmsDb[1]);
    lines.push_back (framed (" PEAK  L" + dbText (a.peakHoldDb[0]) + "  R" + dbText (a.peakHoldDb[1]) + " dB"
                             + "   RMS  L" + dbText (a.rmsDb[0]) + "  R" + dbText (a.rmsDb[1]) + " dB"
                             + (a.hasSignal ? "   CREST" + fixed (crest, 5, 1) + " dB" : "")));

    constexpr int corrCells = 31;
    std::string corr;
    const int marker = (int) std::lround ((a.correlation + 1.0f) * 0.5f * (float) (corrCells - 1));
    for (int i = 0; i < corrCells; ++i)
        corr += i == marker ? "●" : (i == corrCells / 2 ? "┼" : "─");
    lines.push_back (framed (" CORR  -1 ├" + corr + "┤ +1 " + fixed (a.correlation, 5, 2, true)
                             + "   WIDTH" + fixed (a.widthPercent, 5, 0) + " %"));
    lines.push_back ("╚" + bar + "╝");
    return lines;
}
} // namespace cmdr
