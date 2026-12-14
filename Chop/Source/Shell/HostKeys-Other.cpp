#include "HostKeys.h"

namespace sc
{
struct HostKeys::Impl
{
};

HostKeys::HostKeys (eacp::Graphics::View&) {}
HostKeys::~HostKeys() = default;

bool HostKeys::pass (const eacp::Graphics::KeyEvent&) { return false; }
} // namespace sc
