#pragma once
// The shot's sources, narrow (the owner's design): a Mute switch (the owner, 2026-12-15: a picture leaves the shot,
// as its layer's Hide; a sound is muted, as the mixer's M), VIDEO / AUDIO / TEXT, the name, an Edit button (its dialog holds
// the details; a text: edits it in place) and a remove button. "+ Video" and "+ Audio" offer what there is to
// capture; "+ Text" adds a title.
#include "App.h"

namespace wuvi
{
class SourcesPanel : public ui::Component
{
public:
    explicit SourcesPanel (App&);
    void refresh();
    void paint (ui::Painter&) override;
    void resized() override;
    void mouseDown (const ui::Mouse&) override;
    void mouseWheelMove (const ui::Mouse&) override;
    bool wantsWheel() const override { return true; }
    static constexpr float width = 330;   // (400 until 2026-12-14: the Look panel took 70 for its knobs)
private:
    struct Row { std::string id; bool video; bool text = false; bool muted = false; std::string name; ui::Box box, mute, edit, remove; };
    std::vector<Row> rows() const;
    void addVideo();
    void addAudio();
    void addVideoSource (VideoKind, const Choice&);
    void addAudioSource (AudioSource);
    void addText();
    void remove (const std::string& id);
    void toggleMute (const std::string& id);
    App& app;
    ui::TextButton plusVideo { "+ Video" }, plusAudio { "+ Audio" }, plusText { "+ Text" };
    float scroll = 0;
};
} // namespace wuvi
