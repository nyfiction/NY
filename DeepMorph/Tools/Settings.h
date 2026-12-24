#pragma once
#include "EffectsCore/CycleShaper.h"
#include <cstdlib>
#include <string>
inline bool setByName (fx::cycleshaper::Settings& s, const std::string& t)
{
    const auto q = t.find ('=');
    if (q == std::string::npos) return false;
    const auto n = t.substr (0, q);
    const float x = (float) std::atof (t.c_str() + q + 1);
    struct F { const char* n; float fx::cycleshaper::Settings::* p; };
    static const F fs[] { { "gate", &fx::cycleshaper::Settings::gate }, { "width", &fx::cycleshaper::Settings::width }, { "dynamics", &fx::cycleshaper::Settings::dynamics }, { "consonants", &fx::cycleshaper::Settings::consonants },
        { "stretch", &fx::cycleshaper::Settings::stretch }, { "howmuch", &fx::cycleshaper::Settings::howMuch }, { "cutoff", &fx::cycleshaper::Settings::cutoff }, { "emphasis", &fx::cycleshaper::Settings::emphasis }, { "follow", &fx::cycleshaper::Settings::follow },
        { "open", &fx::cycleshaper::Settings::open }, { "attack", &fx::cycleshaper::Settings::attack }, { "decay", &fx::cycleshaper::Settings::decay }, { "sustain", &fx::cycleshaper::Settings::sustain },
        { "release", &fx::cycleshaper::Settings::release }, { "touch", &fx::cycleshaper::Settings::touch }, { "mix", &fx::cycleshaper::Settings::mix }, { "output", &fx::cycleshaper::Settings::output } };
    for (auto& f : fs) if (n == f.n) { s.*f.p = x; return true; }
    for (auto& f : { F { "lforate", &fx::cycleshaper::Settings::lfoRate }, { "lfodelay", &fx::cycleshaper::Settings::lfoDelay }, { "lfoamount", &fx::cycleshaper::Settings::lfoAmount } }) if (n == f.n) { s.*f.p = x; return true; }
    if (n == "lfoshape") { s.lfoShape = (int) x; return true; }
    if (n == "lfowidth1") { s.lfoWidth1 = (int) x; return true; }
    if (n == "lfowidth2") { s.lfoWidth2 = (int) x; return true; }
    if (n == "lfophase2") { s.lfoPhase2 = (int) x; return true; }
    if (n == "width2") { s.width2 = x; return true; }
    if (n == "phase") { s.phase = x; return true; }
    if (n == "stretch2") { s.stretch2 = x; return true; }
    if (n == "howmuch2") { s.howMuch2 = x; return true; }
    if (n == "balance") { s.balance = x; return true; }
    if (n == "shape2") { s.shape2 = (int) x; return true; }
    if (n == "every2") { s.every2 = (int) x; return true; }
    if (n == "listen") { s.listen = (int) x; return true; }
    if (n == "shape") { s.shape = (int) x; return true; }
    if (n == "every") { s.every = (int) x; return true; }
    return false;
}
