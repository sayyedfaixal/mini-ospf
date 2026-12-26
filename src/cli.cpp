#include "ospfd/cli.h"

#include <sstream>

namespace ospfd {

void Cli::register_command(const std::string& name, CliHandler handler) {
    commands_[name] = std::move(handler);
}

std::string Cli::handle(const std::string& line) {
    std::istringstream iss(line);
    std::string command;
    iss >> command;

    auto it = commands_.find(command);
    if (it == commands_.end()) {
        return "unknown command: " + line;
    }

    std::vector<std::string> args;
    std::string arg;
    while (iss >> arg) {
        args.push_back(arg);
    }

    return it->second(args);
}

} // namespace ospfd
