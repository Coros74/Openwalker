#pragma once
#include <string>
struct SDL_Renderer;
struct SDL_Window;
namespace pwx::desktop {
// Returns false only when SDL requests closing the whole application.
bool showSaveManager(SDL_Window*,SDL_Renderer*,const std::string& preferredRoot,
    const char* smokeSave=nullptr);
}
