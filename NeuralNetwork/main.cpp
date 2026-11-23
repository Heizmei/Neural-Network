
#include <iostream>
#include <fstream>
#include "DataExtractor.h"
#include "Json/json.hpp"

using json = nlohmann::json;

int main() {
    DataExtractor extractor(
        "C:/dev/Neural-Network/Tools/starbreaker.exe",
        "D:/StarCitizen/LIVE/Data.p4k",
        "C:/dev/Neural-Network/data/"
    );

    if (!extractor.syncGameData()) {
        std::cout << "[Main] Echec de l'extraction des donnees.\n";
        return 1;
    }

    // Exemple d'ouverture d'un fichier JSON extrait (ex: Anvil Arrow)
    std::ifstream file("C:/dev/Neural-Network/Data/entities/libs/foundry/records/entities/spaceships/anvl_arrow.json");
    if (file.is_open()) {
        std::cout << "Fichier ouvert !\n";
        json shipData = json::parse(file);
        std::cout << "Fichier charge ! Cles racines : " << shipData.size() << "\n";
    }

    return 0;
}

