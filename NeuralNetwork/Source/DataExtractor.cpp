#include "DataExtractor.h"
#include <iostream>
#include <fstream>
#include <cstdlib>

namespace fs = std::filesystem;

DataExtractor::DataExtractor(std::string toolPath, std::string p4kPath, std::string outputDir)
    : m_toolPath(std::move(toolPath)), m_p4kPath(std::move(p4kPath)), m_outputDir(std::move(outputDir)) {
}

long long DataExtractor::getCurrentP4kTimestamp() const {
    auto ftime = fs::last_write_time(m_p4kPath);
    return ftime.time_since_epoch().count();
}

long long DataExtractor::readSavedTimestamp(const fs::path& stampFile) const {
    std::ifstream in(stampFile);
    long long ts = 0;
    if (in >> ts) return ts;
    return 0;
}

void DataExtractor::writeSavedTimestamp(const fs::path& stampFile, long long ts) const {
    std::ofstream out(stampFile);
    out << ts;
}

bool DataExtractor::runCommand(const std::string& args) const {
    // Double paire de guillemets obligatoire pour cmd.exe sous Windows
    std::string fullCmd = "\"\"" + m_toolPath + "\" " + args + "\"";
    std::cout << "[Extractor] Execution : " << fullCmd << "\n";

    int exitCode = std::system(fullCmd.c_str());
    return exitCode == 0;
}

bool DataExtractor::syncGameData() {
    if (!fs::exists(m_p4kPath)) {
        std::cerr << "Data.p4k introuvable : " << m_p4kPath << "\n";
        return false;
    }

    fs::create_directories(m_outputDir);
    fs::path stampFile = fs::path(m_outputDir) / "last_patch.stamp";

    long long currentTs = getCurrentP4kTimestamp();
    long long savedTs = readSavedTimestamp(stampFile);

    if (currentTs == savedTs) {
        std::cout << "[Extractor] Donnees deja a jour pour ce patch.\n";
        return true;
    }

    std::cout << "[Extractor] Nouveau patch detecte, extraction en cours...\n";

    // On indique à StarBreaker quel Data.p4k utiliser via SC_DATA_P4K
    _putenv_s("SC_DATA_P4K", m_p4kPath.c_str());

    // Nettoie le "/" final de m_outputDir (ex: ".../data/" -> ".../data") pour éviter les bugs de guillemets
    std::string cleanOutDir = m_outputDir;
    if (!cleanOutDir.empty() && (cleanOutDir.back() == '/' || cleanOutDir.back() == '\\')) {
        cleanOutDir.pop_back();
    }

    // 1. Extraction du dictionnaire de noms (global.ini) via --filter
    std::string locArgs = "p4k extract -o \"" + cleanOutDir + "\" --filter \"**/english/global.ini\"";
    if (!runCommand(locArgs)) {
        std::cerr << "[Erreur] Echec de l'extraction de global.ini\n";
        return false;
    }

    // 2. Export des entites DataCore (vaisseaux, armes, composants) en JSON
    std::string dcbArgs = "dcb extract --format json -o \"" + cleanOutDir + "/entities\"";
    if (!runCommand(dcbArgs)) {
        std::cerr << "[Erreur] Echec de l'export DataCore JSON\n";
        return false;
    }

    writeSavedTimestamp(stampFile, currentTs);
    std::cout << "[Extractor] Extraction terminee avec succes.\n";
    return true;
}