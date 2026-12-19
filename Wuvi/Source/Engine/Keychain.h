#pragma once
// Stream keys in the Mac's Keychain (2026-12-18): a stream key is a password to the user's channel, so it's never in a
// project or preset file. One item per preset ("Wuvi stream key", the preset's id).
//
// Reading a key can make macOS ask the user (and wait for the answer): without Apple's paid signing it ties the
// permission to the exact build, so each new version asks once (the owner, 2026-12-18: asked after every build, as the
// dialog read it on opening). So: readable only when a stream starts, and once a run; whether there is one and its last
// characters are read without the key itself, which never asks.
#include <string>

namespace wuvi::keychain
{
struct Saved { bool there = false; std::string end; };                         // end: its last 4 characters ("": not known)
Saved savedKey (const std::string& presetId);                                  // never asks
std::string streamKey (const std::string& presetId);                          // "" if none, or not allowed; may ask
bool setStreamKey (const std::string& presetId, const std::string& key);       // "" removes it
void useMemoryOnly();   // (snapshots and checks: the user's Keychain is never touched)
} // namespace wuvi::keychain
