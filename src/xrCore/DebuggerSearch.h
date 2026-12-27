#pragma once

namespace DebuggerSearch
{
    // Match ASCII and Russian letters in UTF-8 without allocating a lowercase copy.
    inline unsigned Next(const char*& text)
    {
        const unsigned first = static_cast<unsigned char>(*text++);
        if (first >= 'A' && first <= 'Z')
            return first + ('a' - 'A');
        if (first == 0xd0 || first == 0xd1)
        {
            const unsigned second = static_cast<unsigned char>(*text);
            if ((second & 0xc0) == 0x80)
            {
                ++text;
                const unsigned code = ((first & 31) << 6) | (second & 63);
                if (code == 0x401)
                    return 0x451;
                return code >= 0x410 && code <= 0x42f ? code + 32 : code;
            }
        }
        return first;
    }

    inline bool Contains(const char* text, const char* filter)
    {
        if (!filter || !*filter)
            return true;
        while (text && *text)
        {
            const char* candidate = text;
            const char* query = filter;
            while (*candidate && *query)
            {
                if (Next(candidate) != Next(query))
                    break;
                if (!*query)
                    return true;
            }
            Next(text);
        }
        return false;
    }
}
