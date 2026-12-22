// SUGGEST EQ (0.116.0; 1.1.0 on eacp): the bass tone check (Source/ToneCheck.h, ToneCore) from the bass panel's EQ
// section. Jung listens to a copy of the current state in the background ("Listening..."), then shows what it found, the
// proposed LOW / LoMID / HiMID / CUTOFF next to the current values, the reasons, and the sample's own issues (things the
// EQ can't fix). Apply sets the proposed values (the bass kit then reads "(edited)"); Cancel (or Escape, or the
// backdrop) changes nothing. Shown over the whole window, like IMPORT SAMPLES.

#pragma once

#include "../ToneCheck.h"
#include "Controls.h"

#include <atomic>
#include <memory>
#include <thread>

namespace jung::window
{
class TonePanel final : public kit::Component, private kit::Timer
{
public:
    explicit TonePanel (Context&);
    ~TonePanel() override;

    void paint (Painter&) override;
    void resized() override;
    void mouseDown (const kit::Mouse&) override;
    bool keyPressed (const kit::Key&) override;

    void open();    // shows the panel and starts listening
    void close();   // = Cancel

    // For tests: listens on the calling (message) thread, then the report is shown.
    void runNow();
    bool hasReport() const { return report != nullptr; }
    const tone::Report* getReport() const { return report.get(); }
    std::string getDetailText() const;
    std::string getVerdictText() const;   // 0.117.0: the big summary under the title
    kit::TextButton& getApplyButton() { return applyButton; }
    void apply();   // = Apply

    std::function<void()> onApplied;   // the window refreshes the bass panel

private:
    struct TextView;   // the scrolling, read-only text of WHAT JUNG HEARD
    Context& context;
    enum class Stage { listening, ready, failed } stage = Stage::listening;
    std::unique_ptr<tone::Listener> listener;
    std::unique_ptr<tone::Report> report;
    std::thread worker;
    std::atomic<bool> stopping { false };
    int generation = 0;
    int dots = 0;

    kit::TextButton applyButton { "Apply" }, cancelButton { "Cancel" };
    std::unique_ptr<TextView> detailText;
    kit::Watch watch;

    Box box() const;
    Box tableArea() const;    // the PROPOSAL section (the four cards)
    Box textArea() const;     // the WHAT JUNG HEARD section
    Box verdictArea() const;
    enum class Verdict { none, synth, fine, minor, major };
    Verdict verdict() const;
    void paintCard (Painter&, Box, const char* name, float nowGain, float nowHz, float toGain, float toHz,
                    const std::string& nowText, const std::string& toText, bool cutoff) const;
    void show (std::unique_ptr<tone::Report>);
    void stopWorker();
    void timerCallback() override;
};
} // namespace jung::window
