#include "server_task4.hpp"
#include <iostream>
#include <string>
int main(int argc, char* argv[]) {
    try {
        const unsigned short port =
            argc >= 2 ? static_cast<unsigned short>(std::stoi(argv[1])) : 12345;
        const int threads = argc >= 3 ? std::stoi(argv[2]) : 4;
        run_server_task4(port, threads);
    } catch (const std::exception& e) {
        std::cerr << e.what() << std::endl;
        return 1;
    }
    return 0;
}
