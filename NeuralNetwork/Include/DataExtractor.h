#ifndef DATAEXTRACTOR
#define DATAEXTRACTOR
#include <string>
#include <filesystem>

class DataExtractor {
public:
    DataExtractor(std::string toolPath, std::string p4kPath, std::string outputDir);

    // Vérifie si Star Citizen a été mis à jour et lance l'extraction si nécessaire
    bool syncGameData();

private:
    std::string m_toolPath;
    std::string m_p4kPath;
    std::string m_outputDir;

    long long getCurrentP4kTimestamp() const;
    long long readSavedTimestamp(const std::filesystem::path& stampFile) const;
    void writeSavedTimestamp(const std::filesystem::path& stampFile, long long ts) const;
    bool runCommand(const std::string& args) const;
};

#endif // !DATAEXTRACTOR
