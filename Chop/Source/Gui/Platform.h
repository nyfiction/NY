// What the window asks of the platform it runs on (2.10.0, for Chop on the web): on the Mac (the AU and the app) eacp's
// own answers; the web shell (Source/Web) replaces them with the browser's. Set once, before a window is made.
#pragma once

#include <filesystem>
#include <functional>
#include <optional>
#include <string>

namespace sc::gui
{
struct Platform
{
    // run on the window's thread, from any thread (eacp's callAsync on the Mac; on the web it is one-thread, so the
    // shell hands a worker's call to the page first)
    std::function<void (std::function<void()>)> toPage;
    // choose a recording to open, answering later (the Mac's dialog answers at once; the page's file input later)
    std::function<void (std::function<void (const std::filesystem::path&)>)> chooseAudioFile;
    // choose a folder (Write's and the Record panel's Change...); false: there are none to choose (the web: hidden)
    bool canChooseFolders = true;
    // show a written file or folder: Finder on the Mac; the web downloads the folder as a zip
    std::function<void (const std::filesystem::path&)> reveal;
#if defined (_WIN32)
    std::string revealLabel = "Show in Explorer";
#else
    std::string revealLabel = "Show in Finder";
#endif
    // the Record panel's Auto Detect (scanning every interface's inputs): not on the web (one microphone, the owner)
    bool canAutoDetect = true;
    // Write (the owner, for the web: "Write ... doesn't mean a preset, it means writing the files to a local folder (ask
    // which), in the same way the mac version writes to Downloads"): where the written folder ends up. Unset (the Mac):
    // it is already there. Set (the web): the folder written in the browser's storage is handed over - the page saves
    // it as one zip where the owner chooses (the owner) - and answers where it went: the zip's name, "" (not chosen),
    // "!gesture" (the browser wants a click first), "!zip" (no folder choosing in this browser: downloaded), or
    // "!error:<why>".
    std::function<void (const std::filesystem::path&, std::function<void (const std::string&)>)> deliverWritten;
    bool writeMakesPresets = true;     // the Write sheet's preset name (the web: none)
    std::string writeLocationText;     // the Write sheet's "where" line in place of "New folders go in: <folder>"
    // 2.19.1 (the owner, for the web page): open a link in a new browser tab. Set (the web): the empty window shows
    // PLAYING (how to play) and links frames at its foot. Unset (the Mac): neither.
    std::function<void (const std::string&)> openLink;
    // open a web address: the default browser (eacp's); the web: a new tab. The credits' links (About)
    std::function<void (const std::string&)> openWebPage;
    // 2.21.1, the web: move the page down by so many points (a browser window lower than Chop's least height scrolls)
    std::function<void (float)> scrollPage;
    // About's line on the licences: the Mac's and Windows' are in the download; the web's file sits beside the page,
    // so there the line names it and a click opens it (openLink)
    std::string licencesNote = "Their licences: \xe2\x80\x9c" "Credits and Licenses.txt\xe2\x80\x9d, in the download.";
    std::string licencesUrl;
};

Platform& platform();
void onPage (std::function<void()>);   // platform().toPage, else eacp's callAsync
} // namespace sc::gui
