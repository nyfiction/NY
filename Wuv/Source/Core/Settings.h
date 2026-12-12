#pragma once
// The app's settings (0.45.0, no JUCE): name -> value pairs in an XML file, the same format and place JUCE's
// PropertiesFile used (~/Library/Application Support/NY/Wuv/Wuv.settings), so nobody's settings are lost.
// Written on every change (a small file; via a temporary file and a rename).
#include <filesystem>
#include <map>
#include <string>

namespace wuv
{
class Settings
{
public:
    explicit Settings (std::filesystem::path file);
    static std::filesystem::path defaultFile();   // ~/Library/Application Support/NY/Wuv/Wuv.settings

    std::string getValue (const std::string& key, const std::string& fallback = {}) const;
    int getIntValue (const std::string& key, int fallback = 0) const;
    double getDoubleValue (const std::string& key, double fallback = 0) const;
    bool getBoolValue (const std::string& key, bool fallback = false) const;
    bool containsKey (const std::string& key) const { return values.count (key) > 0; }
    void setValue (const std::string& key, const std::string& value);
    void setValue (const std::string& key, const char* value) { setValue (key, std::string (value)); }
    void setValue (const std::string& key, int value);
    void setValue (const std::string& key, double value);
    void setValue (const std::string& key, bool value) { setValue (key, value ? 1 : 0); }
    void removeValue (const std::string& key);
    const std::filesystem::path& getFile() const { return file; }
    bool save() const;

private:
    std::filesystem::path file;
    std::map<std::string, std::string> values;
};
} // namespace wuv
