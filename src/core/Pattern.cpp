#include "Pattern.h"

#include <vector>

namespace cmdr
{
int StepPattern::parse (const std::string& text)
{
    std::vector<Cell> read;
    for (char ch : text)
    {
        if (ch == ' ' || ch == '|')
            continue;
        if (ch == 'x' || ch == '1' || ch == 'o')
            read.push_back (on);
        else if (ch == 'X' || ch == '2' || ch == 'O')
            read.push_back (accent);
        else if (ch == '.' || ch == '-' || ch == '_' || ch == '0')
            read.push_back (off);
        else
            return 0;
    }
    if (read.empty() || (int) read.size() > maxSteps)
        return 0;

    for (int i = 0; i < maxSteps; ++i)
        set (i, read[(size_t) i % read.size()]);
    return (int) read.size();
}

std::string StepPattern::toString (int steps) const
{
    std::string s;
    for (int i = 0; i < steps && i < maxSteps; ++i)
    {
        const auto c = get (i);
        s += c == accent ? 'X' : (c == on ? 'x' : '.');
    }
    return s;
}

void StepPattern::fourOnTheFloor()
{
    for (int i = 0; i < maxSteps; ++i)
        set (i, i % 16 == 0 ? accent : (i % 4 == 0 ? on : off));
}

void StepPattern::randomise (std::uint32_t seed)
{
    // Aléatoire « tekno » : les temps restent presque toujours là,
    // quelques doubles et contretemps pour le groove.
    std::uint32_t r = seed ? seed : 0x9e3779b9u;
    auto next = [&r]
    {
        r ^= r << 13;
        r ^= r >> 17;
        r ^= r << 5;
        return r % 100u;
    };
    for (int i = 0; i < maxSteps; ++i)
    {
        const auto roll = next();
        Cell c = off;
        if (i % 4 == 0)
            c = roll < 92 ? (i % 16 == 0 ? accent : on) : off;
        else if (i % 4 == 3)
            c = roll < 22 ? on : off;
        else if (i % 2 == 0)
            c = roll < 10 ? on : off;
        else
            c = roll < 6 ? on : off;
        set (i, c);
    }
}
} // namespace cmdr
