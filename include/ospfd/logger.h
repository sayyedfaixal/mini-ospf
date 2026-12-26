#pragma once

#include <string>

namespace ospfd {

enum class LogLevel {
    Debug,
    Info,
    Warning,
    Error
};

void set_log_level(LogLevel level);
void log(LogLevel level, const std::string& message);

} // namespace ospfd
