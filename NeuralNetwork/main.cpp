#include <iostream>
#include <string>
#include <vector>
#include <algorithm>
#include <iomanip>
#include "PathResolver.h"
#include "DataExtractor.h"
#include "NeuralNetwork.h"
#include "MLP.h"

void bootstrapSearchMlp(MLP_Parser& mlp) {
    struct Sample { std::vector<double> x; double y; };
    // Entrees : { exactMatch, tokenRatio, hasDisplayName, logSize, isVariant, queryWantsVariant }
    std::vector<Sample> dataset = {
        { { 1.0, 1.0, 1.0, 0.95, 0.0, 0.0 }, 0.99 }, // Vaisseau/arme exact (ex: Anvil Arrow, gros fichier)
        { { 1.0, 1.0, 1.0, 0.72, 0.0, 0.0 }, 0.92 }, // Equipement FPS/composant exact
        { { 0.0, 1.0, 1.0, 0.85, 0.0, 0.0 }, 0.82 }, // Correspondance complete non-variante
        { { 0.0, 0.5, 1.0, 0.75, 0.0, 0.0 }, 0.55 }, // Correspondance partielle
        { { 1.0, 1.0, 1.0, 0.62, 1.0, 0.0 }, 0.20 }, // Peinture/epave alors que l'utilisateur n'en a pas demande
        { { 0.0, 1.0, 1.0, 0.62, 1.0, 0.0 }, 0.15 }, // Variante non demandee
        { { 0.0, 1.0, 1.0, 0.62, 1.0, 1.0 }, 0.95 }, // Peinture/epave EXPLICITEMENT demandee ("arrow paint")
        { { 0.0, 1.0, 0.0, 0.45, 0.0, 0.0 }, 0.25 }  // Fichier technique brut sans traduction
    };

    for (int epoch = 0; epoch < 1000; ++epoch) {
        for (const auto& s : dataset) {
            mlp.train(s.x, { s.y });
        }
    }
}

int main() {
    AppPaths paths = PathResolver::resolveAll();
    if (paths.starbreakerExe.empty()) {
        std::cerr << "[Fatal] Echec de l'initialisation de starbreaker.\n";
        return 1;
    }

    DataExtractor extractor(
        paths.starbreakerExe.generic_string(),
        paths.scDataP4k.generic_string(),
        paths.dataDir.generic_string()
    );
    if (!extractor.syncGameData()) {
        return 1;
    }

    auto catalog = NeuralNetwork::loadRawCatalog(paths.dataDir);
    if (catalog.empty()) {
        std::cerr << "[Erreur] Catalogue brut vide.\n";
        return 1;
    }
    std::cout << "[Catalogue] " << catalog.size() << " fichiers bruts prets.\n";

    // MLP #1 : 6 entrees -> 8 neurones caches -> 1 score de pertinence
    MLP_Parser mlp1({ 6, 8, 1 }, 0.12);
    std::filesystem::path weightsPath = paths.dataDir / "search_mlp.weights";

    if (mlp1.loadWeights(weightsPath)) {
        std::cout << "[MLP #1] Poids charges depuis " << weightsPath.filename().string() << "\n";
    }
    else {
        std::cout << "[MLP #1] Entrainement initial...\n";
        bootstrapSearchMlp(mlp1);
        mlp1.saveWeights(weightsPath);
    }

    std::string query;
    while (true) {
        std::cout << "\nRecherche (ou 'exit') : ";
        std::getline(std::cin, query);
        if (query == "exit" || query.empty()) {
            break;
        }

        auto results = NeuralNetwork::searchWithMlp1(mlp1, catalog, query);
        if (results.empty()) {
            std::cout << "Aucun fichier ne contient ces mots pour \"" << query << "\".\n";
            continue;
        }

        size_t displayCount = std::min<size_t>(15, results.size());
        std::cout << "Top " << displayCount << " sur " << results.size() << " candidats :\n";
        for (size_t i = 0; i < displayCount; ++i) {
            std::cout << "  [" << i << "] (" << std::fixed << std::setprecision(2) << results[i].score << ") "
                << results[i].displayName << " -> " << results[i].filePath.filename().string() << "\n";
        }

        std::cout << "Feedback ('+0' bon, '-2' mauvais, ou Entree pour passer) : ";
        std::string feedback;
        std::getline(std::cin, feedback);

        if (feedback.size() >= 2 && (feedback[0] == '+' || feedback[0] == '-')) {
            bool isRelevant = (feedback[0] == '+');
            try {
                size_t idx = std::stoul(feedback.substr(1));
                if (idx < displayCount) {
                    NeuralNetwork::trainMlp1Feedback(mlp1, results[idx], query, isRelevant, 15);
                    mlp1.saveWeights(weightsPath);
                    std::cout << "[MLP #1] Poids mis a jour sur [" << idx << "] ("
                        << (isRelevant ? "positif" : "negatif") << ").\n";
                }
            }
            catch (...) {
                std::cout << "[Info] Indice ignore.\n";
            }
        }
    }

    return 0;
}