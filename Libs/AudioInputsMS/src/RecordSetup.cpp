#include "AudioInputsMS/RecordSetup.h"
#include "Text.h"
#include <algorithm>
#include <cmath>
#include <ctime>
#include <system_error>

namespace audioinputs::ms
{
namespace
{
    // "Input 33", "In 3", "Ch 3", "3": a name that only numbers the channel says nothing worth showing
    bool generic (const std::string& name, int number)
    {
        auto s = text::lower (text::trim (name));
        if (s.empty())
            return true;
        const auto num = std::to_string (number);
        if (! text::endsWith (s, num))
            return false;
        s = text::trimEnd (text::trim (s.substr (0, s.size() - num.size())), " #-_.");
        return s.empty() || s == "input" || s == "in" || s == "ch" || s == "channel" || s == "analog" || s == "analogue";
    }
}

std::vector<ChannelOption> channelOptions (const std::vector<std::string>& names)
{
    std::vector<ChannelOption> out;
    const int n = (int) names.size();
    for (int bank = 0; bank * bankSize < n; ++bank)
    {
        const int from = bank * bankSize, to = std::min (n, from + bankSize);
        for (int c = from; c < to; ++c)
            out.push_back ({ generic (names[(size_t) c], c + 1) ? "Input " + std::to_string (c + 1)
                                                                : std::to_string (c + 1) + ": " + text::trim (names[(size_t) c]),
                             { c }, bank });
        for (int c = from; c + 1 < to; c += 2)
        {
            auto t = "Inputs " + std::to_string (c + 1) + "+" + std::to_string (c + 2) + " (stereo)";
            if (! generic (names[(size_t) c], c + 1) || ! generic (names[(size_t) c + 1], c + 2))
                t += ": " + text::trim (names[(size_t) c]) + " / " + text::trim (names[(size_t) c + 1]);
            out.push_back ({ t, { c, c + 1 }, bank });
        }
    }
    return out;
}

int findOption (const std::vector<ChannelOption>& options, const std::vector<int>& channels)
{
    for (size_t i = 0; i < options.size(); ++i)
        if (options[i].channels == channels)
            return (int) i;
    return -1;
}

std::string channelsText (const std::vector<int>& channels)
{
    std::string s;
    for (int c : channels)
        s += (s.empty() ? "" : "+") + std::to_string (c + 1);
    return s;
}

std::vector<int> channelsFrom (const std::string& t)
{
    std::vector<int> out;
    for (const auto& piece : text::split (t, '+'))
    {
        const int v = std::atoi (text::trim (piece).c_str());
        if (v > 0)
            out.push_back (v - 1);
    }
    return out;
}

Format chooseFormat (const std::vector<double>& rates, int deviceBits)
{
    Format f;
    if (! rates.empty() && std::find (rates.begin(), rates.end(), defaultRate) == rates.end())
        f.rate = *std::max_element (rates.begin(), rates.end());   // can't do 48 kHz: its best
    f.bits = deviceBits > 0 && deviceBits < defaultBits ? deviceBits : defaultBits;
    return f;
}

int chooseBits (int wantedBits, int deviceBits)
{
    return wantedBits == 16 || wantedBits == 24 || wantedBits == 32 ? wantedBits : chooseFormat ({}, deviceBits).bits;
}

std::string formatText (const Format& f, int channels)
{
    const auto khz = f.rate / 1000.0;
    char rate[32];
    if (std::abs (khz - std::round (khz)) < 1.0e-9) std::snprintf (rate, sizeof (rate), "%d", (int) std::round (khz));
    else std::snprintf (rate, sizeof (rate), "%.1f", khz);
    return std::string (rate) + " kHz, " + std::to_string (f.bits) + (f.bits == 32 ? "-bit float, " : "-bit, ")
         + (channels == 1 ? "mono" : channels == 2 ? "stereo" : std::to_string (channels) + " channels");
}

std::string recordingName (std::chrono::system_clock::time_point t)
{
    const std::time_t secs = std::chrono::system_clock::to_time_t (t);
    std::tm local {};
#if defined (_WIN32)
    localtime_s (&local, &secs);
#else
    localtime_r (&secs, &local);
#endif
    char buf[64];
    std::strftime (buf, sizeof (buf), "Recording %Y-%m-%d %H.%M.%S", &local);
    return buf;
}

std::string safeName (const std::string& name)
{
    auto s = text::trim (name);
    if (text::endsWith (text::lower (s), ".wav"))
        s = text::trim (s.substr (0, s.size() - 4));
    std::string out;
    for (unsigned char ch : s)
        out += (ch == '/' || ch == ':') ? '-' : ch < 32 ? ' ' : (char) ch;
    out = text::trim (text::trimStart (out, "."));
    return out.empty() ? recordingName (std::chrono::system_clock::now()) : out;
}

std::filesystem::path uniqueFile (const std::filesystem::path& folder, const std::string& name)
{
    std::error_code ec;
    auto f = folder / (name + ".wav");
    for (int k = 2; std::filesystem::exists (f, ec); ++k)
        f = folder / (name + " " + std::to_string (k) + ".wav");
    return f;
}
} // namespace audioinputs::ms
