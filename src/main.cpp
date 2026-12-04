#include "sakura/vulkan/Application.hpp"

#include <exception>
#include <iostream>

int main() {
    try {
        return sakura::runApplication();
    } catch (const std::exception& error) {
        std::cerr << "SakuraEngine startup/runtime error: " << error.what() << '\n';
        return 1;
    }
}
