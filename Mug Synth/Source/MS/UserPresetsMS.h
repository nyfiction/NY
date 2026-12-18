// User presets without JUCE (1.4.0): the same files as before, so presets saved by any Mug version load in every
// other one.
//
//   ~/Library/Application Support/NY/Mug Synth/User Presets/<name>.mugpreset
//
//   <MugUserPreset name="My Brass"><MugSynth><PARAM id="cutoff" value="1234.5"/> ... </MugSynth></MugUserPreset>
//
// Reading uses makeasound's reader of that XML (Compat::parseJuceXml); writing is a few lines of our own.

#pragma once

#include <MakeASound/Plugin/MakeASoundPlugin.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#if defined (_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #include <windows.h>
 #include <shellapi.h>
 #pragma comment (lib, "shell32.lib")
 // windows.h's old 16-bit leftovers: "near" and "far" are plain names in Mug's code (the panel, the test tool)
 #undef near
 #undef far
#endif

namespace mug::ms
{
namespace fs = std::filesystem;

struct UserPresetFiles
{
    // The test tool points this at a scratch folder so it never touches the real presets.
    static fs::path& folderOverride() { static fs::path p; return p; }

    static fs::path folder()
    {
        if (! folderOverride().empty())
            return folderOverride();
#if defined (_WIN32)
        // Windows (the VST3, 1.4.8): %APPDATA%\NY\Mug Synth\User Presets (read wide: a user name may be non-ASCII)
        const wchar_t* appData = _wgetenv (L"APPDATA");
        return fs::path (appData != nullptr ? appData : L"") / L"NY" / L"Mug Synth" / L"User Presets";
#else
        const char* home = std::getenv ("HOME");
        return fs::path (home != nullptr ? home : "") / "Library/Application Support/NY/Mug Synth/User Presets";
#endif
    }

    // Names are UTF-8 everywhere; on Windows a plain std::string path would be read in the ANSI code page.
    static fs::path pathFromUtf8 (const std::string& s) { return fs::path (std::u8string (s.begin(), s.end())); }
    static std::string utf8 (const fs::path& p) { const auto u = p.u8string(); return std::string (u.begin(), u.end()); }

    static std::string trimmed (const std::string& s)
    {
        const auto a = s.find_first_not_of (" \t\r\n"), b = s.find_last_not_of (" \t\r\n");
        return a == std::string::npos ? std::string() : s.substr (a, b - a + 1);
    }

    // A name made safe as a file name: characters a file system may refuse become nothing.
    static std::string fileNameFor (const std::string& name)
    {
        std::string out;
        for (char c : trimmed (name))
            if (std::string_view ("\"#@,;:<>*^|?\\/").find (c) == std::string_view::npos && (unsigned char) c >= 32)
                out += c;
        if (out.size() > 128) out.resize (128);
        return trimmed (out);
    }

    static fs::path fileFor (const std::string& name) { return folder() / pathFromUtf8 (fileNameFor (name) + ".mugpreset"); }

    static std::optional<std::string> readFile (const fs::path& p)
    {
        std::ifstream in (p, std::ios::binary);
        if (! in) return std::nullopt;
        std::ostringstream s;
        s << in.rdbuf();
        return s.str();
    }

    // The preset's root element, if the file is one.
    static std::optional<MakeASound::Compat::JuceTree> parse (const fs::path& p)
    {
        const auto text = readFile (p);
        if (! text) return std::nullopt;
        auto tree = MakeASound::Compat::parseJuceXml (*text);
        if (! tree || tree->type != "MugUserPreset") return std::nullopt;
        return tree;
    }

    // Display names, sorted alphabetically (case-insensitive).
    static std::vector<std::string> names()
    {
        std::vector<std::string> result;
        std::error_code ec;
        for (const auto& entry : fs::directory_iterator (folder(), ec))
        {
            if (! entry.is_regular_file() || entry.path().extension() != ".mugpreset")
                continue;
            if (const auto tree = parse (entry.path()))
            {
                const auto* n = tree->property ("name");
                const std::string name = n != nullptr ? *n : utf8 (entry.path().stem());
                if (std::find (result.begin(), result.end(), name) == result.end())
                    result.push_back (name);
            }
        }
        std::sort (result.begin(), result.end(), [] (const std::string& a, const std::string& b)
        {
            return std::lexicographical_compare (a.begin(), a.end(), b.begin(), b.end(),
                                                 [] (char x, char y) { return std::tolower ((unsigned char) x) < std::tolower ((unsigned char) y); });
        });
        return result;
    }

    static bool exists (const std::string& name)
    {
        const auto all = names();
        return std::find (all.begin(), all.end(), trimmed (name)) != all.end();
    }

    // The saved parameter tree (root "MugSynth"), if there is such a preset.
    static std::optional<MakeASound::Compat::JuceTree> load (const std::string& name)
    {
        if (auto tree = parse (fileFor (name)))
            if (const auto* state = tree->child ("MugSynth"))
                return *state;
        return std::nullopt;
    }

    static std::string escaped (const std::string& s)
    {
        std::string out;
        for (char c : s)
            switch (c)
            {
                case '&':  out += "&amp;";  break;
                case '<':  out += "&lt;";   break;
                case '>':  out += "&gt;";   break;
                case '"':  out += "&quot;"; break;
                case '\'': out += "&apos;"; break;
                default:   out += c;
            }
        return out;
    }

    // Writes a preset: `values` are (parameter id, plain value) in parameter order.
    static bool save (const std::string& name, const std::vector<std::pair<std::string, float>>& values)
    {
        const auto n = trimmed (name);
        if (n.empty() || fileNameFor (n).empty())
            return false;
        std::string xml = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n\n<MugUserPreset name=\"" + escaped (n) + "\">\n  <MugSynth>\n";
        char buf[64];
        for (const auto& [pid, v] : values)
        {
            std::snprintf (buf, sizeof (buf), "%.9g", (double) v);
            xml += "    <PARAM id=\"" + escaped (pid) + "\" value=\"" + buf + "\"/>\n";
        }
        xml += "  </MugSynth>\n</MugUserPreset>\n";
        std::error_code ec;
        fs::create_directories (folder(), ec);
        std::ofstream out (fileFor (n), std::ios::binary | std::ios::trunc);
        if (! out) return false;
        out << xml;
        return (bool) out;
    }

    // 1.4.14 (the preset browser's x): where remove() moves a preset. Empty: ~/.Trash on the Mac, the Recycle Bin on
    // Windows; the test tool gives a folder of its own.
    static fs::path& trashOverride() { static fs::path p; return p; }

    // Takes a User preset away where the user can take it back (Ox's way): the Trash (a number added if the Trash has
    // one of that name), on Windows the Recycle Bin; the web page has neither, so there it is deleted. False if there
    // is no such preset.
    static bool remove (const std::string& name)
    {
        std::error_code ec;
        const auto file = fileFor (name);
        if (! fs::exists (file, ec)) return false;
        fs::path trash = trashOverride();
#if defined (_WIN32)
        if (trash.empty())
        {
            std::wstring from = file.wstring();
            from.push_back (L'\0');   // (a list of names, ended by an empty one)
            SHFILEOPSTRUCTW op {};
            op.wFunc = FO_DELETE;
            op.pFrom = from.c_str();
            op.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_NOERRORUI | FOF_SILENT;
            if (SHFileOperationW (&op) == 0 && ! op.fAnyOperationsAborted && ! fs::exists (file, ec)) return true;
        }
#elif ! defined (__EMSCRIPTEN__)
        if (trash.empty())
            if (const char* home = std::getenv ("HOME")) trash = fs::path (home) / ".Trash";
#endif
        if (! trash.empty() && fs::is_directory (trash, ec))
        {
            fs::path to = trash / file.filename();
            for (int i = 2; fs::exists (to, ec) && i < 100; ++i)
                to = trash / pathFromUtf8 (utf8 (file.stem()) + " " + std::to_string (i) + ".mugpreset");
            fs::rename (file, to, ec);
            if (! ec) return true;
        }
        return fs::remove (file, ec);
    }
};
} // namespace mug::ms
