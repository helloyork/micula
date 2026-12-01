#pragma once
#include "window.h"

namespace micula::android {
// Match the Windows TextBox frame; Android supplies only the text services.
inline void PaintTextFieldFrame(const Painter &p,const Widget &field,bool accent=true) {
    const auto &c=*p.pal;
    const auto &r=field.rect;
    p.FillRound(r,metric::kRadiusControl,
        !field.enabled?c.controlBg:MixOver(Mix(c.controlBg,c.controlBgHover,field.hoverT),
                                          c.controlBgInput,field.focusT));
    p.StrokeRound(r,metric::kRadiusControl,c.controlStroke);
    const bool lit=field.focus&&field.enabled&&accent&&(!field.surface()||field.surface()->Active());
    p.Line(r.left+metric::kRadiusControl,r.bottom-1,r.right-metric::kRadiusControl,r.bottom-1,
           lit?c.accent:c.controlStrokeBottom,lit?2.f:1.f);
}
}
