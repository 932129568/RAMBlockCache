#pragma once
#include <windows.h>
#include <dxgi1_6.h>
#include <cstdint>

namespace rbc {

struct DisplayColorInfo {
    bool  isHdrActive = false;
    float sdrWhiteNits = 80.0f;
    float sdrWhiteScale = 1.0f;
};

DisplayColorInfo QueryMonitorColorInfo(HMONITOR hMon);

} // namespace rbc
