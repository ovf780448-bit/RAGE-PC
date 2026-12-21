#include "core/Engine.hpp"
#include <exception>
#include <iostream>
int main() {
  try {
    rage::Engine engine;
    if (!engine.initialize()) { std::cerr << "RAGE Engine initialization failed.\n"; return 1; }
    engine.run();
    engine.shutdown();
    return 0;
  } catch (const std::exception& error) {
    std::cerr << "Fatal RAGE Engine error: " << error.what() << '\n';
    return 1;
  }
}
