#ifndef PATHRESOLVER
#define PATHRESOLVER
#include <filesystem>
#include <string>

struct AppPaths {
    std::filesystem::path appRoot;
    std::filesystem::path dataDir;
    std::filesystem::path weightsDir;
    std::filesystem::path starbreakerExe;
    std::filesystem::path scDataP4k;
};

class PathResolver {
public:
    static AppPaths resolveAll();

private:
    static std::filesystem::path getExecutableDir();
    static std::filesystem::path extractEmbeddedStarbreaker(const std::filesystem::path& binDir);
    static std::filesystem::path findStarCitizenP4k(const std::filesystem::path& configFile);
    static std::filesystem::path findFromRsiLogs();
    static std::filesystem::path scanLocalDrives();
};

#endif // !PATHRESOLVER
