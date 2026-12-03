#include "Text.h"

#include <algorithm>
#include <cctype>

namespace cmdr::text
{
std::string trim (const std::string& s)
{
    const auto first = s.find_first_not_of (" \t\r\n");
    if (first == std::string::npos)
        return {};
    const auto last = s.find_last_not_of (" \t\r\n");
    return s.substr (first, last - first + 1);
}

std::string lower (const std::string& s)
{
    std::string out (s);
    std::transform (out.begin(), out.end(), out.begin(), [] (unsigned char c) { return (char) std::tolower (c); });
    return out;
}

bool startsWith (const std::string& s, const std::string& prefix)
{
    return s.size() >= prefix.size() && s.compare (0, prefix.size(), prefix) == 0;
}

std::vector<std::string> tokenize (const std::string& line)
{
    std::vector<std::string> tokens;
    std::string current;
    bool inQuotes = false;
    bool hasToken = false;

    for (char c : line)
    {
        if (c == '"')
        {
            inQuotes = ! inQuotes;
            hasToken = true;
            continue;
        }

        if (! inQuotes && (c == ' ' || c == '\t'))
        {
            if (hasToken)
                tokens.push_back (current);
            current.clear();
            hasToken = false;
            continue;
        }

        current += c;
        hasToken = true;
    }

    if (hasToken)
        tokens.push_back (current);

    return tokens;
}

std::vector<std::string> splitCommands (const std::string& line)
{
    std::vector<std::string> parts;
    std::string current;
    bool inQuotes = false;

    for (char c : line)
    {
        if (c == '"')
            inQuotes = ! inQuotes;

        if (c == ';' && ! inQuotes)
        {
            parts.push_back (trim (current));
            current.clear();
            continue;
        }

        current += c;
    }

    parts.push_back (trim (current));
    parts.erase (std::remove_if (parts.begin(), parts.end(), [] (const std::string& p) { return p.empty(); }), parts.end());
    return parts;
}

int editDistance (const std::string& a, const std::string& b)
{
    std::vector<int> prev (b.size() + 1), cur (b.size() + 1);

    for (size_t j = 0; j <= b.size(); ++j)
        prev[j] = (int) j;

    for (size_t i = 1; i <= a.size(); ++i)
    {
        cur[0] = (int) i;
        for (size_t j = 1; j <= b.size(); ++j)
        {
            const int cost = a[i - 1] == b[j - 1] ? 0 : 1;
            cur[j] = std::min ({ prev[j] + 1, cur[j - 1] + 1, prev[j - 1] + cost });
        }
        std::swap (prev, cur);
    }

    return prev[b.size()];
}

int displayLength (const std::string& utf8)
{
    int count = 0;
    for (unsigned char c : utf8)
        if ((c & 0xC0) != 0x80)
            ++count;
    return count;
}

std::string padRight (const std::string& utf8, int width)
{
    const int len = displayLength (utf8);
    return len >= width ? utf8 : utf8 + std::string ((size_t) (width - len), ' ');
}

std::string centre (const std::string& utf8, int width)
{
    const int len = displayLength (utf8);
    if (len >= width)
        return utf8;
    const int left = (width - len) / 2;
    return std::string ((size_t) left, ' ') + utf8 + std::string ((size_t) (width - len - left), ' ');
}

std::string repeat (const std::string& utf8, int count)
{
    std::string out;
    for (int i = 0; i < count; ++i)
        out += utf8;
    return out;
}

std::vector<std::string> splitLines (const std::string& s)
{
    std::vector<std::string> lines;
    std::string current;
    for (char c : s)
    {
        if (c == '\r')
            continue;
        if (c == '\n')
        {
            lines.push_back (current);
            current.clear();
            continue;
        }
        current += c;
    }
    if (! current.empty())
        lines.push_back (current);
    return lines;
}
} // namespace cmdr::text
