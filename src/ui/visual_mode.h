#pragma once
#include "src/visual_effects/effect.h"

namespace MeetingUI::AppTheme {
using VisualMode = Cohavora::Effects::Mode;
VisualMode visualMode();
void setVisualMode(VisualMode mode);
} // namespace MeetingUI::AppTheme
