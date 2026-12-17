#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <android/log.h>
#include <filesystem>
#include "runtime/engine.h"
#include "package_fd.h"
#include "log.h"

int main(int argc, char **argv) {
  luna::log::Init();
  SDL_SetLogOutputFunction([](void *, int, SDL_LogPriority priority, const char *message) {
    const int level = priority >= SDL_LOG_PRIORITY_ERROR ? ANDROID_LOG_ERROR :
        priority == SDL_LOG_PRIORITY_WARN ? ANDROID_LOG_WARN : ANDROID_LOG_INFO;
    __android_log_write(level, "Luna", message);
  }, nullptr);
  int result = 1;
  try {
    if (argc < 2) throw std::runtime_error("No game selected. Open a game from the Luna library.");
    if (argc >= 3 && std::string_view(argv[1]) == "--error") throw std::runtime_error(argv[2]);
    // Scope the engine so audio/SDL and worker threads shut down before logging.
    std::unique_ptr<luna::Engine> engine;
    if (argc >= 3 && std::string_view(argv[1]) == "--package-fd") {
      if ((argc - 3) % 2 != 0) throw std::runtime_error("Invalid companion arguments");
      std::vector<std::pair<std::string, int>> companions;
      for (int i = 3; i < argc; i += 2) companions.emplace_back(argv[i], std::stoi(argv[i + 1]));
      engine = std::make_unique<luna::Engine>(luna::OpenAndroidPackage(std::stoi(argv[2])), "",
          luna::OpenAndroidCompanions(companions));
    } else {
      engine = std::make_unique<luna::Engine>(std::filesystem::path(argv[1]), "");
    }
    if (engine->Init()) result = engine->Run("") ? 0 : 1;
  } catch (const std::exception &error) {
    luna::log::Error("android", "{}", error.what());
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Luna", error.what(), nullptr);
  }
  luna::log::Shutdown();
  return result;
}
