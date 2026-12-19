#include "ArpNotes.h"

#include <algorithm>

namespace cmdr::arp
{
int chordIntervals (int chordIndex, int* out)
{
    static const int chords[6][4] = { { 0, 3, 7 }, { 0, 3, 7, 10 }, { 0, 7 }, { 0, 5, 7 }, { 0, 3, 6 }, { 0, 1, 3, 7 } };
    static const int sizes[6] = { 3, 4, 2, 3, 3, 4 };
    if (chordIndex < 0 || chordIndex >= 6)
    {
        out[0] = 0;
        return 1;
    }
    std::copy (chords[chordIndex], chords[chordIndex] + sizes[chordIndex], out);
    return sizes[chordIndex];
}

int sequence (const int* intervals, int count, int octaves, Direction dir, int* out)
{
    count = std::clamp (count, 0, 16);
    octaves = std::clamp (octaves, 1, 3);
    if (count == 0)
    {
        out[0] = 0;
        return 1;
    }

    int n = 0;
    for (int o = 0; o < octaves; ++o)
        for (int i = 0; i < count; ++i)
            out[n++] = intervals[i] + 12 * o;
    if (dir != Direction::random)
        std::stable_sort (out, out + n);

    if (dir == Direction::down)
        std::reverse (out, out + n);
    else if (dir == Direction::updown)
    {
        const int top = n;
        for (int i = top - 2; i >= 1; --i)
            out[n++] = out[i];
    }
    return n;
}

int noteAt (const int* seq, int length, long long index, Direction dir)
{
    if (length <= 0)
        return 0;
    const auto n = (long long) length;
    if (dir != Direction::random)
        return seq[((index % n) + n) % n];

    // Hachage entier : même suite à chaque passage, sans état.
    auto x = (std::uint64_t) index * 0x9E3779B97F4A7C15ull;
    x ^= x >> 31;
    x *= 0xBF58476D1CE4E5B9ull;
    x ^= x >> 27;
    return seq[x % (std::uint64_t) n];
}

long long playedBefore (long long step, const bool* played, int length)
{
    if (length <= 0)
        return 0;
    const auto len = (long long) length;
    long long perCycle = 0;
    for (int i = 0; i < length; ++i)
        perCycle += played[i] ? 1 : 0;
    const long long cycle = step >= 0 ? step / len : -((-step + len - 1) / len);
    const long long pos = step - cycle * len;
    long long count = cycle * perCycle;
    for (long long i = 0; i < pos; ++i)
        count += played[i] ? 1 : 0;
    return count;
}

int stepsPerBeat (int rateIndex)
{
    static constexpr int table[] = { 2, 4, 6, 8 };
    return table[std::clamp (rateIndex, 0, 3)];
}
} // namespace cmdr::arp
