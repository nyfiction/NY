#include "Dialogs.h"
#include "Core/Platform.h"
#include "Theme.h"
#include "LetterKeys.h"
#include "Kit/FileDialogs.h"
#include "Core/Text.h"
#include <algorithm>
#include <cstdlib>
#include <locale>
#include <map>
#include <random>
#include <sstream>

namespace wuv::dialogs
{
namespace
{
// ------------------------------------------------------------------------------------------------ small helpers
void playAlertSound() { platform::playAlertSound(); }

// A number read the way the old windows did: the leading number of the text (C locale), 0 when there is none
double numberIn (const std::string& t)
{
    std::istringstream in (text::trim (t));
    in.imbue (std::locale::classic());
    double v = 0.0;
    if (! (in >> v)) return 0.0;
    return v;
}
std::string commaToDot (std::string s) { std::replace (s.begin(), s.end(), ',', '.'); return s; }
// "12.50" -> "12.5", "10.00" -> "10": trailing zeros, then a trailing point, dropped
std::string trimNumber (std::string s)
{
    while (! s.empty() && s.back() == '0') s.pop_back();
    while (! s.empty() && s.back() == '.') s.pop_back();
    return s;
}

// Text wrapped at spaces (and newlines) to a width: the lines, measured with the font
std::vector<std::string> wrapLines (const std::string& t, const ui::Font& font, float width)
{
    std::vector<std::string> lines;
    std::string para;
    auto flush = [&] (const std::string& p)
    {
        std::string line, word;
        auto put = [&]
        {
            if (word.empty()) return;
            const auto tried = line.empty() ? word : line + " " + word;
            if (! line.empty() && ui::textWidth (tried, font) > width) { lines.push_back (line); line = word; }
            else line = tried;
            word.clear();
        };
        for (const char c : p) { if (c == ' ') put(); else word += c; }
        put();
        lines.push_back (line);
    };
    for (const char c : t) { if (c == '\n') { flush (para); para.clear(); } else para += c; }
    flush (para);
    return lines;
}

// The code points of a UTF-8 string (for shortening a path in the middle without splitting a character)
std::vector<std::string> codePoints (const std::string& s)
{
    std::vector<std::string> out;
    for (size_t i = 0; i < s.size();)
    {
        size_t n = 1;
        const auto c = (unsigned char) s[i];
        if (c >= 0xf0) n = 4; else if (c >= 0xe0) n = 3; else if (c >= 0xc0) n = 2;
        out.push_back (s.substr (i, n));
        i += n;
    }
    return out;
}

// ------------------------------------------------------------------------------------------------ the question window
// The content of every small window here: a title, a wrapped message, optional rows (a labelled text field, a
// labelled choice, a custom part, a toggle, a wrapped note) and a row of buttons. Return presses the default button,
// Escape the cancel one; in windows without a text field a button's first letter presses it (0.31.0, LetterKeys.h).
class QuestionPanel : public ui::Component
{
public:
    static constexpr float panelWidth = 460.0f, pad = 20.0f, labelH = 17.0f, fieldH = 26.0f, gap = 8.0f, buttonH = 28.0f;

    QuestionPanel (std::string t, std::string m) : title (std::move (t)), message (std::move (m)) {}

    // the result of the button pressed (or the cancel result for Escape / the close button)
    std::function<void (int)> onResult;

    ui::TextField& addTextField (const std::string& id, const std::string& initial, const std::string& label)
    {
        auto f = std::make_unique<ui::TextField> (initial);
        auto& ref = *f;
        ref.onReturnKey = [this] { pressDefault(); };
        ref.onEscapeKey = [this] { pressCancel(); };
        fields[id] = &ref;
        addRow (label, std::move (f), fieldH);
        hasTextField = true;
        return ref;
    }
    ui::ComboBox& addComboBox (const std::string& id, const std::vector<std::string>& items, const std::string& label)
    {
        auto c = std::make_unique<ui::ComboBox>();
        for (size_t i = 0; i < items.size(); ++i) c->addItem (items[i], (int) i + 1);
        if (! items.empty()) c->setSelectedId (1);
        auto& ref = *c;
        combos[id] = &ref;
        addRow (label, std::move (c), fieldH);
        return ref;
    }
    void addCustom (const std::string& label, std::unique_ptr<ui::Component> c, float height) { addRow (label, std::move (c), height); }
    void addTextBlock (const std::string& t) { rows.push_back ({ {}, nullptr, 0.0f, t }); }
    void addButton (const std::string& text, int result, bool isDefault, bool isCancel)
    {
        auto b = std::make_unique<ui::TextButton> (text);
        b->onClick = [this, result] { finish (result); };
        addAndMakeVisible (*b);
        if (isDefault) defaultResult = result;
        if (isCancel) cancelResult = result;
        buttons.push_back ({ std::move (b), result });
    }
    void addOkCancel (const std::string& ok = "OK")
    {
        addButton (ok, 1, true, false);
        addButton ("Cancel", 0, false, true);
    }

    std::string textOf (const std::string& id) const { const auto it = fields.find (id); return it != fields.end() ? it->second->getText() : std::string(); }
    ui::TextField* field (const std::string& id) { const auto it = fields.find (id); return it != fields.end() ? it->second : nullptr; }
    ui::ComboBox* combo (const std::string& id) { const auto it = combos.find (id); return it != combos.end() ? it->second : nullptr; }
    int indexOf (const std::string& id) const { const auto it = combos.find (id); return it != combos.end() ? it->second->getSelectedId() - 1 : -1; }
    int getCancelResult() const { return cancelResult; }

    // the first-letter keys (none in a window with a text field: there the letters are typing)
    std::vector<int> letters() const
    {
        if (hasTextField) return std::vector<int> (buttons.size(), 0);
        std::vector<std::string> labels;
        for (const auto& b : buttons) labels.push_back (b.button->getButtonText());
        return letterKeys (labels);
    }
    // e.g. "s -> Save, d -> Don't Save, c -> Cancel" (for --dialog-keys)
    std::string describeKeys() const
    {
        const auto keys = letters();
        std::vector<std::string> parts;
        for (size_t i = 0; i < buttons.size(); ++i)
            if (keys[i] != 0) parts.push_back (std::string (1, (char) keys[i]) + " -> " + buttons[i].button->getButtonText());
        parts.push_back ("Return -> " + labelFor (defaultResult));
        parts.push_back ("Escape -> " + labelFor (cancelResult));
        return text::join (parts, ", ");
    }

    // sizes everything (call after adding the rows and buttons)
    void layout()
    {
        const float inner = panelWidth - 2 * pad;
        float y = pad;
        y += 22.0f;                                               // the title
        messageLines = wrapLines (message, uiFont (13.0f), inner);
        if (! message.empty()) y += 6.0f + lineH (13.0f) * (float) messageLines.size();
        for (auto& r : rows)
        {
            y += gap + 4.0f;
            if (r.component == nullptr)
            {
                r.lines = wrapLines (r.text, uiFont (12.5f), inner);
                r.top = y;
                y += lineH (12.5f) * (float) r.lines.size();
                continue;
            }
            r.top = y;
            if (! r.label.empty()) y += labelH;
            r.component->setBounds (pad, y, inner, r.height);
            y += r.height;
        }
        y += 18.0f;
        // the buttons, centred
        float total = 0.0f;
        std::vector<float> widths;
        for (const auto& b : buttons)
        {
            widths.push_back (std::max (80.0f, ui::textWidth (b.button->getButtonText(), uiFont (13.0f)) + 30.0f));
            total += widths.back();
        }
        total += 10.0f * (float) std::max (0, (int) buttons.size() - 1);
        float x = (panelWidth - total) * 0.5f;
        for (size_t i = 0; i < buttons.size(); ++i)
        {
            buttons[i].button->setBounds (x, y, widths[i], buttonH);
            x += widths[i] + 10.0f;
        }
        y += buttonH + pad;
        setSize (panelWidth, y);
    }

    void paint (ui::Painter& g) override
    {
        ui::paintChassis (g, getLocalBox(), 0.0f);   // 1.1.0: the owner's window frame
        const float inner = getWidth() - 2 * pad;
        g.setColour (colours::text);
        g.setFont (uiFont (15.0f, true));
        g.drawText (title, { pad, pad, inner, 20.0f }, ui::Align::left);
        float y = pad + 22.0f + 6.0f;
        g.setFont (uiFont (13.0f));
        g.setColour (colours::textSoft);
        for (const auto& l : messageLines) { g.drawText (l, { pad, y, inner, lineH (13.0f) }, ui::Align::left, false); y += lineH (13.0f); }
        for (const auto& r : rows)
        {
            if (r.component == nullptr)
            {
                g.setFont (uiFont (12.5f));
                g.setColour (colours::muted);
                float ly = r.top;
                for (const auto& l : r.lines) { g.drawText (l, { pad, ly, inner, lineH (12.5f) }, ui::Align::left, false); ly += lineH (12.5f); }
                continue;
            }
            if (! r.label.empty())
            {
                g.setFont (uiFont (12.5f));
                g.setColour (colours::muted);
                g.drawText (r.label, { pad, r.top, inner, labelH - 2.0f }, ui::Align::left);
            }
        }
    }

    bool keyPressed (const ui::Key& k) override
    {
        if (k.key == ui::Key::returnKey) { pressDefault(); return true; }
        if (k.key == ui::Key::escape) { pressCancel(); return true; }
        if (k.mods.command || k.mods.alt || k.mods.control) return false;
        const auto keys = letters();
        for (size_t i = 0; i < buttons.size(); ++i)
            if (keys[i] != 0 && k.key == keys[i]) { buttons[i].button->click(); return true; }
        return false;
    }

    void focusFirstField()
    {
        for (const auto& r : rows)
            if (auto* f = dynamic_cast<ui::TextField*> (r.component)) { f->focus(); return; }
    }

    void pressDefault() { finish (defaultResult); }
    void pressCancel() { finish (cancelResult); }

private:
    struct Row
    {
        std::string label;
        ui::Component* component = nullptr;   // null: a wrapped note
        float height = 0.0f;
        std::string text;
        std::vector<std::string> lines;
        float top = 0.0f;
    };
    struct Button { std::unique_ptr<ui::TextButton> button; int result; };
    std::string title, message;
    std::vector<std::string> messageLines;
    std::vector<Row> rows;
    std::vector<std::unique_ptr<ui::Component>> owned;
    std::vector<Button> buttons;
    std::map<std::string, ui::TextField*> fields;
    std::map<std::string, ui::ComboBox*> combos;
    int defaultResult = 1, cancelResult = 0;
    bool hasTextField = false, finished = false;

    static float lineH (float size) { return std::ceil (size * 1.35f); }
    void addRow (const std::string& label, std::unique_ptr<ui::Component> c, float height)
    {
        addAndMakeVisible (*c);
        rows.push_back ({ label, c.get(), height, {} });
        owned.push_back (std::move (c));
    }
    std::string labelFor (int result) const
    {
        for (const auto& b : buttons) if (b.result == result) return b.button->getButtonText();
        return "nothing";
    }
    void finish (int result)
    {
        if (finished) return;
        finished = true;
        if (onResult) onResult (result);
    }
};

// The open question windows: each its content and its window, destroyed together (asynchronously) when answered
struct OpenWindow
{
    std::unique_ptr<ui::Component> content;
    std::unique_ptr<ui::Window> window;
};
std::vector<std::unique_ptr<OpenWindow>>& openWindows()
{
    static std::vector<std::unique_ptr<OpenWindow>> list;
    return list;
}
void destroyLater (OpenWindow* w)
{
    ui::callAsync ([w]
    {
        auto& list = openWindows();
        list.erase (std::remove_if (list.begin(), list.end(), [w] (const auto& p) { return p.get() == w; }), list.end());
    });
}

// Shows a question window (modal). `onAnswer` gets the panel (still alive) and the result; the window is closed first.
void show (std::unique_ptr<QuestionPanel> panel, const std::string& title, std::function<void (QuestionPanel&, int)> onAnswer)
{
    panel->layout();
    auto open = std::make_unique<OpenWindow>();
    auto* raw = open.get();
    auto* p = panel.get();
    ui::WindowSpec spec;
    spec.title = title;
    spec.width = p->getWidth();
    spec.height = p->getHeight();
    spec.modal = true;
    spec.background = colours::window;
    open->window = std::make_unique<ui::Window> (*p, spec);
    open->content = std::move (panel);
    auto answered = std::make_shared<bool> (false);
    p->onResult = [raw, p, answered, onAnswer] (int result)
    {
        if (*answered) return;
        *answered = true;
        raw->window->setVisible (false);
        destroyLater (raw);
        if (onAnswer) onAnswer (*p, result);
    };
    open->window->onClose = [p] { p->pressCancel(); };   // the close button = Cancel
    open->window->onUnhandledKey = [p] (const ui::Key& k) { return p->keyPressed (k); };
    open->window->centre();
    open->window->setVisible (true);
    p->focusFirstField();
    openWindows().push_back (std::move (open));
}

// ------------------------------------------------------------------------------------------------ the recording's folder row
// The folder line of the recording's Save window: where it goes, and Change...
class FolderRow : public ui::Component
{
public:
    explicit FolderRow (const std::filesystem::path& f) : folder (f)
    {
        path.setColour (colours::text);
        addAndMakeVisible (path);
        addAndMakeVisible (change);
        change.setTooltip ("Save into another folder (it becomes the save folder from now on)");
        change.onClick = [this]
        {
            ui::OpenSpec spec;
            spec.title = "Choose the folder to save the recording in";
            spec.startIn = folder;
            spec.folders = true;
            ui::chooseToOpen (spec, [this, alive = watch.handle()] (std::vector<std::filesystem::path> chosen)
            {
                if (alive.expired() || chosen.empty()) return;
                std::error_code ec;
                if (std::filesystem::is_directory (chosen.front(), ec)) setFolder (chosen.front());
            });
        };
        setFolder (f);
        setSize (440, 30);
    }
    std::filesystem::path folder;
    void setFolder (const std::filesystem::path& f)
    {
        folder = f;
        // the home folder as ~, the middle shortened if long, the whole path in the tooltip
        auto t = f.string();
        if (const auto home = platform::homeFolder().string(); ! home.empty())
            for (size_t at = t.find (home); at != std::string::npos; at = t.find (home, at + 1))
                t.replace (at, home.size(), "~");
        if (const auto cps = codePoints (t); cps.size() > 52)
        {
            std::string shortened;
            for (size_t i = 0; i < 18; ++i) shortened += cps[i];
            shortened += "\xe2\x80\xa6";
            for (size_t i = cps.size() - 32; i < cps.size(); ++i) shortened += cps[i];
            t = shortened;
        }
        path.setText (t);
        path.setTooltip (f.string());
    }
    void resized() override
    {
        auto line = getLocalBox().removeFromTop (28);
        change.setBounds (line.removeFromRight (96));
        line.removeFromRight (8);
        path.setBounds (line);
    }
private:
    ui::Label path;
    ui::TextButton change { "Change..." };
    ui::Watch watch;
};

std::unique_ptr<QuestionPanel> recordingNamePanel (const std::string& name, const std::string& extension, const std::filesystem::path& folder)
{
    std::string kind = extension.size() > 1 ? extension.substr (1) : extension;
    std::transform (kind.begin(), kind.end(), kind.begin(), [] (unsigned char c) { return (char) std::toupper (c); });
    auto p = std::make_unique<QuestionPanel> ("Save the recording", "Give it a name. It is saved as " + kind + " in the folder below.");
    auto& ed = p->addTextField ("name", name, "File name");
    ed.selectAll();
    ed.onTextChange = [&ed] { if (const auto t = ed.getText(); t.size() > 200) ed.setText (t.substr (0, 200)); };   // at most 200 characters
    p->addCustom ("Folder", std::make_unique<FolderRow> (folder), 30.0f);
    p->addOkCancel ("Save");
    return p;
}

std::unique_ptr<QuestionPanel> questionPanel (const std::string& title, const std::string& message, const std::string& first,
                                              const std::string& second)
{
    auto p = std::make_unique<QuestionPanel> (title, message);
    p->addButton (first, 1, true, false);
    p->addButton (second, 2, false, false);
    p->addButton ("Cancel", 0, false, true);
    return p;
}
} // namespace

// ------------------------------------------------------------------------------------------------ the windows
void showMessage (const std::string& title, const std::string& message)
{
    auto p = std::make_unique<QuestionPanel> (title, message);
    p->addButton ("OK", 1, true, true);   // O, Return or Escape
    show (std::move (p), title, {});
}

void askNumber (const std::string& title, const std::string& message, const std::string& label,
                double initial, std::function<void (double)> onOk)
{
    auto p = std::make_unique<QuestionPanel> (title, message);
    p->addTextField ("value", trimNumber (text::fixed (initial, 2)), label);
    p->addOkCancel();
    show (std::move (p), title, [onOk] (QuestionPanel& w, int result)
    {
        if (result != 1) return;
        const auto t = text::trim (w.textOf ("value"));
        if (t.empty() || ! text::onlyOf (t, "-+0123456789.,"))
        {
            playAlertSound();
            return;
        }
        onOk (numberIn (commaToDot (t)));
    });
}

void askGenerate (const GenerateOptions& d, const std::string& where, bool lengthFixed, std::function<void (GenerateOptions)> onOk)
{
    auto p = std::make_unique<QuestionPanel> ("Generate", where);
    p->addComboBox ("type", waveformNames(), "What").setSelectedId ((int) d.type + 1);
    p->addTextField ("freq", trimNumber (text::fixed (d.frequency, 1)), "Frequency (Hz)");
    p->addTextField ("to", text::fixed (d.toFrequency, 0), "Sweep to (Hz)");
    p->addTextField ("level", text::fixed (d.levelDb, 1), "Level (dB; noise: RMS)");
    p->addTextField ("secs", trimNumber (text::fixed (d.seconds, 3)), "Length (seconds)");
    if (lengthFixed) p->field ("secs")->setEnabled (false);
    p->addTextBlock ("Handy: 1 kHz at -18 dB as a reference tone; pink noise to check a room or a mix; a sweep to test a speaker or an EQ.");
    p->addOkCancel ("Generate");
    show (std::move (p), "Generate", [onOk, d] (QuestionPanel& w, int result)
    {
        if (result != 1) return;
        auto num = [&w] (const char* id) { return numberIn (commaToDot (text::trim (w.textOf (id)))); };
        GenerateOptions o = d;
        o.type = (Waveform) std::max (0, w.indexOf ("type"));
        o.frequency = std::clamp (num ("freq"), 1.0, 96000.0);
        o.toFrequency = std::clamp (num ("to"), 1.0, 96000.0);
        o.levelDb = (float) std::clamp (num ("level"), -120.0, 0.0);
        o.seconds = std::clamp (num ("secs"), 0.001, 3600.0);
        o.seed = (int) std::random_device {}();
        onOk (o);
    });
}

void askPasteMix (float clipDb, float existingDb, std::function<void (float, float)> onOk)
{
    auto p = std::make_unique<QuestionPanel> ("Paste Mix", "Mixes the clipboard into the audio at the cursor (a voice over music, a sound effect "
                                                           "into a scene). The file grows if the clipboard runs past its end.");
    p->addTextField ("clip", text::fixed (clipDb, 1), "Clipboard level (dB)");
    p->addTextField ("existing", text::fixed (existingDb, 1), "Existing audio level (dB)");
    p->addOkCancel ("Mix");
    show (std::move (p), "Paste Mix", [onOk] (QuestionPanel& w, int result)
    {
        if (result != 1) return;
        onOk ((float) numberIn (w.textOf ("clip")), (float) numberIn (w.textOf ("existing")));
    });
}

void askText (const std::string& title, const std::string& message, const std::string& label, const std::string& initial,
              std::function<void (std::string)> onOk)
{
    auto p = std::make_unique<QuestionPanel> (title, message);
    p->addTextField ("text", initial, label).selectAll();
    p->addOkCancel();
    show (std::move (p), title, [onOk] (QuestionPanel& w, int result)
    {
        const auto t = text::trim (w.textOf ("text"));
        if (result == 1 && ! t.empty()) onOk (t);
    });
}

void askNormalize (const std::string& info, int mode, float target, std::function<void (int, float)> onOk)
{
    // ready targets: { label, mode, target }
    struct Ready { const char* label; int mode; float target; };
    static const Ready ready[] = {
        { "Podcast, stereo: -16 LUFS", 1, -16.0f },
        { "Podcast, mono: -19 LUFS", 1, -19.0f },
        { "Audiobook (ACX / Audible): RMS -20 dB", 2, -20.0f },
        { "Streaming (Spotify, YouTube, Tidal): -14 LUFS", 1, -14.0f },
        { "Apple Music: -16 LUFS", 1, -16.0f },
        { "Broadcast (EBU R128): -23 LUFS", 1, -23.0f } };
    auto p = std::make_unique<QuestionPanel> ("Normalize", info);
    auto& modeBox = p->addComboBox ("mode", { "Peak level (dBFS)", "Loudness (LUFS, EBU R128)", "RMS level (dB)" }, "Normalize to");
    modeBox.setSelectedId (std::clamp (mode, 0, 2) + 1);
    auto& readyBox = p->addComboBox ("ready", {}, "Or a ready target");
    readyBox.addItem ("Choose...", 1);
    for (int i = 0; i < (int) std::size (ready); ++i) readyBox.addItem (ready[i].label, i + 2);
    readyBox.setSelectedId (1);
    auto& targetEditor = p->addTextField ("target", text::fixed (target, 1), "Target");
    p->addTextBlock ("Loudness and RMS targets can push peaks over the top: the result says so; then run the Limiter "
                     "(its presets include Podcast and Audiobook ACX).");
    modeBox.onChange = [&modeBox, &targetEditor, &readyBox]
    {
        const int m = modeBox.getSelectedId() - 1;
        targetEditor.setText (m == 1 ? "-14.0" : m == 2 ? "-20.0" : "-1.0");
        readyBox.setSelectedId (1);
    };
    readyBox.onChange = [&modeBox, &targetEditor, &readyBox]
    {
        const int i = readyBox.getSelectedId() - 2;
        if (i < 0 || i >= (int) std::size (ready)) return;
        modeBox.setSelectedId (ready[i].mode + 1);
        targetEditor.setText (text::fixed (ready[i].target, 1));
    };
    p->addOkCancel ("Normalize");
    show (std::move (p), "Normalize", [onOk] (QuestionPanel& w, int result)
    {
        if (result != 1) return;
        const auto t = text::trim (w.textOf ("target"));
        if (t.empty()) { playAlertSound(); return; }
        onOk (w.indexOf ("mode"), (float) numberIn (t));
    });
}

void askResample (double currentRate, std::function<void (double)> onOk)
{
    static const double rates[] = { 8000, 11025, 16000, 22050, 32000, 44100, 48000, 88200, 96000, 176400, 192000 };
    auto p = std::make_unique<QuestionPanel> ("Resample", "Now " + text::fixed (currentRate, 0) + " Hz. The pitch and length in seconds stay the same.");
    std::vector<std::string> items;
    int current = 5;
    for (size_t i = 0; i < std::size (rates); ++i)
    {
        items.push_back (text::fixed (rates[i], 0) + " Hz");
        if (rates[i] == (currentRate == 48000 ? 44100 : 48000)) current = (int) i;
    }
    p->addComboBox ("rate", items, "New rate").setSelectedId (current + 1);
    p->addOkCancel ("Resample");
    show (std::move (p), "Resample", [onOk] (QuestionPanel& w, int result)
    {
        const int i = w.indexOf ("rate");
        if (result == 1 && i >= 0 && i < (int) std::size (rates)) onOk (rates[(size_t) i]);
    });
}

void askStretch (const std::string& info, int mode, double percent, std::function<void (int, double)> onOk)
{
    auto p = std::make_unique<QuestionPanel> ("Time Stretch / Change Speed", info);
    p->addComboBox ("mode", { "Time stretch: keep the pitch", "Change speed: the pitch follows (like tape)" }, "How").setSelectedId (mode + 1);
    p->addTextField ("percent", trimNumber (text::fixed (percent, 2)), "New length (% of now)");
    p->addTextBlock ("Under 100 % is shorter (faster), over 100 % longer (slower). Time stretch sounds best between "
                     "75 % and 150 %; it accepts 25 % to 400 %.");
    p->addOkCancel ("Apply");
    show (std::move (p), "Time Stretch / Change Speed", [onOk] (QuestionPanel& w, int result)
    {
        if (result != 1) return;
        auto t = text::trim (w.textOf ("percent"));
        while (! t.empty() && t.back() == '%') t.pop_back();
        t = commaToDot (text::trim (t));
        const double v = numberIn (t);
        if (t.empty() || ! text::onlyOf (t, "0123456789.") || v < 25.0 || v > 400.0)
        {
            playAlertSound();
            return;
        }
        onOk (w.indexOf ("mode"), v);
    });
}

std::unique_ptr<ui::Component> makeRecordingNamePanel (const std::string& name, const std::string& extension, const std::filesystem::path& folder)
{
    auto p = recordingNamePanel (name, extension, folder);
    p->layout();
    return p;
}

void askRecordingName (const std::string& name, const std::string& extension, const std::filesystem::path& folder,
                       std::function<void (std::string, std::filesystem::path)> onOk)
{
    auto p = recordingNamePanel (name, extension, folder);
    show (std::move (p), "Save the recording", [onOk, extension] (QuestionPanel& w, int result)
    {
        if (result != 1) return;
        auto t = text::trim (w.textOf ("name"));
        if (text::endsWith (text::lower (t), text::lower (extension))) t = t.substr (0, t.size() - extension.size());
        t = text::trim (text::legalFileName (t));
        std::filesystem::path chosen;
        for (auto* c : w.getChildren())
            if (auto* row = dynamic_cast<FolderRow*> (c)) chosen = row->folder;
        if (t.empty()) { playAlertSound(); return; }
        onOk (t, chosen);
    });
}

void askSaveOptions (const SaveOptions& d, double sampleRate, int channels, std::function<void (SaveOptions)> onOk)
{
    auto p = std::make_unique<QuestionPanel> ("Save As", "Choose the format, then where to save.");
    auto& format = p->addComboBox ("format", { "WAV", "AIFF", "FLAC", "MP3", "AAC (.m4a)" }, "Format");
    auto& bits = p->addComboBox ("bits", { "16-bit", "24-bit", "32-bit float" }, "Bit depth");
    auto& mp3 = p->addComboBox ("mp3", { "128 kbps", "192 kbps", "256 kbps", "320 kbps", "VBR, best (V0)", "VBR, standard (V2)", "VBR, small (V5)" }, "MP3 quality");
    auto& aac = p->addComboBox ("aac", { "128 kbps", "192 kbps", "256 kbps", "320 kbps" }, "AAC bitrate");
    auto ditherOwned = std::make_unique<ui::ToggleButton> ("Dither when reducing the bit depth");
    auto& dither = *ditherOwned;
    dither.setSize (300, 26);
    dither.setToggleState (d.dither);
    p->addCustom ({}, std::move (ditherOwned), 26.0f);
    std::string note;
    if (sampleRate > 48000.0) note += "MP3 and AAC are saved at " + std::string (std::lround (sampleRate) % 11025 == 0 ? "44.1" : "48") + " kHz. ";
    if (channels > 2) note += "MP3 and AAC hold 2 channels: the others are mixed down.";
    if (! note.empty()) p->addTextBlock (note);

    format.setSelectedId ((int) d.kind + 1);
    bits.setSelectedId ((d.bitsPerSample >= 32 ? 2 : d.bitsPerSample >= 24 ? 1 : 0) + 1);
    mp3.setSelectedId ((d.mp3Vbr ? (d.mp3VbrQuality <= 0 ? 4 : d.mp3VbrQuality <= 2 ? 5 : 6)
                                 : (d.mp3Bitrate >= 320 ? 3 : d.mp3Bitrate >= 256 ? 2 : d.mp3Bitrate >= 192 ? 1 : 0)) + 1);
    aac.setSelectedId ((d.aacBitrate >= 320 ? 3 : d.aacBitrate >= 256 ? 2 : d.aacBitrate >= 192 ? 1 : 0) + 1);
    auto update = [&format, &bits, &mp3, &aac, &dither]
    {
        const int f = format.getSelectedId() - 1;
        const bool pcm = f <= 2;
        bits.setEnabled (pcm);
        if (f == 2 && bits.getSelectedId() == 3) bits.setSelectedId (2);   // FLAC: up to 24-bit
        // 32-bit float only for WAV and AIFF (the choice list is rebuilt with it on or off)
        const int chosen = bits.getSelectedId();
        bits.clear();
        bits.addItem ("16-bit", 1);
        bits.addItem ("24-bit", 2);
        bits.addItem ("32-bit float", 3, f == 0 || f == 1);
        bits.setSelectedId (chosen);
        mp3.setEnabled (f == 3);
        aac.setEnabled (f == 4);
        dither.setEnabled (pcm && bits.getSelectedId() - 1 < 2);
    };
    format.onChange = update;
    bits.onChange = update;
    update();
    p->addOkCancel ("Choose File...");
    show (std::move (p), "Save As", [onOk, &dither] (QuestionPanel& w, int result)
    {
        if (result != 1) return;
        SaveOptions o;
        o.kind = (FileKind) std::max (0, w.indexOf ("format"));
        const int b = w.indexOf ("bits");
        o.bitsPerSample = b == 2 ? 32 : b == 1 ? 24 : 16;
        if (o.kind == FileKind::flac) o.bitsPerSample = std::min (24, o.bitsPerSample);
        o.dither = dither.getToggleState();
        const int m = w.indexOf ("mp3");
        o.mp3Vbr = m >= 4;
        o.mp3Bitrate = m == 0 ? 128 : m == 1 ? 192 : m == 2 ? 256 : 320;
        o.mp3VbrQuality = m == 4 ? 0 : m == 5 ? 2 : 5;
        const int a = w.indexOf ("aac");
        o.aacBitrate = a == 0 ? 128 : a == 1 ? 192 : a == 2 ? 256 : 320;
        onOk (o);
    });
}

void askTwo (const std::string& title, const std::string& message, const std::string& ok, std::function<void()> onOk)
{
    auto p = std::make_unique<QuestionPanel> (title, message);
    p->addOkCancel (ok);
    show (std::move (p), title, [onOk] (QuestionPanel&, int r) { if (r == 1 && onOk) onOk(); });
}

std::unique_ptr<ui::Component> makeTwoPanel (const std::string& title, const std::string& message, const std::string& ok)
{
    auto p = std::make_unique<QuestionPanel> (title, message);
    p->addOkCancel (ok);
    p->layout();
    return p;
}

std::unique_ptr<ui::Component> makeQuestionPanel (const std::string& title, const std::string& message, const std::string& first,
                                                  const std::string& second, std::string* describeKeys)
{
    auto p = questionPanel (title, message, first, second);
    p->layout();
    if (describeKeys != nullptr) *describeKeys = p->describeKeys();
    return p;
}

void askThree (const std::string& title, const std::string& message, const std::string& first,
               const std::string& second, std::function<void (int)> onAnswer)
{
    show (questionPanel (title, message, first, second), title, [onAnswer] (QuestionPanel&, int r) { if (onAnswer) onAnswer (r); });
}

// ------------------------------------------------------------------------------------------------ output device
namespace
{
// 0.30.0: Wuv's own window (with "System Output", and no "Unknown" devices)
class OutputDevicePanel : public ui::Component
{
public:
    explicit OutputDevicePanel (OutputDevice& o) : output (o)
    {
        note.setText ("Where Wuv plays the sound. System Output follows the Mac's own setting (System Settings > Sound), "
                      "as other apps do. Your choice is kept for next time.");
        note.setColour (colours::muted);
        note.setFont (uiFont (12.5f));
        note.setJustification (ui::Align::topLeft);
        note.setWrapping (true);
        addAndMakeVisible (note);
        for (auto* l : { &deviceLabel, &channelsLabel, &rateLabel, &bufferLabel })
        {
            l->setFont (uiFont (13.0f));
            l->setJustification (ui::Align::right);
            addAndMakeVisible (*l);
        }
        for (auto* c : { &device, &channels, &rate, &buffer }) addAndMakeVisible (*c);
        addAndMakeVisible (test);
        device.onChange = [this]
        {
            if (filling) return;
            if (device.getSelectedId() == systemId) output.useSystem();
            else output.useDevice (device.getText());
        };
        channels.onChange = [this] { if (! filling) output.useChannels ((channels.getSelectedId() - 1) * 2); };
        rate.onChange = [this] { if (! filling) output.useRate ((double) rate.getSelectedId()); };   // (each rate's id is the rate)
        buffer.onChange = [this] { if (! filling) output.useBufferSize (buffer.getSelectedId()); };
        test.onClick = [this] { output.playTestSound(); };
        test.setTooltip ("Plays a short tone on the chosen output");
        output.onChange = [this] { fill(); };
        fill();
        setSize (500, 10 + 46 + 4 * 34 + 10);
    }
    ~OutputDevicePanel() override
    {
        output.onChange = nullptr;
        output.save();
    }
    void paint (ui::Painter& g) override { ui::paintChassis (g, getLocalBox(), 0.0f); }   // 1.1.0: the owner's frame
    void resized() override
    {
        auto r = getLocalBox().reduced (14, 10);
        note.setBounds (r.removeFromTop (46));
        auto row = [&] (ui::Label& l, ui::Component& c, ui::Component* extra)
        {
            auto line = r.removeFromTop (34).withSizeKeepingCentre (r.getWidth(), 26);
            l.setBounds (line.removeFromLeft (110));
            line.removeFromLeft (8);
            if (extra != nullptr) { extra->setBounds (line.removeFromRight (70)); line.removeFromRight (8); }
            c.setBounds (line);
        };
        row (deviceLabel, device, &test);
        row (channelsLabel, channels, nullptr);
        row (rateLabel, rate, nullptr);
        row (bufferLabel, buffer, nullptr);
    }
private:
    OutputDevice& output;
    ui::Label note, deviceLabel { "Output" }, channelsLabel { "Channels" }, rateLabel { "Sample rate" }, bufferLabel { "Buffer size" };
    ui::ComboBox device, channels, rate, buffer;
    ui::TextButton test { "Test" };
    bool filling = false;
    static constexpr int systemId = 1;

    void fill()
    {
        filling = true;
        fillLists();
        filling = false;
    }
    void fillLists()
    {
        const int outs = output.outputCount();
        const auto current = outs > 0 ? output.currentName() : std::string();
        device.clear();
        const auto sys = output.systemDeviceName();
        device.addItem ("System Output" + (! sys.empty() ? " (now " + sys + ")" : std::string()), systemId);
        device.addSeparator();
        const auto names = output.deviceNames();
        for (size_t i = 0; i < names.size(); ++i) device.addItem (names[i], 2 + (int) i);
        const auto found = std::find (names.begin(), names.end(), current);
        device.setSelectedId (output.followsSystem() || found == names.end() ? systemId : 2 + (int) (found - names.begin()));

        channels.clear();
        rate.clear();
        buffer.clear();
        if (outs == 0) { channels.setTextWhenNothingSelected ("no output"); return; }
        for (int p = 0; p * 2 < outs; ++p)
            channels.addItem (p * 2 + 1 < outs ? "Outputs " + std::to_string (p * 2 + 1) + " + " + std::to_string (p * 2 + 2)
                                               : "Output " + std::to_string (p * 2 + 1), p + 1);
        channels.setSelectedId (output.firstChannel() / 2 + 1);
        channels.setEnabled (! output.followsSystem());   // System Output: outputs 1 + 2, as other apps
        for (auto r : output.sampleRates())
            rate.addItem (std::to_string (r) + " Hz", r);
        rate.setSelectedId (output.currentRate());
        for (auto b : output.bufferSizes())
            buffer.addItem (std::to_string (b) + " samples (" + text::fixed (1000.0 * b / std::max (1, output.currentRate()), 1) + " ms)", b);
        buffer.setSelectedId (output.currentBufferSize());
    }
};
} // namespace

std::unique_ptr<ui::Component> makeOutputDevicePanel (OutputDevice& o)
{
    return std::make_unique<OutputDevicePanel> (o);
}

void showOutputDevice (OutputDevice& o)
{
    auto open = std::make_unique<OpenWindow>();
    auto* raw = open.get();
    open->content = makeOutputDevicePanel (o);
    ui::WindowSpec spec;
    spec.title = "Output Device";
    spec.width = open->content->getWidth();
    spec.height = open->content->getHeight();
    spec.modal = true;
    spec.background = colours::window;
    open->window = std::make_unique<ui::Window> (*open->content, spec);
    auto closed = std::make_shared<bool> (false);
    auto closeIt = [raw, closed]
    {
        if (*closed) return;
        *closed = true;
        raw->window->setVisible (false);
        destroyLater (raw);   // (the panel saves the choice as it goes)
    };
    open->window->onClose = closeIt;
    open->window->onUnhandledKey = [closeIt] (const ui::Key& k)   // Escape closes it
    {
        if (k.key != ui::Key::escape) return false;
        closeIt();
        return true;
    };
    open->window->centre();
    open->window->setVisible (true);
    openWindows().push_back (std::move (open));
}
} // namespace wuv::dialogs
