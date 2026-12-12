// UiProbe (not shipped): checks that eacp's component UI draws headless into a PNG inside Wuv's build - the base
// the window's move off JUCE stands on (0.45.0). Usage: WuvUiProbe <out.png>
#include <eacp/UI/UI.h>
#include <iostream>

using namespace eacp;

struct Probe final : UI::Component
{
    UI::Label label { "Wuv on eacp: \xd7\xa9\xd7\x9c\xd7\x95\xd7\x9d \xe2\x9c\x93 -12 dB" };
    UI::Button button { "Apply" };
    Probe() { addChildren ({ label, button }); }
    void paint (UI::Graphics& g) override
    {
        g.fillAll (UI::Color { 0.086f, 0.094f, 0.11f, 1.f });
        g.setColour (UI::Color { 0.18f, 0.75f, 0.64f, 1.f });
        for (int i = 0; i < 200; ++i)   // a waveform-like column of lines
        {
            const float x = 20.f + (float) i * 2.f, h = 40.f * std::abs (std::sin ((float) i * 0.11f));
            g.drawLine ({ x, 150.f - h }, { x, 150.f + h }, 1.f);
        }
        g.setColour (UI::Color { 0.85f, 0.25f, 0.25f, 1.f });
        g.fillRoundedRect ({ 460.f, 110.f, 90.f, 40.f }, 8.f);
        g.setColour (UI::Color::white());
        g.drawText ("Record", { 460.f, 110.f, 90.f, 40.f }, UI::Justification::Centred);
    }
    void resized() override
    {
        label.setBounds ({ 20.f, 20.f, 400.f, 28.f });
        button.setBounds ({ 460.f, 20.f, 90.f, 30.f });
    }
};

int main (int argc, char** argv)
{
    if (argc < 2) { std::cout << "usage: WuvUiProbe <out.png>" << std::endl; return 1; }
    UI::ComponentHost host;
    Probe probe;
    host.setFontPointSize (13.f);
    host.setRootComponent (probe);
    host.setBounds ({ 0.f, 0.f, 600.f, 220.f });
    host.resized();
    host.renderToImage (2.f);
    auto image = host.renderToImage (2.f);
    if (! image.isValid()) { std::cout << "no image" << std::endl; return 2; }
    image.save (FilePath (argv[1]));
    std::cout << "wrote " << argv[1] << std::endl;
    return 0;
}
