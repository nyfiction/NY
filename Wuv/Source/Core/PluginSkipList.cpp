#include "PluginSkipList.h"
#include "Text.h"
#include "BinaryData.h"
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <memory>
#include <sstream>

namespace wuv
{
namespace fs = std::filesystem;

namespace
{
std::string readText (const fs::path& f)
{
    std::ifstream in (f, std::ios::binary);
    return in ? std::string ((std::istreambuf_iterator<char> (in)), std::istreambuf_iterator<char>()) : std::string();
}
// The columns of a rule line, empty ones kept (their position matters)
std::vector<std::string> columns (const std::string& line)
{
    std::vector<std::string> out (1);
    for (const char c : line)
        if (c == '|') out.emplace_back(); else out.back() += c;
    for (auto& p : out) p = text::trim (p);
    return out;
}
bool startsWithIgnoringCase (const std::string& s, const std::string& start)
{
    return text::startsWith (text::lower (s), text::lower (start));
}
} // namespace

void SkipList::addRules (const std::string& textOfRules, const std::string& source, std::vector<std::string>* problems)
{
    int lineNumber = 0;
    std::istringstream lines (textOfRules);
    for (std::string raw; std::getline (lines, raw);)
    {
        ++lineNumber;
        const auto line = text::trim (raw);
        if (line.empty() || line[0] == '#') continue;
        const auto parts = columns (line);
        const auto match = parts.empty() ? std::string() : text::lower (parts[0]);
        const bool known = match == "maker-code" || match == "maker" || match == "bundle" || match == "plugin";
        if (parts.size() < 2 || ! known || parts[1].empty())
        {
            if (problems != nullptr) problems->push_back (source + " line " + std::to_string (lineNumber) + ": " + line);
            continue;
        }
        list.push_back ({ match, parts[1], parts.size() > 2 ? parts[2] : std::string(), source, lineNumber });
    }
}

const SkipRule* SkipList::find (const PluginInfo& p) const
{
    for (const auto& r : list)
    {
        if (r.match == "maker-code" && p.makerCode == r.value) return &r;
        if (r.match == "maker" && startsWithIgnoringCase (p.maker, r.value)) return &r;
        if (r.match == "bundle" && ! p.bundleId.empty() && startsWithIgnoringCase (p.bundleId, r.value)) return &r;
        if (r.match == "plugin" && text::lower (p.identifier) == text::lower (r.value)) return &r;
    }
    return nullptr;
}

std::string builtInSkipListText()
{
    return std::string (BinaryData::AudioUnitSkipList_txt, (std::size_t) BinaryData::AudioUnitSkipList_txtSize);
}

namespace
{
fs::path& userFileOverride()
{
    static fs::path f;
    return f;
}
std::unique_ptr<SkipList>& current()
{
    static std::unique_ptr<SkipList> s;
    return s;
}
} // namespace

fs::path userSkipListFile()
{
    if (! userFileOverride().empty()) return userFileOverride();
    const char* home = std::getenv ("HOME");
    return fs::path (home != nullptr ? home : "") / "Library/Application Support/NY/Wuv/AudioUnitSkipList.txt";
}

void setUserSkipListFile (const fs::path& f)
{
    userFileOverride() = f;
    current().reset();
}

const SkipList& pluginSkipList()
{
    if (current() == nullptr)
    {
        auto s = std::make_unique<SkipList>();
        s->addRules (builtInSkipListText(), "built in");
        const auto user = userSkipListFile();
        std::error_code ec;
        if (fs::is_regular_file (user, ec)) s->addRules (readText (user), user.string());
        current() = std::move (s);
    }
    return *current();
}

void reloadPluginSkipList() { current().reset(); }

void addUserSkipRule (const std::string& match, const std::string& value, const std::string& reason)
{
    const auto f = userSkipListFile();
    std::error_code ec;
    fs::create_directories (f.parent_path(), ec);
    std::string content = fs::is_regular_file (f, ec) ? readText (f) : std::string (
        "# Your additions to Wuv's Audio Unit skip table (same format as the built-in one):\n"
        "#   what to match | the value | why\n"
        "# maker-code, maker, bundle or plugin. Wuv adds plug-ins that crashed it while loading here by itself.\n");
    if (! content.empty() && content.back() != '\n') content += '\n';
    content += match + " | " + value + " | " + reason + "\n";
    std::ofstream (f, std::ios::binary | std::ios::trunc) << content;
    reloadPluginSkipList();
}
} // namespace wuv
