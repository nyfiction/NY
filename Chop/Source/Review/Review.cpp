#include "Review.h"
#include <fstream>
#include <iterator>

namespace sc
{
namespace
{
    int tolerance (double rate) { return std::max (1, (int) (0.01 * rate)); }   // 10 ms
}

std::filesystem::path Review::sidecarFor (const std::filesystem::path& source) { return source.parent_path() / (source.filename().string() + ".chop.json"); }

std::filesystem::path Review::oldSidecarFor (const std::filesystem::path& source) { return source.parent_path() / (source.filename().string() + ".samplecutter.json"); }

std::map<int, NoteEdit>::iterator Review::find (int onset, double rate)
{
    const int tol = tolerance (rate);
    const auto it = edits.lower_bound (onset - tol);   // the first edit at or after onset - 10 ms
    return it != edits.end() && it->first <= onset + tol ? it : edits.end();
}

std::map<int, NoteEdit>::const_iterator Review::find (int onset, double rate) const
{
    const int tol = tolerance (rate);
    const auto it = edits.lower_bound (onset - tol);   // the first edit at or after onset - 10 ms
    return it != edits.end() && it->first <= onset + tol ? it : edits.end();
}

NoteEdit Review::editOf (int onset, double rate) const
{
    const auto it = find (onset, rate);
    return it == edits.end() ? NoteEdit {} : it->second;
}

NoteEdit& Review::editFor (int onset, double rate)
{
    if (auto it = find (onset, rate); it != edits.end())
        return it->second;
    return edits[onset];
}

void Review::dropIfEmpty (int onset, double rate)
{
    if (auto it = find (onset, rate); it != edits.end() && it->second.empty())
        edits.erase (it);
}

void Review::setLabel (int onset, double rate, Label l) { editFor (onset, rate).label = l; }
void Review::setExcluded (int onset, double rate, bool e) { editFor (onset, rate).excluded = e; }
void Review::setLong (int onset, double rate, bool l) { editFor (onset, rate).isLong = l; }

void Review::resetNote (int onset, double rate)
{
    if (auto it = find (onset, rate); it != edits.end())
        edits.erase (it);
}

void Review::tidy (const Note& n, double rate)
{
    auto it = find (n.onset, rate);
    if (it == edits.end())
        return;
    auto& e = it->second;
    if (e.label && *e.label == n.label)
        e.label.reset();
    if (e.isLong && *e.isLong == n.isLong)
        e.isLong.reset();
    if (e.excluded && *e.excluded == n.excluded)
        e.excluded.reset();
    if (e.empty())
        edits.erase (it);
}

Analysis Review::apply (const Analysis& original) const
{
    Analysis a = original;
    for (auto& n : a.notes)
    {
        const auto e = editOf (n.onset, a.rate);
        if (e.isLong)
            n.isLong = *e.isLong;
        if (e.label)
            n.label = *e.label;
        if (e.excluded)
        {
            if (*e.excluded)
            {
                if (! n.excluded)
                    n.reason.clear();   // the owner's: "excluded in the review"
                n.excluded = true;
            }
            else if (n.root >= 0)
            {
                n.excluded = false;
                n.reason.clear();
            }
            else if (n.guessRoot >= 0)   // a pitch that couldn't be read: its guess, untuned
            {
                n.excluded = false;
                n.reason.clear();
                n.root = n.guessRoot;
                n.tunedNote = n.guessRoot;
                n.cents = 0.0f;
                if (! e.label)
                    n.label = Label::plain;
            }
        }
    }
    return a;
}

bool Review::save (const std::filesystem::path& source, int frames, double rate, std::string& error) const
{
    auto root = json::Value::object();
    root.set ("format", "sample-cutter-review");
    root.set ("version", 1);
    root.set ("source", source.filename().string());
    root.set ("frames", frames);
    root.set ("sampleRate", rate);
    root.set ("held", held == HeldChoice::vibratoElseLongPlain ? "vibrato" : "plain");
    auto list = json::Value::list();
    for (const auto& [onset, e] : edits)
    {
        if (e.empty())
            continue;
        auto o = json::Value::object();
        o.set ("onset", onset);
        if (e.label)
            o.set ("label", labelName (*e.label));
        if (e.excluded)
            o.set ("excluded", *e.excluded);
        if (e.isLong)
            o.set ("long", *e.isLong);
        list.add (o);
    }
    root.set ("edits", list);
    return writeText (sidecarFor (source), toJson (root), error);
}

bool Review::load (const std::filesystem::path& source, int frames, double rate)
{
    std::error_code ec;
    const auto file = std::filesystem::exists (sidecarFor (source), ec) ? sidecarFor (source) : oldSidecarFor (source);
    if (! std::filesystem::exists (file, ec))
        return false;
    std::ifstream in (file, std::ios::binary);
    const auto parsed = json::parse (std::string (std::istreambuf_iterator<char> (in), std::istreambuf_iterator<char>()));
    if (! parsed)
        return false;
    const auto& v = *parsed;
    if (v.get ("format").text() != "sample-cutter-review" || v.get ("frames").asInt() != frames
        || std::abs (v.get ("sampleRate").number() - rate) > 0.5)
        return false;
    edits.clear();
    held = v.get ("held").text() == "plain" ? HeldChoice::longPlainOnly : HeldChoice::vibratoElseLongPlain;
    for (const auto& item : v.get ("edits").items())
    {
        NoteEdit e;
        Label l;
        if (item.has ("label") && labelFromName (item.get ("label").text(), l))
            e.label = l;
        if (item.has ("excluded"))
            e.excluded = item.get ("excluded").flag();
        if (item.has ("long"))
            e.isLong = item.get ("long").flag();
        if (! e.empty())
            edits[item.get ("onset").asInt()] = e;
    }
    return true;
}
} // namespace sc
