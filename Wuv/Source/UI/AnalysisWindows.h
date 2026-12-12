#pragma once
// The analysis windows (M6), kept open beside the main window; they follow the active tab and its selection (or
// the whole file):
//   Spectrum: the average spectrum (FFT size and channels to choose), frequency / note / level under the mouse.
//   Loudness: integrated loudness, loudness range, momentary / short-term maximum, true peak, sample peak, RMS,
//             clipping; short-term loudness over time; how it stands against streaming, podcast, broadcast, ACX.
#include "Kit/Widgets.h"
#include "Kit/Window.h"
#include "Core/AudioDocument.h"
#include "Core/Analysis.h"
#include <functional>
#include <memory>
#include <string>

namespace wuv
{
// What the windows look at: the active document (may be null)
using DocumentSource = std::function<AudioDocument*()>;

class SpectrumView : public ui::Component, private ui::Timer
{
public:
    explicit SpectrumView (DocumentSource);
    void paint (ui::Painter&) override;
    void resized() override;
    void mouseMove (const ui::Mouse&) override;
    void mouseExit (const ui::Mouse&) override;
    void refreshNow();   // measure again at once (for --snapshot)

private:
    DocumentSource source;
    ui::ComboBox size, channels;
    ui::Label title;
    std::vector<float> spectrum;
    double rate = 48000.0;
    std::string measuredWhat;
    std::string signature;   // what was measured (to notice changes)
    ui::Point mouse { -1.0f, -1.0f };
    ui::Box graph;
    void timerCallback() override;
    float xForHz (double hz) const;
    double hzForX (float x) const;
    float yForDb (float db) const;
};

class LoudnessView : public ui::Component, private ui::Timer
{
public:
    explicit LoudnessView (DocumentSource);
    void paint (ui::Painter&) override;
    void resized() override;
    void refreshNow();

private:
    DocumentSource source;
    ui::TextButton measure { "Measure" };
    LoudnessReport report;
    bool hasReport = false, tooLongForAuto = false;
    std::string measuredWhat, signature;
    void timerCallback() override;
};

// A window that floats beside the main one, holding one of these views (it owns the view); closing just hides it
class ToolWindow
{
public:
    ToolWindow (const std::string& title, ui::Component* content, int w, int h);
    ~ToolWindow();
    void setVisible (bool);
    bool isVisible();
    void toFront (bool = true);
    ui::Component& getContent() { return *content; }
    ui::Window& window() { return *win; }

private:
    std::unique_ptr<ui::Component> content;
    std::unique_ptr<ui::Window> win;
};
} // namespace wuv
