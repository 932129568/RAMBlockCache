#pragma once
#include <windows.h>
#include <string>
#include <cstdint>

namespace rbc {

class DriverBridgeClient {
public:
    bool PingHealth(uint32_t timeoutMs = 250);
    std::string GetStatusJson(uint32_t timeoutMs = 300);
};

} // namespace rbc
