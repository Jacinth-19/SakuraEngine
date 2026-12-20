#include <iostream>

#include "sakura/core/core.hpp"

int main() {
  sakura::core::Logger logger("sakura-core-info");
  logger.info(std::string("Sakura Engine core on ") + sakura::core::to_string(sakura::core::current_platform()));
  std::cout << "Process ID: " << sakura::core::process_id() << '\n';
#ifdef SAKURA_HAS_GLFW
  std::cout << "GLFW window backend: enabled\n";
#else
  std::cout << "GLFW window backend: disabled (headless core build)\n";
#endif
  return 0;
}
