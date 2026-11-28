#include "compositor/Server.hpp"

#include <iostream>
#include <string>

int main(int argc, char** argv) {
    std::string startupCmd;
    for (int i = 1; i < argc; ++i) {
        const std::string arg(argv[i]);
        if ((arg == "-s" || arg == "--startup") && i + 1 < argc) {
            startupCmd = argv[++i];
        } else if (arg == "-h" || arg == "--help") {
            std::cout << "Usage: lightwm-compositor [-s|--startup <command>]\n";
            return 0;
        }
    }

    lightwm::comp::Server server;
    if (!server.init(startupCmd)) {
        std::cerr << "Failed to initialize lightwm-compositor\n";
        return 1;
    }
    return server.run();
}
