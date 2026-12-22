// 1.2.1: Produce's bass gets presence (HiMID); the bass EQ's frequency knobs and every CUTOFF knob show their value as the caption.

#include "../Support/Helpers.h"
#include "../Support/TestKit.h"
#include "../../Source/Presets.h"
#include "../../Source/Window/JungWindow.h"
#include "../../Source/Window/Kit/Snapshot.h"

using namespace jungtest;

namespace
{
struct Release121Suite final : Suite
{
    Release121Suite() : Suite ("1.2.1: Produce's presence; frequency and cutoff knobs show their value", "R19") {}

    void run() override
    {
#if JUNG_LOCAL_PRESETS
        section ("Produce: HiMID +4 dB at 1.1 kHz; the other presets on its bass kit keep theirs");
        {
            TestJung p;
            p.engine.selectProgram (jung::presetIndex ("Produce"));
            near (p.get (jung::id::bass::hiMidGain), 4.0f, 0.05f);
            near (p.get (jung::id::bass::hiMidFreq), 1100.0f, 2.0f);
            near (p.get (jung::id::bass::level), -14.0f, 0.05f);
            check (! p.engine.isBassKitEdited(), "not (edited): the preset's own bass settings");
            for (const char* other : { "Pushy", "Fretless Fusion" })
            {
                p.engine.selectProgram (jung::presetIndex (other));
                near (p.get (jung::id::bass::hiMidGain), 0.0f, 0.05f, other);
            }
        }
#endif

        section ("The bass EQ's FREQ knobs and both CUTOFF knobs: the caption is the value, kept up to date");
        {
            TestJung p;
            p.setLayout (false);
            p.engine.selectProgram (jung::presetIndex ("Fretless Fusion"));
            p.set (jung::id::bass::hiMidFreq, 1100.0f);
            jung::kit::setDesignScale (1.0f);
            jung::window::Edits edits;
            jung::window::JungWindow w (p.engine, edits);
            w.setBounds (jung::kit::Box { 0, 0, 1280, 728 });
            w.refreshNow();
            w.selectVoice (jung::numVoices);
            auto& bass = w.getBassPanel();
            same (bass.getHiMidFreq().captionText(), std::string ("1.10 kHz"));
            same (bass.getMidFreq().captionText(), std::string ("300 Hz"));
            check (jung::text::contains (bass.getLowFreq().captionText(), "Hz"), bass.getLowFreq().captionText());
            check (jung::text::contains (bass.getCutoff().captionText(), "Hz"), bass.getCutoff().captionText());
            same (bass.getResonance().captionText(), std::string ("RESO"), "other knobs keep their caption");
            const auto before = bass.getMidFreq().captionText();
            p.set (jung::id::bass::midFreq, 800.0f);
            w.refreshNow();
            check (bass.getMidFreq().captionText() != before, "follows the parameter: " + bass.getMidFreq().captionText());
            auto& voice = w.getVoicePanel (0);
            check (jung::text::contains (voice.getCutoff().captionText(), "Hz"), voice.getCutoff().captionText());
            same (voice.getSampleLp().captionText(), std::string ("LO-PASS"), "the sample's LO-PASS keeps its name");
            if (! outputFolder().empty())
                check (jung::kit::snapshot (w, outputFolder() / "bass_eq_captions.png", 2.0f), "bass_eq_captions.png");
            w.selectVoice (1);
            if (! outputFolder().empty())
                check (jung::kit::snapshot (w, outputFolder() / "voice_cutoff_caption.png", 2.0f), "voice_cutoff_caption.png");
        }
    }
};

Release121Suite release121Suite;
} // namespace
