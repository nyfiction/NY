#include "Text.h"
#include <fstream>
#include <random>

namespace jung::text
{
namespace
{
    bool isDigit (unsigned char c) { return c >= '0' && c <= '9'; }
    bool isLetterOrDigit (unsigned char c) { return std::isalnum (c) != 0 || c >= 0x80; }   // (UTF-8 bytes count as letters)
}

int compareNatural (std::string_view a, std::string_view b)
{
    size_t i = 0, j = 0;
    for (bool start = true;; start = false)
    {
        // Spaces at the start don't count. Further in, where one name has a space and the other doesn't: a name that
        // has ended comes first, else the one with the space.
        const bool spaceA = i < a.size() && isSpace ((unsigned char) a[i]);
        const bool spaceB = j < b.size() && isSpace ((unsigned char) b[j]);
        if (! start && spaceA != spaceB)
        {
            if (i >= a.size()) return -1;
            if (j >= b.size()) return 1;
            return spaceA ? -1 : 1;
        }
        while (i < a.size() && isSpace ((unsigned char) a[i])) ++i;
        while (j < b.size() && isSpace ((unsigned char) b[j])) ++j;

        const unsigned char x = i < a.size() ? (unsigned char) a[i] : 0, y = j < b.size() ? (unsigned char) b[j] : 0;
        if (isDigit (x) && isDigit (y))
        {
            if (x == '0' || y == '0')
            {
                // a number with a leading zero: digit by digit from the left ("02" before "1", "02" before "2")
                while (i < a.size() && j < b.size() && isDigit ((unsigned char) a[i]) && isDigit ((unsigned char) b[j]))
                {
                    if (a[i] != b[j])
                        return a[i] < b[j] ? -1 : 1;
                    ++i;
                    ++j;
                }
                const bool moreA = i < a.size() && isDigit ((unsigned char) a[i]), moreB = j < b.size() && isDigit ((unsigned char) b[j]);
                if (moreA != moreB)
                    return moreA ? 1 : -1;
                continue;
            }
            // two whole numbers: the longer is larger, else the first digit that differs
            size_t ie = i, je = j;
            while (ie < a.size() && isDigit ((unsigned char) a[ie])) ++ie;
            while (je < b.size() && isDigit ((unsigned char) b[je])) ++je;
            if (ie - i != je - j)
                return ie - i < je - j ? -1 : 1;
            for (size_t k = 0; k < ie - i; ++k)
                if (a[i + k] != b[j + k])
                    return a[i + k] < b[j + k] ? -1 : 1;
            i = ie;
            j = je;
            continue;
        }
        const int cx = std::toupper (x), cy = std::toupper (y);
        if (cx == cy)
        {
            if (cx == 0)
                return 0;
            ++i;
            ++j;
            continue;
        }
        const bool alnumX = isLetterOrDigit (x), alnumY = isLetterOrDigit (y);
        if (alnumY && ! alnumX) return -1;
        if (alnumX && ! alnumY) return 1;
        return cx < cy ? -1 : 1;
    }
}

std::string legalFileName (std::string_view name)
{
    auto s = trim (without (name, "\"#@,;:<>*^|?\\/"));
    while (! s.empty() && (s.front() == '.' || isSpace ((unsigned char) s.front()))) s.erase (0, 1);
    while (! s.empty() && (s.back() == '.' || isSpace ((unsigned char) s.back()))) s.pop_back();
    constexpr size_t maxLength = 128;
    if (s.size() > maxLength)
    {
        const auto dot = s.rfind ('.');
        const auto ext = dot != std::string::npos && s.size() - dot < 16 ? s.substr (dot) : std::string();
        s = s.substr (0, maxLength - ext.size()) + ext;
    }
    return s;
}

std::string noteName (int midi, int octaveOfMiddleC)
{
    static const char* const names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    if (midi < 0 || midi > 127)
        return {};
    return std::string (names[midi % 12]) + std::to_string (midi / 12 + octaveOfMiddleC - 5);
}
} // namespace jung::text

namespace jung::platform
{
bool readText (const std::filesystem::path& file, std::string& out)
{
    std::ifstream in (file, std::ios::binary);
    if (! in)
        return false;
    out.assign (std::istreambuf_iterator<char> (in), std::istreambuf_iterator<char>());
    return true;
}

bool readBytes (const std::filesystem::path& file, std::vector<std::uint8_t>& out)
{
    std::ifstream in (file, std::ios::binary);
    if (! in)
        return false;
    out.assign (std::istreambuf_iterator<char> (in), std::istreambuf_iterator<char>());
    return true;
}

bool writeBytes (const std::filesystem::path& file, const void* data, size_t size)
{
    std::error_code ec;
    const auto temp = file.parent_path() / ("." + file.filename().string() + ".tmp");
    {
        std::ofstream out (temp, std::ios::binary | std::ios::trunc);
        if (! out)
            return false;
        out.write ((const char*) data, (std::streamsize) size);
        out.flush();
        if (! out)
        {
            std::filesystem::remove (temp, ec);
            return false;
        }
    }
    std::filesystem::rename (temp, file, ec);
    if (ec)
        std::filesystem::remove (temp, ec);
    return ! ec;
}

bool writeText (const std::filesystem::path& file, std::string_view text) { return writeBytes (file, text.data(), text.size()); }

bool matchesPattern (std::string_view name, std::string_view pattern)
{
    // '*' any run, '?' one character, letters without case
    size_t n = 0, p = 0, starP = std::string_view::npos, starN = 0;
    while (n < name.size())
    {
        if (p < pattern.size() && (pattern[p] == '?' || std::tolower ((unsigned char) pattern[p]) == std::tolower ((unsigned char) name[n])))
        {
            ++n;
            ++p;
        }
        else if (p < pattern.size() && pattern[p] == '*')
        {
            starP = p++;
            starN = n;
        }
        else if (starP != std::string_view::npos)
        {
            p = starP + 1;
            n = ++starN;
        }
        else
            return false;
    }
    while (p < pattern.size() && pattern[p] == '*') ++p;
    return p == pattern.size();
}

std::vector<std::filesystem::path> filesIn (const std::filesystem::path& folder, const std::vector<std::string>& patterns, bool recursive)
{
    std::vector<std::filesystem::path> out;
    std::error_code ec;
    if (! std::filesystem::is_directory (folder, ec))
        return out;
    auto take = [&] (const std::filesystem::directory_entry& e)
    {
        std::error_code ec2;
        if (! e.is_regular_file (ec2))
            return;
        const auto name = e.path().filename().string();
        for (const auto& pat : patterns)
            if (matchesPattern (name, pat))
            {
                out.push_back (e.path());
                return;
            }
    };
    if (recursive)
    {
        for (auto it = std::filesystem::recursive_directory_iterator (folder, std::filesystem::directory_options::skip_permission_denied, ec);
             ! ec && it != std::filesystem::recursive_directory_iterator(); it.increment (ec))
        {
            if (it->is_directory() && it->path().filename().string().starts_with ("."))
            {
                it.disable_recursion_pending();   // hidden folders (".import-..." while an import runs)
                continue;
            }
            take (*it);
        }
    }
    else
        for (const auto& e : std::filesystem::directory_iterator (folder, ec))
            take (e);
    std::sort (out.begin(), out.end());
    return out;
}

std::uint64_t randomBits()
{
    std::random_device rd;
    return ((std::uint64_t) rd() << 32) ^ (std::uint64_t) rd();
}
} // namespace jung::platform
