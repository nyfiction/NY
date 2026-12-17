#include <HostKeys/HostKeys.h>

#include <MakeASound/Plugin/MakeASoundPlugin.h>
#include <eacp/Graphics/View/View.h>

namespace ny
{
struct HostKeys::Impl
{
};

HostKeys::HostKeys (eacp::Graphics::View&) {}
HostKeys::~HostKeys() = default;

bool HostKeys::pass (const eacp::Graphics::KeyEvent&) { return false; }

void HostKeys::handOn (const eacp::Graphics::KeyEvent& key, MakeASound::Editor* editor, eacp::Graphics::View& panel)
{
    if (! (editor != nullptr && editor->forwardUnhandledKey (key)))
        panel.passKeyOn();
}
} // namespace ny
