// The panel's help balloons (the owner, 2026-12-18: "helper balloons when hovering over controls for the first time"):
// what each control's balloon says, and which have been seen. Each shows once, the first time the pointer rests on its
// control; that is remembered for this user, in every DeepMorph and every song. The panel's HELP key shows them every time.
#pragma once

#include <filesystem>
#include <set>
#include <string>
#include <vector>

namespace deepmorph
{
struct HelpText { std::string title; std::vector<std::string> lines; };

class Help
{
public:
    static const HelpText* find (const std::string& control);   // nullptr: none for it
    static std::vector<std::string> controls();

    static Help& shared();                                // one for every open DeepMorph (message thread)
    bool wants (const std::string& control) const;        // show it now? (not seen yet, or HELP is on)
    void saw (const std::string& control);
    bool always() const { return on; }
    void setAlways (bool);
    // where it is kept (tests: a folder of their own); reads what is there
    void useFolder (const std::filesystem::path&);

private:
    Help();
    std::filesystem::path folder;
    std::set<std::string> seen;
    bool on = false;
    void load();
    void store() const;
};
} // namespace deepmorph
