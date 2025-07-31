#include "../includes/Server.hpp"
#include <iostream>

int main() {
    try {
        Server server("./configs/default.conf");
        server.init();
        std::cout << "Server initialized successfully on port " << PORT << std::endl;
        std::cout << "Press Ctrl+C to stop..." << std::endl;
        server.run();
    }
    catch (const std::exception& e) {
        std::cerr << "Error: " << e.what() << std::endl;
        return (1);
    }
    return (0);
}