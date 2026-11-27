#include <iostream>
#include <string>
#include <vector>
#include <unordered_map>
#include <algorithm>
#include <iomanip>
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
    struct Sample
    {
        std::vector<double> x;
        double y;
    };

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
    {
        for (const auto& s : dataset)
        {
            mlp.train(s.x, { s.y });
        }
    }
}

void bootstrapIntentMlp(MLP_Parser& mlp)
{
    struct Sample
    {
        std::vector<double> x;
        std::vector<double> y;
    };

    std::vector<Sample> dataset;

    for (int catIdx = 0; catIdx < 4; ++catIdx)
    {
        std::vector<double> target(5, 0.0);
        target[catIdx] = 1.0;

        for (double q : { 0.0, 1.0 })
        {
            for (double comp : { 0.0, 1.0 })
            {
                for (double cat : { 0.0, 1.0 })
                {
                    for (double len : { 0.3, 0.7 })
                    {
                        std::vector<double> x = { 0.0, 0.0, 0.0, 0.0, q, comp, cat, len };
                        x[catIdx] = 1.0;
                        dataset.push_back({ x, target });
                    }
                }
            }
        }
    }

    for (double cat : { 0.0, 1.0 })
    {
        dataset.push_back({ { 1.0, 1.0, 0.0, 0.0, 1.0, 0.0, cat, 0.7 },{ 1.0, 1.0, 0.0, 0.0, 0.0 } });
        dataset.push_back({ { 1.0, 1.0, 0.0, 0.0, 0.0, 0.0, cat, 0.4 },{ 1.0, 1.0, 0.0, 0.0, 0.0 } });
    }

    for (double q : { 0.0, 1.0 })
    {
        for (double comp : { 0.0, 1.0 })
        {
            for (double cat : { 0.0, 1.0 })
            {
                for (double len : { 0.1, 0.5 })
                {
                    dataset.push_back({ { 0.0, 0.0, 0.0, 0.0, q, comp, cat, len },{ 0.0, 0.0, 0.0, 0.0, 1.0 } });
                }
            }
        }
    }

    for (int epoch = 0; epoch < 800; ++epoch)
    {
        for (const auto& s : dataset)
        {
            mlp.train(s.x, s.y);
        }
    }
}

template <typename BootstrapFn>
void initMlp(MLP_Parser& mlp, const std::filesystem::path& path, const std::string& tag, BootstrapFn bootstrap)
{
    if (mlp.loadWeights(path))
    {
        std::cout << "[" << tag << "] Poids charges : " << path.filename().string() << "\n";
    }
    else
    {
        bootstrap(mlp);
        mlp.saveWeights(path);
        std::cout << "[" << tag << "] Initialisation sauvegardee : " << path.filename().string() << "\n";
    }
}

std::string normalizeCmd(const std::string& raw)
{
    size_t start = 0;
    while (start < raw.size() && std::isspace(static_cast<unsigned char>(raw[start])))
        ++start;

    size_t end = raw.size();
    while (end > start && std::isspace(static_cast<unsigned char>(raw[end - 1])))
        --end;

    std::string out;
    out.reserve(end - start);
    for (size_t i = start; i < end; ++i)
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(raw[i]))));

    return out;
}

void printIntentScores(const std::vector<double>& intentScores)
{
    std::cout << "[MLP #2] Combat:" << std::fixed << std::setprecision(2) << intentScores[0]
        << " | Survie:" << intentScores[1]
        << " | Mobilite:" << intentScores[2]
        << " | Utilitaire:" << intentScores[3]
        << " | General:" << intentScores[4] << "\n";
}

void printStats(const EntityEntry& entity, const std::vector<double>& intentScores, const std::unordered_map<std::string, std::string>& locDict, const CatalogData& catalog)
{
    std::cout << "\n--- " << entity.displayName << " (" << entity.filePath.filename().string() << ") ---\n";

    std::string stats = ExtractInfos::extractStatsByIntent(entity.filePath, intentScores, locDict, catalog);
    if (stats.empty())
        std::cout << "  (Aucune statistique correspondante trouvee)\n";
    else
        std::cout << stats;
}

void printComparison(const EntityEntry& entityA, const EntityEntry& entityB, const std::vector<double>& intentScores, const std::unordered_map<std::string, std::string>& locDict, const CatalogData& catalog)
{
    std::cout << "\n";
    std::string comp = ExtractInfos::compareEntities(entityA.filePath, entityA.displayName, entityB.filePath, entityB.displayName, intentScores, locDict, catalog);
    if (comp.empty())
        std::cout << "  (Impossible de comparer ces deux fichiers)\n";
    else
        std::cout << comp;
}

void displaySingleResults(const SearchSession& session, const std::unordered_map<std::string, std::string>& locDict, const CatalogData& catalog)
{
    std::cout << "Top " << session.displayCountA << " sur " << session.resultsA.size() << " candidats :\n";
    for (size_t i = 0; i < session.displayCountA; ++i)
    {
        std::cout << "  [" << i << "] (" << std::fixed << std::setprecision(2) << session.resultsA[i].score << ") "
            << session.resultsA[i].displayName << " -> " << session.resultsA[i].filePath.filename().string() << "\n";
    }

    printIntentScores(session.intentScores);
    printStats(session.resultsA[0], session.intentScores, locDict, catalog);
}

void displayComparisonResults(const SearchSession& session, const std::unordered_map<std::string, std::string>& locDict, const CatalogData& catalog)
{
    std::cout << "Candidats #1 (" << session.resultsA.size() << " trouves) :\n";
    for (size_t i = 0; i < session.displayCountA; ++i)
    {
        std::cout << "  [a" << i << "] (" << std::fixed << std::setprecision(2) << session.resultsA[i].score << ") "
            << session.resultsA[i].displayName << " -> " << session.resultsA[i].filePath.filename().string() << "\n";
    }

    std::cout << "Candidats #2 (" << session.resultsB.size() << " trouves) :\n";
    for (size_t i = 0; i < session.displayCountB; ++i)
    {
        std::cout << "  [b" << i << "] (" << std::fixed << std::setprecision(2) << session.resultsB[i].score << ") "
            << session.resultsB[i].displayName << " -> " << session.resultsB[i].filePath.filename().string() << "\n";
    }

    printIntentScores(session.intentScores);
    printComparison(session.resultsA[0], session.resultsB[0], session.intentScores, locDict, catalog);
}

bool tryHandleComparisonCandidateChoice(const std::string& cmd, SearchSession& session, MLP_Parser& mlp1, const std::unordered_map<std::string, std::string>& locDict, const CatalogData& catalog, const std::filesystem::path& searchWeightsPath)
{
    if (!session.isComparison || cmd.size() < 2 || (cmd[0] != 'a' && cmd[0] != 'b'))
        return false;

    bool isDigits = std::all_of(cmd.begin() + 1, cmd.end(), [](unsigned char c)
        {
            return std::isdigit(c);
        });
    if (!isDigits)
        return false;

    try
    {
        size_t idx = std::stoul(cmd.substr(1));
        if (cmd[0] == 'a' && idx < session.displayCountA)
        {
            if (idx != 0)
            {
                NeuralNetwork::trainMlp1Feedback(mlp1, session.resultsA[0], session.leftQuery, false, 15);
                std::swap(session.resultsA[0], session.resultsA[idx]);
            }
            NeuralNetwork::trainMlp1Feedback(mlp1, session.resultsA[0], session.leftQuery, true, 15);
            mlp1.saveWeights(searchWeightsPath);

            std::cout << "[Feedback] #1 corrige vers [a" << idx << "] : " << session.resultsA[0].displayName << "\n";
            printComparison(session.resultsA[0], session.resultsB[0], session.intentScores, locDict, catalog);
            return true;
        }
        if (cmd[0] == 'b' && idx < session.displayCountB)
        {
            if (idx != 0)
            {
                NeuralNetwork::trainMlp1Feedback(mlp1, session.resultsB[0], session.rightQuery, false, 15);
                std::swap(session.resultsB[0], session.resultsB[idx]);
            }
            NeuralNetwork::trainMlp1Feedback(mlp1, session.resultsB[0], session.rightQuery, true, 15);
            mlp1.saveWeights(searchWeightsPath);

            std::cout << "[Feedback] #2 corrige vers [b" << idx << "] : " << session.resultsB[0].displayName << "\n";
            printComparison(session.resultsA[0], session.resultsB[0], session.intentScores, locDict, catalog);
            return true;
        }
    }
    catch (...)
    {
        return false;
    }

    return false;
}

bool tryHandleFeedback(const std::string& input, SearchSession& session, MLP_Parser& mlp1, MLP_Parser& mlp2, const std::unordered_map<std::string, std::string>& locDict, const CatalogData& catalog, const std::filesystem::path& searchWeightsPath, const std::filesystem::path& intentWeightsPath)
{
    if (session.lastQuery.empty() || session.resultsA.empty())
        return false;

    std::string cmd = normalizeCmd(input);
    if (cmd.empty())
        return false;

    if (tryHandleComparisonCandidateChoice(cmd, session, mlp1, locDict, catalog, searchWeightsPath))
        return true;

    if (cmd == "oui" || cmd == "o" || cmd == "yes" || cmd == "y" || cmd == "+")
    {
        std::vector<double> targetIntent(5, 0.0);
        bool anyActive = false;

        for (size_t i = 0; i < 5 && i < session.intentScores.size(); ++i)
        {
            if (session.intentScores[i] > 0.5)
            {
                targetIntent[i] = 1.0;
                anyActive = true;
            }
        }
        if (!anyActive)
            targetIntent[4] = 1.0;

        if (session.isComparison)
        {
            NeuralNetwork::trainMlp1Feedback(mlp1, session.resultsA[0], session.leftQuery, true, 15);
            NeuralNetwork::trainMlp1Feedback(mlp1, session.resultsB[0], session.rightQuery, true, 15);
        }
        else
        {
            NeuralNetwork::trainMlp1Feedback(mlp1, session.resultsA[0], session.lastQuery, true, 15);
        }
        mlp1.saveWeights(searchWeightsPath);

        NeuralNetwork::trainMlp2Feedback(mlp2, session.lastQuery, targetIntent, 15);
        mlp2.saveWeights(intentWeightsPath);

        std::cout << "[Feedback +] Fichiers et stats valides.\n";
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
        {
            NeuralNetwork::trainMlp1Feedback(mlp1, session.resultsA[0], session.lastQuery, false, 15);
        }
        mlp1.saveWeights(searchWeightsPath);

        std::vector<double> dampenedIntent(5, 0.0);
        for (size_t i = 0; i < 5 && i < session.intentScores.size(); ++i)
            dampenedIntent[i] = (session.intentScores[i] > 0.5) ? 0.05 : session.intentScores[i];

        NeuralNetwork::trainMlp2Feedback(mlp2, session.lastQuery, dampenedIntent, 15);
        mlp2.saveWeights(intentWeightsPath);

        std::cout << "[Feedback -] Resultat penalise.\n";
        return true;
    }

    if (!session.isComparison)
    {
        bool isDigits = std::all_of(cmd.begin(), cmd.end(), [](unsigned char c)
            {
                return std::isdigit(c);
            });

        if (isDigits)
        {
            try
            {
                size_t idx = std::stoul(cmd);
                if (idx < session.displayCountA)
                {
                    if (idx != 0)
                    {
                        NeuralNetwork::trainMlp1Feedback(mlp1, session.resultsA[0], session.lastQuery, false, 15);
                        std::swap(session.resultsA[0], session.resultsA[idx]);
                    }

                    NeuralNetwork::trainMlp1Feedback(mlp1, session.resultsA[0], session.lastQuery, true, 15);
                    mlp1.saveWeights(searchWeightsPath);

                    std::cout << "[Feedback] Corrige vers [" << idx << "] : " << session.resultsA[0].displayName << "\n";
                    printStats(session.resultsA[0], session.intentScores, locDict, catalog);
                    return true;
                }
            }
            catch (...)
            {
                return false;
            }
        }
    }

    return false;
}

void executeQuery(const std::string& input, SearchSession& session, MLP_Parser& mlp1, MLP_Parser& mlp2, const std::unordered_map<std::string, std::string>& locDict, const CatalogData& catalog)
{
    ComparisonQuery compQuery = NeuralNetwork::parseComparisonQuery(input);

    if (compQuery.isComparison)
    {
        auto resA = NeuralNetwork::searchWithMlp1(mlp1, catalog.entries, compQuery.leftQuery);
        auto resB = NeuralNetwork::searchWithMlp1(mlp1, catalog.entries, compQuery.rightQuery);

        if (resA.empty() || resB.empty())
        {
            std::cout << "Impossible de trouver les deux elements a comparer (\"" << compQuery.leftQuery << "\" vs \"" << compQuery.rightQuery << "\").\n";
            return;
        }

        session.isComparison = true;
        session.lastQuery = input;
        session.leftQuery = compQuery.leftQuery;
        session.rightQuery = compQuery.rightQuery;
        session.resultsA = std::move(resA);
        session.resultsB = std::move(resB);
        session.intentScores = mlp2.predict(NeuralNetwork::buildIntentFeatures(input));
        session.displayCountA = std::min<size_t>(5, session.resultsA.size());
        session.displayCountB = std::min<size_t>(5, session.resultsB.size());

        displayComparisonResults(session, locDict, catalog);
        return;
    }

    auto results = NeuralNetwork::searchWithMlp1(mlp1, catalog.entries, input);
    if (results.empty())
    {
        std::cout << "Aucun fichier trouve pour \"" << input << "\".\n";
        return;
    }

    session.isComparison = false;
    session.lastQuery = input;
    session.leftQuery.clear();
    session.rightQuery.clear();
    session.resultsA = std::move(results);
    session.resultsB.clear();
    session.intentScores = mlp2.predict(NeuralNetwork::buildIntentFeatures(input));
    session.displayCountA = std::min<size_t>(15, session.resultsA.size());
    session.displayCountB = 0;

    displaySingleResults(session, locDict, catalog);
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
    std::cout << "[Catalogue] " << catalog.entries.size() << " fichiers prets (" << catalog.byUuid.size() << " UUID indexes).\n";

    MLP_Parser mlp1({ 6, 8, 1 }, 0.12);
    MLP_Parser mlp2({ 8, 12, 5 }, 0.12);
    auto searchWeights = paths.weightsDir / "search_mlp.weights";
    auto intentWeights = paths.weightsDir / "intent_mlp_v2.weights";

    initMlp(mlp1, searchWeights, "MLP #1", bootstrapSearchMlp);
    initMlp(mlp2, intentWeights, "MLP #2", bootstrapIntentMlp);

    SearchSession session;
    std::string input;

    while (true)
    {
        std::cout << "\nRecherche (ou feedback : oui / non / 0..14 / a0..a4 / b0..b4) : ";
        std::getline(std::cin, input);

        if (input == "exit")
            break;
        if (input.empty())
            continue;

        if (tryHandleFeedback(input, session, mlp1, mlp2, locDict, catalog, searchWeights, intentWeights))
            continue;

        executeQuery(input, session, mlp1, mlp2, locDict, catalog);
    }

    return 0;
}