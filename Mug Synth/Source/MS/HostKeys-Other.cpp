// Not macOS (Windows, the web): makeasound's Editor::forwardUnhandledKey hands keys on where a host needs it.
#include "HostKeys.h"

namespace mug::ms
{
struct HostKeys::Impl
{
};

HostKeys::HostKeys (eacp::Graphics::View&) {}
HostKeys::~HostKeys() = default;

bool HostKeys::pass (const eacp::Graphics::KeyEvent&) { return false; }
} // namespace mug::ms
