#pragma once
// 0.31.0 (the owner): in a question window, a button's first letter presses it - "Save", "Don't Save", "Cancel" ->
// S, D, C. A letter two buttons start with presses neither (no guessing); labels not starting with a letter get none.
// (0.45.0: plain C++; letters are ASCII - a label starting with another character gets none.)
#include <cctype>
#include <string>
#include <vector>

namespace wuv
{
// for each label, its letter (lower case), or 0
inline std::vector<int> letterKeys (const std::vector<std::string>& labels)
{
    auto first = [] (const std::string& l) -> int
    {
        for (const char c : l)
            if (c != ' ') return (unsigned char) c < 0x80 ? std::tolower ((unsigned char) c) : 0x100;
        return 0;
    };
    std::vector<int> keys;
    for (const auto& l : labels)
    {
        const int c = first (l);
        int same = 0;
        for (const auto& other : labels) same += first (other) == c ? 1 : 0;
        keys.push_back (c < 0x80 && std::isalpha (c) && same == 1 ? c : 0);
    }
    return keys;
}
} // namespace wuv
