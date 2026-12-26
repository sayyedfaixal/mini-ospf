#include "ospfd/logger.h"

#include <iostream>

namespace ospfd {

namespace {
    LogLevel g_level = LogLevel::Info;
}

void set_log_level(LogLevel level) {
    g_level = level;
}

void log(LogLevel level, const std::string& message) {
    if (level < g_level) {
        return;
    }
    std::cerr << "[ospfd] " << static_cast<int>(level) << ": " << message << std::endl;
}

} // namespace ospfd
