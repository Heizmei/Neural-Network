#include "DataExtractor.h"
#include <iostream>
#include <fstream>
#include <cstdlib>

namespace fs = std::filesystem;



DataExtractor::DataExtractor(std::string toolPath, std::string p4kPath, std::string outputDir)
    : m_toolPath(std::move(toolPath)), m_p4kPath(std::move(p4kPath)), m_outputDir(std::move(outputDir))
{
}

long long DataExtractor::getCurrentP4kTimestamp() const
{
    auto ftime = fs::last_write_time(m_p4kPath);
    return ftime.time_since_epoch().count();
}

long long DataExtractor::readSavedTimestamp(const fs::path& stampFile) const
{
    std::ifstream in(stampFile);
    long long ts = 0;
    if (in >> ts)
        return ts;
    return 0;
}

void DataExtractor::writeSavedTimestamp(const fs::path& stampFile, long long ts) const
{
    std::ofstream out(stampFile);
    out << ts;
}

bool DataExtractor::runCommand(const std::string& args) const
{
    std::string fullCmd = "\"\"" + m_toolPath + "\" " + args + "\"";
    std::cout << "[Extractor] Execution : " << fullCmd << "\n";

    int exitCode = std::system(fullCmd.c_str());
    return exitCode == 0;
}

bool DataExtractor::syncGameData()
{
    if (!fs::exists(m_p4kPath)) {
        std::cerr << "Data.p4k introuvable : " << m_p4kPath << "\n";
        return false;
    }

    fs::create_directories(m_outputDir);
    std::string cleanOutDir = m_outputDir;
    if (!cleanOutDir.empty() && (cleanOutDir.back() == '/' || cleanOutDir.back() == '\\')) {
        cleanOutDir.pop_back();
    }

    fs::path stampFile = fs::path(cleanOutDir) / "last_patch.stamp";
    fs::path locDir = fs::path(cleanOutDir) / "Data" / "Localization";
    fs::path entitiesDir = fs::path(cleanOutDir) / "entities";
    fs::path vehicleDefinitionsDir = fs::path(cleanOutDir) / "Data" / "Scripts" / "Entities" / "Vehicles" / "Implementations" / "Xml";

    long long currentTs = getCurrentP4kTimestamp();
    long long savedTs = readSavedTimestamp(stampFile);
    bool isSamePatch = (currentTs == savedTs);

    if (isSamePatch && fs::exists(locDir) && fs::exists(entitiesDir) && fs::exists(vehicleDefinitionsDir)) {
        std::cout << "[Extractor] Donnees deja a jour pour ce patch.\n";
        return true;
    }

    std::cout << "[Extractor] Extraction des donnees manquantes ou du nouveau patch...\n";
    _putenv_s("SC_DATA_P4K", m_p4kPath.c_str());

    if (!isSamePatch || !fs::exists(locDir)) {
        std::string locArgs = "p4k extract -o \"" + cleanOutDir + "\" --filter \"**/english/global.ini\"";
        if (!runCommand(locArgs)) {
            std::cerr << "[Erreur] Echec de l'extraction de global.ini\n";
            return false;
        }
    }

    if (!isSamePatch || !fs::exists(entitiesDir)) {
        std::string dcbArgs = "dcb extract --format json -o \"" + cleanOutDir + "/entities\"";
        if (!runCommand(dcbArgs)) {
            std::cerr << "[Erreur] Echec de l'export DataCore JSON\n";
            return false;
        }
    }

    if (!isSamePatch || !fs::exists(vehicleDefinitionsDir)) {
        std::string definitionsArgs = "p4k extract -o \"" + cleanOutDir
            + "\" --filter \"**/Scripts/Entities/Vehicles/Implementations/Xml/**/*.xml\" --convert cryxml";
        if (!runCommand(definitionsArgs)) {
            std::cerr << "[Erreur] Echec de l'extraction des definitions de vehicules\n";
            return false;
        }
    }

    writeSavedTimestamp(stampFile, currentTs);
    std::cout << "[Extractor] Extraction terminee avec succes.\n";
    return true;
}
