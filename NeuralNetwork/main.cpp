#include <iostream>
#include <string>
#include <vector>
#include <unordered_map>
#include <algorithm>
#include <cctype>
#include <filesystem>
#include "PathResolver.h"
#include "DataExtractor.h"
#include "NeuralNetwork.h"
#include "MLP.h"
#include "ExtractInfoFromJson.h"

struct SearchSession
{
    bool isComparison = false;
    bool isShopFocused = false;
    std::string lastQuery;
    std::string leftQuery;
    std::string rightQuery;
    std::vector<EntityEntry> resultsA;
    std::vector<EntityEntry> resultsB;
    std::vector<double> intentScores;
    size_t displayCountA = 0;
    size_t displayCountB = 0;
};

void bootstrapSearchMlp(MLP_Parser& mlp)
{
    struct Sample { std::vector<double> x; double y; };
    std::vector<Sample> dataset = {
        { { 1.0, 1.0, 1.0, 0.95, 0.0, 0.0 }, 0.99 },
        { { 1.0, 1.0, 1.0, 0.72, 0.0, 0.0 }, 0.92 },
        { { 0.0, 1.0, 1.0, 0.85, 0.0, 0.0 }, 0.82 },
        { { 0.0, 0.5, 1.0, 0.75, 0.0, 0.0 }, 0.55 },
        { { 1.0, 1.0, 1.0, 0.62, 1.0, 0.0 }, 0.20 },
        { { 0.0, 1.0, 1.0, 0.62, 1.0, 0.0 }, 0.15 },
        { { 0.0, 1.0, 1.0, 0.62, 1.0, 1.0 }, 0.95 },
        { { 0.0, 1.0, 0.0, 0.45, 0.0, 0.0 }, 0.25 }
    };
    for (int epoch = 0; epoch < 1000; ++epoch)
        for (const auto& s : dataset)
            mlp.train(s.x, { s.y });
}

void bootstrapIntentMlp(MLP_Parser& mlp)
{
    struct Sample { std::vector<double> x; std::vector<double> y; };
    std::vector<Sample> dataset;
    for (int catIdx = 0; catIdx < 4; ++catIdx)
    {
        std::vector<double> target(5, 0.0);
        target[catIdx] = 1.0;
        for (double q : { 0.0, 1.0 })
            for (double comp : { 0.0, 1.0 })
                for (double cat : { 0.0, 1.0 })
                    for (double len : { 0.3, 0.7 })
                    {
                        std::vector<double> x = { 0.0, 0.0, 0.0, 0.0, q, comp, cat, len };
                        x[catIdx] = 1.0;
                        dataset.push_back({ x, target });
                    }
    }
    for (double q : { 0.0, 1.0 })
        for (double comp : { 0.0, 1.0 })
            for (double cat : { 0.0, 1.0 })
                for (double len : { 0.1, 0.5 })
                    dataset.push_back({ { 0.0, 0.0, 0.0, 0.0, q, comp, cat, len },{ 0.0, 0.0, 0.0, 0.0, 1.0 } });

    for (int epoch = 0; epoch < 800; ++epoch)
        for (const auto& s : dataset)
            mlp.train(s.x, s.y);
}

template <typename BootstrapFn>
void initMlp(MLP_Parser& mlp, const std::filesystem::path& path, BootstrapFn bootstrap)
{
    if (!mlp.loadWeights(path))
    {
        bootstrap(mlp);
        mlp.saveWeights(path);
    }
}

void printStats(const EntityEntry& entity, const std::vector<double>& intentScores, const std::unordered_map<std::string, std::string>& locDict, const CatalogData& catalog, bool isShopFocused)
{
    std::cout << "\n=== " << entity.displayName << " (" << entity.filePath.filename().string() << ") ===\n";
    std::string stats = ExtractInfos::extractStatsByIntent(entity.filePath, intentScores, locDict, catalog, isShopFocused);
    std::cout << (stats.empty() ? "  Aucune statistique disponible.\n" : stats);
}

void printComparison(const EntityEntry& entityA, const EntityEntry& entityB, const std::vector<double>& intentScores, const std::unordered_map<std::string, std::string>& locDict, const CatalogData& catalog, bool isShopFocused)
{
    std::cout << "\n";
    std::string comp = ExtractInfos::compareEntities(entityA.filePath, entityA.displayName, entityB.filePath, entityB.displayName, intentScores, locDict, catalog, isShopFocused);
    std::cout << (comp.empty() ? "  Impossible de comparer ces deux elements.\n" : comp);
}

bool tryHandleFeedback(const std::string& input, SearchSession& session, MLP_Parser& mlp1, MLP_Parser& mlp2, const std::unordered_map<std::string, std::string>& locDict, const CatalogData& catalog, const std::filesystem::path& searchWeightsPath, const std::filesystem::path& intentWeightsPath)
{
    if (session.lastQuery.empty() || session.resultsA.empty())
        return false;
    std::string cmd = TextUtils::toLowerStr(TextUtils::trimStr(input));
    if (cmd.empty())
        return false;

    if (session.isComparison && cmd.size() >= 2 && (cmd[0] == 'a' || cmd[0] == 'b') && std::all_of(cmd.begin() + 1, cmd.end(), [](unsigned char c) { return std::isdigit(c); }))
    {
        size_t idx = std::stoul(cmd.substr(1));
        if (cmd[0] == 'a' && idx < session.displayCountA)
        {
            if (idx != 0) { NeuralNetwork::trainMlp1Feedback(mlp1, session.resultsA[0], session.leftQuery, false, 15); std::swap(session.resultsA[0], session.resultsA[idx]); }
            NeuralNetwork::trainMlp1Feedback(mlp1, session.resultsA[0], session.leftQuery, true, 15);
            mlp1.saveWeights(searchWeightsPath);
            printComparison(session.resultsA[0], session.resultsB[0], session.intentScores, locDict, catalog, session.isShopFocused);
            return true;
        }
        if (cmd[0] == 'b' && idx < session.displayCountB)
        {
            if (idx != 0) { NeuralNetwork::trainMlp1Feedback(mlp1, session.resultsB[0], session.rightQuery, false, 15); std::swap(session.resultsB[0], session.resultsB[idx]); }
            NeuralNetwork::trainMlp1Feedback(mlp1, session.resultsB[0], session.rightQuery, true, 15);
            mlp1.saveWeights(searchWeightsPath);
            printComparison(session.resultsA[0], session.resultsB[0], session.intentScores, locDict, catalog, session.isShopFocused);
            return true;
        }
    }

    if (cmd == "oui" || cmd == "o" || cmd == "yes" || cmd == "y" || cmd == "+")
    {
        std::vector<double> targetIntent(5, 0.0);
        bool anyActive = false;
        for (size_t i = 0; i < 5 && i < session.intentScores.size(); ++i)
            if (session.intentScores[i] > 0.5) { targetIntent[i] = 1.0; anyActive = true; }
        if (!anyActive)
            targetIntent[4] = 1.0;

        if (session.isComparison)
        {
            NeuralNetwork::trainMlp1Feedback(mlp1, session.resultsA[0], session.leftQuery, true, 15);
            NeuralNetwork::trainMlp1Feedback(mlp1, session.resultsB[0], session.rightQuery, true, 15);
        }
        else
            NeuralNetwork::trainMlp1Feedback(mlp1, session.resultsA[0], session.lastQuery, true, 15);

        mlp1.saveWeights(searchWeightsPath);
        NeuralNetwork::trainMlp2Feedback(mlp2, session.lastQuery, targetIntent, 15);
        mlp2.saveWeights(intentWeightsPath);
        std::cout << "[Feedback] Valide.\n";
        return true;
    }

    if (cmd == "non" || cmd == "n" || cmd == "no" || cmd == "-")
    {
        if (session.isComparison)
        {
            NeuralNetwork::trainMlp1Feedback(mlp1, session.resultsA[0], session.leftQuery, false, 15);
            NeuralNetwork::trainMlp1Feedback(mlp1, session.resultsB[0], session.rightQuery, false, 15);
        }
        else
            NeuralNetwork::trainMlp1Feedback(mlp1, session.resultsA[0], session.lastQuery, false, 15);

        mlp1.saveWeights(searchWeightsPath);
        std::vector<double> dampened(5, 0.0);
        for (size_t i = 0; i < 5 && i < session.intentScores.size(); ++i)
            dampened[i] = (session.intentScores[i] > 0.5) ? 0.05 : session.intentScores[i];
        NeuralNetwork::trainMlp2Feedback(mlp2, session.lastQuery, dampened, 15);
        mlp2.saveWeights(intentWeightsPath);
        std::cout << "[Feedback] Penalise.\n";
        return true;
    }

    if (!session.isComparison && std::all_of(cmd.begin(), cmd.end(), [](unsigned char c) { return std::isdigit(c); }))
    {
        size_t idx = std::stoul(cmd);
        if (idx < session.displayCountA)
        {
            if (idx != 0) { NeuralNetwork::trainMlp1Feedback(mlp1, session.resultsA[0], session.lastQuery, false, 15); std::swap(session.resultsA[0], session.resultsA[idx]); }
            NeuralNetwork::trainMlp1Feedback(mlp1, session.resultsA[0], session.lastQuery, true, 15);
            mlp1.saveWeights(searchWeightsPath);
            printStats(session.resultsA[0], session.intentScores, locDict, catalog, session.isShopFocused);
            return true;
        }
    }
    return false;
}

void executeQuery(const std::string& input, SearchSession& session, MLP_Parser& mlp1, MLP_Parser& mlp2, const std::unordered_map<std::string, std::string>& locDict, const CatalogData& catalog)
{
    ComparisonQuery compQuery = NeuralNetwork::parseComparisonQuery(input);
    bool shopFocused = NeuralNetwork::hasShopIntent(input);

    if (compQuery.isComparison)
    {
        auto resA = NeuralNetwork::searchWithMlp1(mlp1, catalog.entries, compQuery.leftQuery);
        auto resB = NeuralNetwork::searchWithMlp1(mlp1, catalog.entries, compQuery.rightQuery);
        if (resA.empty() || resB.empty()) { std::cout << "Elements introuvables.\n"; return; }

        session = { true, shopFocused, input, compQuery.leftQuery, compQuery.rightQuery, std::move(resA), std::move(resB), mlp2.predict(NeuralNetwork::buildIntentFeatures(input)), 0, 0 };
        session.displayCountA = std::min<size_t>(4, session.resultsA.size());
        session.displayCountB = std::min<size_t>(4, session.resultsB.size());

        if (session.displayCountA > 1) { std::cout << "Choix #1 :\n"; for (size_t i = 0; i < session.displayCountA; ++i) std::cout << "  [a" << i << "] " << session.resultsA[i].displayName << "\n"; }
        if (session.displayCountB > 1) { std::cout << "Choix #2 :\n"; for (size_t i = 0; i < session.displayCountB; ++i) std::cout << "  [b" << i << "] " << session.resultsB[i].displayName << "\n"; }
        printComparison(session.resultsA[0], session.resultsB[0], session.intentScores, locDict, catalog, session.isShopFocused);
        return;
    }

    auto results = NeuralNetwork::searchWithMlp1(mlp1, catalog.entries, input);
    if (results.empty()) { std::cout << "Aucun resultat trouve.\n"; return; }

    session = { false, shopFocused, input, "", "", std::move(results),{}, mlp2.predict(NeuralNetwork::buildIntentFeatures(input)), 0, 0 };
    session.displayCountA = std::min<size_t>(5, session.resultsA.size());

    if (session.displayCountA > 1)
    {
        std::cout << "Resultats (" << session.resultsA.size() << " trouves) :\n";
        for (size_t i = 0; i < session.displayCountA; ++i)
            std::cout << "  [" << i << "] " << session.resultsA[i].displayName << " (" << session.resultsA[i].filePath.filename().string() << ")\n";
    }
    printStats(session.resultsA[0], session.intentScores, locDict, catalog, session.isShopFocused);
}

void inspectDebug(const std::string& keyword, const std::filesystem::path& dataDir, const CatalogData& catalog)
{
    namespace fs = std::filesystem;
    std::error_code ec;
    std::string lowKw = TextUtils::toLowerStr(TextUtils::trimStr(keyword));
    std::cout << "[Debug] Racine dataDir (" << dataDir.generic_string() << ") :\n";
    for (const auto& e : fs::directory_iterator(dataDir, ec))
        std::cout << "  - " << e.path().filename().string() << (e.is_directory() ? "/" : "") << "\n";

    std::string targetStem;
    for (const auto& entry : catalog.entries)
    {
        if (TextUtils::toLowerStr(entry.internalName).find(lowKw) != std::string::npos || TextUtils::toLowerStr(entry.displayName).find(lowKw) != std::string::npos)
        {
            targetStem = TextUtils::toLowerStr(entry.internalName);
            std::cout << "[Debug] Entite : " << entry.displayName << " (" << entry.internalName << ") | UUID=" << (entry.uuid.empty() ? "VIDE" : entry.uuid) << "\n";
            std::ifstream f(entry.filePath);
            std::string line;
            for (int i = 0; i < 20 && std::getline(f, line); ++i)
                std::cout << "    " << line << "\n";
            break;
        }
    }

    if (targetStem.empty())
        return;
    std::cout << "[Debug] Fichiers contenant '" << targetStem << "' :\n";
    int hits = 0;
    for (const auto& e : fs::recursive_directory_iterator(dataDir, ec))
    {
        if (!e.is_regular_file() || e.path().filename().string().rfind("raw_catalog", 0) == 0)
            continue;
        std::ifstream f(e.path(), std::ios::binary);
        std::string txt((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        if (TextUtils::toLowerStr(txt).find(targetStem) != std::string::npos)
        {
            std::cout << "  * " << fs::relative(e.path(), dataDir, ec).generic_string() << "\n";
            if (++hits >= 10)
                break;
        }
    }
}

int main()
{
    AppPaths paths = PathResolver::resolveAll();
    if (paths.starbreakerExe.empty())
        return 1;

    DataExtractor extractor(paths.starbreakerExe.generic_string(), paths.scDataP4k.generic_string(), paths.dataDir.generic_string());
    if (!extractor.syncGameData())
        return 1;

    auto catalog = NeuralNetwork::loadRawCatalog(paths.dataDir);
    if (catalog.entries.empty())
        return 1;

    auto locDict = NeuralNetwork::loadLocalization(paths.dataDir / "data");

    MLP_Parser mlp1({ 6, 8, 1 }, 0.12);
    MLP_Parser mlp2({ 8, 12, 5 }, 0.12);
    auto searchWeights = paths.weightsDir / "search_mlp.weights";
    auto intentWeights = paths.weightsDir / "intent_mlp_v2.weights";

    initMlp(mlp1, searchWeights, bootstrapSearchMlp);
    initMlp(mlp2, intentWeights, bootstrapIntentMlp);

    std::cout << "[Pret] " << catalog.entries.size() << " entites | " << catalog.byUuid.size() << " UUID | " << catalog.shopsByItemUuid.size() << " items en boutique.\n";

    SearchSession session;
    std::string input;
    while (true)
    {
        std::cout << "\nRecherche (oui / non / 0..4 / exit) : ";
        std::getline(std::cin, input);
        if (input == "exit")
            break;
        if (input.rfind("debug ", 0) == 0)
        {
            inspectDebug(input.substr(6), paths.dataDir, catalog);
            continue;
        }
        if (input.empty() || tryHandleFeedback(input, session, mlp1, mlp2, locDict, catalog, searchWeights, intentWeights))
            continue;
        executeQuery(input, session, mlp1, mlp2, locDict, catalog);
    }
    return 0;
}