#include "PathResolver.h"
#include "ressources.h"
#include <windows.h>
#include <commdlg.h>
#include <iostream>
#include <fstream>
#include <vector>
#include <cstdlib>

namespace fs = std::filesystem;

fs::path PathResolver::getExecutableDir() 
{
    char buffer[MAX_PATH];
    DWORD len = GetModuleFileNameA(nullptr, buffer, MAX_PATH);
    if (len == 0 || len == MAX_PATH) {
        return fs::current_path();
    }
    return fs::path(buffer).parent_path();
}

static fs::path findWeightsRoot(const fs::path& exeDir)
{
    std::error_code ec;
    fs::path dir = exeDir;

    for (int depth = 0; depth < 5 && !dir.empty(); ++depth) {
        if (fs::exists(dir / "weights" / "search_mlp.weights", ec))
            return dir / "weights";
        if (fs::exists(dir / "NeuralNetwork" / "weights" / "search_mlp.weights", ec))
            return dir / "NeuralNetwork" / "weights";
        if (fs::exists(dir / "main.cpp", ec) || fs::exists(dir / ".git", ec)) {
            return dir / "weights";
        }
        for (const auto& entry : fs::directory_iterator(dir, ec)) {
            if (entry.is_regular_file() && entry.path().extension() == ".vcxproj") {
                return dir / "weights";
            }
        }
        if (dir == dir.parent_path()) break;
        dir = dir.parent_path();
    }
    return exeDir / "weights";
}

static void extractDefaultWeights(const fs::path& weightsDir)
{
    std::error_code ec;
    fs::path outWeights = weightsDir / "search_mlp.weights";

    if (fs::exists(outWeights, ec) && fs::file_size(outWeights, ec) > 0) {
        return;
    }

    HRSRC hRes = FindResourceA(nullptr, MAKEINTRESOURCEA(IDR_SEARCH_MLP_WEIGHTS), MAKEINTRESOURCEA(10));
    if (!hRes)
        return;

    DWORD resSize = SizeofResource(nullptr, hRes);
    HGLOBAL hData = LoadResource(nullptr, hRes);
    if (!hData)
        return;

    const void* pData = LockResource(hData);
    if (!pData || resSize == 0)
        return;

    std::ofstream outFile(outWeights, std::ios::binary | std::ios::trunc);
    if (outFile) {
        outFile.write(static_cast<const char*>(pData), resSize);
    }
}

fs::path PathResolver::extractEmbeddedStarbreaker(const fs::path& binDir)
{
    std::error_code ec;
    fs::create_directories(binDir, ec);
    fs::path outExe = binDir / "starbreaker.exe";
    HRSRC hRes = FindResourceA(nullptr, MAKEINTRESOURCEA(IDR_STARBREAKER_EXE), MAKEINTRESOURCEA(10));

    if (!hRes) {
        std::cerr << "[Erreur] Ressource starbreaker.exe introuvable dans le binaire.\n";
        return {};
    }
    DWORD resSize = SizeofResource(nullptr, hRes);
    HGLOBAL hData = LoadResource(nullptr, hRes);

    if (!hData)
        return {};
    const void* pData = LockResource(hData);

    if (!pData)
        return {};

    if (fs::exists(outExe, ec) && fs::file_size(outExe, ec) == resSize) {
        return outExe;
    }
    std::ofstream outFile(outExe, std::ios::binary | std::ios::trunc);

    if (!outFile) {
        std::cerr << "[Erreur] Impossible d'ecrire : " << outExe.string() << "\n";
        return {};
    }
    outFile.write(static_cast<const char*>(pData), resSize);
    outFile.close();
    return outExe;
}

fs::path PathResolver::findFromRsiLogs() 
{
    char* appData = nullptr;
    size_t len = 0;

    if (_dupenv_s(&appData, &len, "APPDATA") != 0 || appData == nullptr) {
        return {};
    }

    fs::path logPath = fs::path(appData) / "rsilauncher" / "logs" / "log.log";
    free(appData);
    std::error_code ec;

    if (!fs::exists(logPath, ec))
        return {};
    std::ifstream file(logPath);
    std::string line;
    fs::path foundP4k;

    while (std::getline(file, line)) {
        size_t pos = line.find("StarCitizen");
        if (pos != std::string::npos) {
            size_t drivePos = line.rfind(":\\", pos);
            if (drivePos == std::string::npos)
                drivePos = line.rfind(":/", pos);
            if (drivePos != std::string::npos && drivePos >= 1) {
                std::string candidate = line.substr(drivePos - 1, (pos - (drivePos - 1)) + 11);
                fs::path p4k = fs::path(candidate) / "LIVE" / "Data.p4k";

                if (fs::exists(p4k, ec)) {
                    foundP4k = p4k;
                }
            }
        }
    }
    return foundP4k;
}

fs::path PathResolver::scanLocalDrives()
{
    const std::vector<std::string> commonSuffixes = {
        "Program Files\\Roberts Space Industries\\StarCitizen\\LIVE\\Data.p4k",
        "Roberts Space Industries\\StarCitizen\\LIVE\\Data.p4k",
        "StarCitizen\\LIVE\\Data.p4k",
        "Games\\StarCitizen\\LIVE\\Data.p4k",
        "Jeux\\StarCitizen\\LIVE\\Data.p4k"
    };

    std::error_code ec;
    for (char drive = 'C'; drive <= 'Z'; ++drive) {
        std::string root = std::string(1, drive) + ":\\";
        UINT type = GetDriveTypeA(root.c_str());
        if (type != DRIVE_FIXED && type != DRIVE_REMOVABLE)
            continue;

        for (const auto& suffix : commonSuffixes) {
            fs::path candidate = fs::path(root) / suffix;
            if (fs::exists(candidate, ec)) {
                return candidate;
            }
        }
    }
    return {};
}

fs::path PathResolver::findStarCitizenP4k(const fs::path& configFile)
{
    std::error_code ec;

    if (fs::exists(configFile, ec)) {
        std::ifstream in(configFile);
        std::string savedPath;
        if (std::getline(in, savedPath) && !savedPath.empty()) {
            fs::path p(savedPath);
            if (fs::exists(p, ec)) {
                return p;
            }
        }
    }
    fs::path detected = findFromRsiLogs();

    if (detected.empty()) {
        detected = scanLocalDrives();
    }

    while (detected.empty()) {
        wchar_t selectedPath[MAX_PATH] = L"";
        OPENFILENAMEW dialog{};
        dialog.lStructSize = sizeof(dialog);
        dialog.lpstrFile = selectedPath;
        dialog.nMaxFile = MAX_PATH;
        dialog.lpstrFilter = L"Star Citizen Data (Data.p4k)\0Data.p4k\0Tous les fichiers\0*.*\0";
        dialog.nFilterIndex = 1;
        dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
        dialog.lpstrTitle = L"Selectionner le fichier Data.p4k de Star Citizen";
        if (!GetOpenFileNameW(&dialog))
            return {};
        fs::path p(selectedPath);
        if (fs::exists(p, ec))
            detected = p;
    }
    std::ofstream out(configFile);
    out << detected.string() << "\n";
    return detected;
}

AppPaths PathResolver::resolveAll()
{
    std::error_code ec;
    AppPaths paths;

    paths.appRoot = getExecutableDir();
    paths.dataDir = paths.appRoot / "data";
    fs::create_directories(paths.dataDir, ec);

    paths.weightsDir = findWeightsRoot(paths.appRoot) / "weights";
    fs::create_directories(paths.weightsDir, ec);
    extractDefaultWeights(paths.weightsDir);

    paths.starbreakerExe = extractEmbeddedStarbreaker(paths.dataDir / "bin");
    paths.scDataP4k = findStarCitizenP4k(paths.dataDir / "config.cfg");

    return paths;
}
