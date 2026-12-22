// IMPORT SAMPLES (0.93.0; 1.1.0 on eacp): a bass recording (one WAV of many notes, like the owner's "... Samples.wav"
// files) dragged in (or chosen), analysed by SampleCore exactly as the owner's Sample Cutter does, auditioned from the
// keyboard, then saved as a user sample (one WAV with its zones, in Jung's User Samples folder) and a new user BASS KIT,
// applied.
//
// Shown over the whole window like the preset key panel. While a recording is loaded its zones play on the bass and
// every MIDI key auditions them (an octave below the key, as the sample editor); the patterns' bass rests. Cancel (or
// Escape, or the backdrop) puts the bass back as it was; nothing is written until Import.

#pragma once

#include "../Samples/Importer.h"
#include "Controls.h"

#include <atomic>
#include <filesystem>
#include <memory>
#include <thread>

namespace jung::window
{
class ImportPanel final : public kit::Component, public eacp::UI::FileDropTarget, private kit::Timer
{
public:
    explicit ImportPanel (Context&);
    ~ImportPanel() override;

    void paint (Painter&) override;
    void resized() override;
    void mouseDown (const kit::Mouse&) override;
    bool keyPressed (const kit::Key&) override;

    // Files dragged in from the Finder (one WAV / AIFF / FLAC, or a Sample Cutter zone file)
    bool isInterestedInFileDrop (const eacp::Vector<std::string>& files) override;
    void fileDragEnter (const eacp::Vector<std::string>&, eacp::UI::Point) override { dragging = true; repaint(); }
    void fileDragExit (const eacp::Vector<std::string>&) override { dragging = false; repaint(); }
    void filesDropped (const eacp::Vector<std::string>& files, eacp::UI::Point) override;

    void open();
    void close();   // = Cancel

    // Starts analysing a file on a background thread (the drop / the chooser).
    void load (const std::filesystem::path&);

    // For tests: the same, synchronously; then Import.
    bool loadNow (const std::filesystem::path&, std::string& error);
    bool importNow (const std::string& name, std::string& id, std::string& error);
    std::string getSummaryText() const;
    bool hasRecording() const { return recording != nullptr; }
    kit::TextButton& getImportButton() { return importButton; }

    std::function<void (const std::string& message, bool ok)> onImported;   // the window shows the result
    std::function<void()> onBassChanged;   // the preview started / ended, or a bass kit was made: the window refreshes

private:
    struct TextView;   // the scrolling, read-only summary

    Context& context;
    enum class Stage { empty, analysing, ready, failed } stage = Stage::empty;
    std::filesystem::path file;
    std::unique_ptr<importer::BassRecording> recording;
    std::string error;
    bool dragging = false;
    std::atomic<float> progress { 0.0f };
    std::atomic<bool> cancel { false };
    std::thread worker;
    int generation = 0;

    kit::TextButton chooseButton { "Choose file..." }, importButton { "Import" }, cancelButton { "Cancel" };
    kit::Label nameLabel { "NAME" };
    kit::TextField nameEditor;
    std::unique_ptr<TextView> detailText;
    kit::Watch watch;

    Box box() const;
    Box dropArea() const;
    void showResult (std::unique_ptr<importer::BassRecording>, const std::string& error);
    void stopWorker();
    void updateControls();
    void doImport();
    void timerCallback() override { repaint(); }   // the percentage while analysing
};
} // namespace jung::window
