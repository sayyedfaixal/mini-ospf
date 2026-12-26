#pragma once

#include <functional>
#include <map>
#include <string>
#include <vector>

namespace ospfd {

using CliHandler = std::function<std::string(const std::vector<std::string>&)>;

class Cli {
public:
    void register_command(const std::string& name, CliHandler handler);
    std::string handle(const std::string& line);

private:
    std::map<std::string, CliHandler> commands_;
};

} // namespace ospfd
