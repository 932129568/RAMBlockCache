#include "hdr_calibration.hpp"
#include <wrl/client.h>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace rbc {

DisplayColorInfo QueryMonitorColorInfo(HMONITOR hMon) {
    DisplayColorInfo info{};
    MONITORINFOEXW mi{};
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(hMon, &mi)) return info;

    ComPtr<IDXGIFactory6> factory;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) return info;

    ComPtr<IDXGIAdapter1> adapter;
    for (UINT a = 0; factory->EnumAdapters1(a, &adapter) != DXGI_ERROR_NOT_FOUND; ++a) {
        ComPtr<IDXGIOutput> output;
        for (UINT o = 0; adapter->EnumOutputs(o, &output) != DXGI_ERROR_NOT_FOUND; ++o) {
            DXGI_OUTPUT_DESC desc{};
            if (FAILED(output->GetDesc(&desc))) { output.Reset(); continue; }
            if (desc.Monitor == hMon) {
                ComPtr<IDXGIOutput6> out6;
                if (SUCCEEDED(output.As(&out6))) {
                    DXGI_OUTPUT_DESC1 desc1{};
                    if (SUCCEEDED(out6->GetDesc1(&desc1))) {
                        info.isHdrActive = (desc1.ColorSpace == DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020);
                    }
                }
                output.Reset();
                break;
            }
            output.Reset();
        }
        adapter.Reset();
    }

    if (info.isHdrActive) {
        UINT32 pathCount = 0, modeCount = 0;
        if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &pathCount, &modeCount) == ERROR_SUCCESS) {
            std::vector<DISPLAYCONFIG_PATH_INFO> paths(pathCount);
            std::vector<DISPLAYCONFIG_MODE_INFO> modes(modeCount);
            if (QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &pathCount, paths.data(),
                                   &modeCount, modes.data(), nullptr) == ERROR_SUCCESS) {
                for (const auto& path : paths) {
                    DISPLAYCONFIG_SOURCE_DEVICE_NAME srcName{};
                    srcName.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
                    srcName.header.size = sizeof(srcName);
                    srcName.header.adapterId = path.sourceInfo.adapterId;
                    srcName.header.id = path.sourceInfo.id;
                    if (DisplayConfigGetDeviceInfo(&srcName.header) == ERROR_SUCCESS &&
                        wcscmp(srcName.viewGdiDeviceName, mi.szDevice) == 0) {
                        DISPLAYCONFIG_SDR_WHITE_LEVEL white{};
                        white.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SDR_WHITE_LEVEL;
                        white.header.size = sizeof(white);
                        white.header.adapterId = path.targetInfo.adapterId;
                        white.header.id = path.targetInfo.id;
                        if (DisplayConfigGetDeviceInfo(&white.header) == ERROR_SUCCESS && white.SDRWhiteLevel > 0) {
                            info.sdrWhiteScale = static_cast<float>(white.SDRWhiteLevel) / 1000.0f;
                            info.sdrWhiteNits = 80.0f * info.sdrWhiteScale;
                        }
                        break;
                    }
                }
            }
        }
    }
    return info;
}

} // namespace rbc
