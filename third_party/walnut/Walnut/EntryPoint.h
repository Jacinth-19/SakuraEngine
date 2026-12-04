#pragma once

#include "Application.h"

extern Walnut::Application* Walnut::CreateApplication(int argc, char** argv);

namespace Walnut {

inline int Main(int argc, char** argv) {
    Walnut::Application* app = Walnut::CreateApplication(argc, argv);
    app->Run();
    delete app;
    return 0;
}

} // namespace Walnut
