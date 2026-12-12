#pragma once
// The small windows that ask for a value or show a result. All are asynchronous: the callback runs on OK.
#include "Core/Generate.h"
#include "Kit/Widgets.h"
#include "Kit/Window.h"
#include <filesystem>
#include <memory>
#include <string>
#include "Audio/OutputDevice.h"
#include "Core/FileIO.h"

namespace wuv::dialogs
{
void showMessage (const std::string& title, const std::string& message);
// A number typed by the user (e.g. dB, seconds); `suffix` is shown after the label
void askNumber (const std::string& title, const std::string& message, const std::string& label,
                double initial, std::function<void (double)> onOk);
// Normalize: to a peak level (dBFS), a loudness (LUFS) or an RMS level (dB), or a ready target (podcast, audiobook
// ACX, streaming, broadcast); shows the current values. mode: 0 peak, 1 loudness, 2 RMS
void askNormalize (const std::string& currentInfo, int mode, float target, std::function<void (int mode, float target)> onOk);
// Resample to a new rate
void askResample (double currentRate, std::function<void (double)> onOk);
// Time Stretch / Change Speed: mode 0 = stretch (keeps the pitch), 1 = speed (pitch follows); percent = new length
void askStretch (const std::string& currentInfo, int mode, double percent, std::function<void (int mode, double percent)> onOk);
// Save As / Export: the format and its settings (then the file is chosen)
void askSaveOptions (const SaveOptions& defaults, double sampleRate, int channels, std::function<void (SaveOptions)> onOk);
// 0.26.0 (the owner): saving a new recording - its file name, and the folder it goes into (Change... picks another).
// onOk gets the name (made legal, without the extension) and the folder.
void askRecordingName (const std::string& name, const std::string& extension, const std::filesystem::path& folder,
                       std::function<void (std::string name, std::filesystem::path folder)> onOk);
// the same window's content, not shown (for --snapshot)
std::unique_ptr<ui::Component> makeRecordingNamePanel (const std::string& name, const std::string& extension, const std::filesystem::path& folder);
// 0.29.0 (the owner): where Wuv plays the sound - System Output (follows macOS, 0.30.0) or a device and a stereo
// pair of its outputs; the sample rate and buffer. Changes apply at once and are kept when the window closes.
void showOutputDevice (OutputDevice&);
// the window's content, not shown (for --snapshot)
std::unique_ptr<ui::Component> makeOutputDevicePanel (OutputDevice&);
// Generate: a tone, noise or a sweep; seconds = the selection's length when replacing it
void askGenerate (const GenerateOptions& defaults, const std::string& where, bool lengthFixed, std::function<void (GenerateOptions)> onOk);
// Paste Mix: the clipboard's level and the existing audio's level (dB)
void askPasteMix (float clipDb, float existingDb, std::function<void (float clipDb, float existingDb)> onOk);
// A line of text (a marker's name)
void askText (const std::string& title, const std::string& message, const std::string& label, const std::string& initial,
              std::function<void (std::string)> onOk);
// Three answers: 1 = first, 2 = second, 0 = cancel
// A question with one answer and Cancel (0.32.0); onOk runs on the answer
void askTwo (const std::string& title, const std::string& message, const std::string& ok, std::function<void()> onOk);
// askTwo's window content, not shown (for --snapshot, 1.0.13)
std::unique_ptr<ui::Component> makeTwoPanel (const std::string& title, const std::string& message, const std::string& ok);
// askThree's window content, not shown (for --snapshot --dialog-keys); `describeKeys` (if given) gets which key presses
// which button, e.g. "s -> Save, d -> Don't Save, c -> Cancel"
std::unique_ptr<ui::Component> makeQuestionPanel (const std::string& title, const std::string& message, const std::string& first,
                                       const std::string& second, std::string* describeKeys = nullptr);
void askThree (const std::string& title, const std::string& message, const std::string& first,
               const std::string& second, std::function<void (int)> onAnswer);
} // namespace wuv::dialogs
