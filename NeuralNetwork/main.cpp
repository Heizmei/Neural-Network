#include <iostream>
#include "PathResolver.h"
#include "DataExtractor.h"

int main() {
    AppPaths paths = PathResolver::resolveAll();

    if (paths.starbreakerExe.empty()) {
        std::cerr << "[Fatal] Echec de l'initialisation de l'extracteur.\n";
        return 1;
    }

    std::cout << "[Init] Dossier App  : " << paths.appRoot.string() << "\n";
    std::cout << "[Init] Star Citizen : " << paths.scDataP4k.string() << "\n";

    DataExtractor extractor(
        paths.starbreakerExe.generic_string(),
        paths.scDataP4k.generic_string(),
        paths.dataDir.generic_string()
    );

    if (!extractor.syncGameData()) {
        return 1;
    }

    return 0;
}