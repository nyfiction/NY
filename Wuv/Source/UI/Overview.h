#pragma once
// The whole file in a thin strip, the part shown below framed; click or drag to move there.
#include "DocView.h"

namespace wuv
{
class Overview : public ui::Component
{
public:
    explicit Overview (DocView&);
    void paint (ui::Painter&) override;
    void mouseDown (const ui::Mouse&) override;
    void mouseDrag (const ui::Mouse&) override;
private:
    DocView& owner;
    double grabOffset = 0.0;
    double xToSample (float x) const;
};
} // namespace wuv
