#include "AppController.h"
#include "DataExtractor.h"
#include "NeuralNetwork.h"
#include "ExtractInfoFromJson.h"
#include <algorithm>
#include <stdexcept>
void SetStatus(AppState& state, const std::string& value)
{
    std::lock_guard<std::mutex> lock(state.statusMutex);
    state.status = value;
}

static void BootstrapSearchMlp(MLP_Parser& mlp)
{
    struct Sample { std::vector<double> x; double y; };
    const std::vector<Sample> samples = {
        {{1,1,1,.95,0,0},.99}, {{1,1,1,.72,0,0},.92}, {{0,1,1,.85,0,0},.82},
        {{0,.5,1,.75,0,0},.55}, {{1,1,1,.62,1,0},.20}, {{0,1,1,.62,1,0},.15},
        {{0,1,1,.62,1,1},.95}, {{0,1,0,.45,0,0},.25}
    };
    for (int epoch = 0; epoch < 1000; ++epoch)
        for (const auto& sample : samples)
            mlp.train(sample.x, { sample.y });
}

static void BootstrapIntentMlp(MLP_Parser& mlp)
{
    struct Sample { std::vector<double> x; std::vector<double> y; };
    std::vector<Sample> samples;
    for (int category = 0; category < 4; ++category)
    {
        std::vector<double> target(5, 0.0); target[category] = 1.0;
        for (double question : {0.0, 1.0}) for (double comparison : {0.0, 1.0})
            for (double categoryFlag : {0.0, 1.0}) for (double length : {.3, .7})
            {
                std::vector<double> input = {0,0,0,0,question,comparison,categoryFlag,length};
                input[category] = 1.0; samples.push_back({input,target});
            }
    }
    for (double question : {0.0,1.0})
        for (double comparison : {0.0,1.0})
        for (double category : {0.0,1.0})
            for (double length : {.1,.5})
            samples.push_back({{0,0,0,0,question,comparison,category,length},{0,0,0,0,1}});
    for (int epoch = 0; epoch < 800; ++epoch)
        for (const auto& sample : samples) mlp.train(sample.x, sample.y);
}

template<typename Bootstrap>
static void InitMlp(MLP_Parser& mlp, const std::filesystem::path& path, Bootstrap bootstrap)
{
    if (!mlp.loadWeights(path)) {
        bootstrap(mlp);
        mlp.saveWeights(path);
    }
}

void UpdateReport(SearchSession& session, const AppState& state)
{
    if (session.comparison)
    {
        if (session.leftResults.empty() || session.rightResults.empty()) {
            session.report.clear();
            return;
        }
        const auto& left = session.leftResults[session.selectedLeft];
        const auto& right = session.rightResults[session.selectedRight];
        session.report = ExtractInfos::compareEntities(left.filePath, left.displayName, right.filePath, right.displayName, session.intent, state.localization, state.catalog);
    }
    else if (!session.leftResults.empty())
    {
        const auto& item = session.leftResults[session.selectedLeft];
        session.report = ExtractInfos::extractStatsByIntent(item.filePath, session.intent, state.localization, state.catalog);
    }
}

bool RunSearch(SearchSession& session, AppState& state, const char* rawQuery)
{
    std::string query = TextUtils::trimStr(rawQuery);
    if (query.empty())
        return false;
    session = SearchSession{};
    session.query = query;
    ComparisonQuery comparison = NeuralNetwork::parseComparisonQuery(query);
    session.comparison = comparison.isComparison;
    if (session.comparison)
    {
        session.leftQuery = comparison.leftQuery;
        session.rightQuery = comparison.rightQuery;
        session.leftResults = NeuralNetwork::searchWithMlp1(*state.searchMlp, state.catalog.entries, session.leftQuery);
        session.rightResults = NeuralNetwork::searchWithMlp1(*state.searchMlp, state.catalog.entries, session.rightQuery);
        if (session.leftResults.empty() || session.rightResults.empty()) 
            return false;
    }
    else
    {
        session.leftResults = NeuralNetwork::searchWithMlp1(*state.searchMlp, state.catalog.entries, query);
        if (session.leftResults.empty()) 
            return false;
    }
    session.intent = state.intentMlp->predict(NeuralNetwork::buildIntentFeatures(query));
    UpdateReport(session, state);
    return true;
}

void TrainFeedback(SearchSession& session, AppState& state, bool accepted)
{
    if (session.leftResults.empty())
        return;
    const auto& left = session.leftResults[session.selectedLeft];
    NeuralNetwork::trainMlp1Feedback(*state.searchMlp, left, session.comparison ? session.leftQuery : session.query, accepted, 15);
    if (session.comparison && !session.rightResults.empty())
        NeuralNetwork::trainMlp1Feedback(*state.searchMlp, session.rightResults[session.selectedRight], session.rightQuery, accepted, 15);
    state.searchMlp->saveWeights(state.paths.weightsDir / "search_mlp.weights");
    std::vector<double> target(5, 0.0);
    if (accepted)
    {
        bool any = false;
        for (size_t i = 0; i < target.size() && i < session.intent.size(); ++i)
            if (session.intent[i] > .5) { target[i] = 1.0; any = true; }
        if (!any) 
            target[4] = 1.0;
    }
    else
        for (size_t i = 0; i < target.size() && i < session.intent.size(); ++i)
            target[i] = session.intent[i] > .5 ? .05 : session.intent[i];
    NeuralNetwork::trainMlp2Feedback(*state.intentMlp, session.query, target, 15);
    state.intentMlp->saveWeights(state.paths.weightsDir / "intent_mlp_v2.weights");
}
void InitializeApp(AppState& state)
{
    try
    {
        SetStatus(state, "Recherche de Star Citizen...");
        state.paths = PathResolver::resolveAll();
        if (state.paths.scDataP4k.empty() || state.paths.starbreakerExe.empty())
            throw std::runtime_error("Selection du jeu ou de StarBreaker annulee.");
        SetStatus(state, "Extraction / mise a jour des donnees du jeu...");
        DataExtractor extractor(state.paths.starbreakerExe.string(), state.paths.scDataP4k.string(), state.paths.dataDir.string());
        if (!extractor.syncGameData())
            throw std::runtime_error("L'extraction des donnees a echoue.");
        SetStatus(state, "Construction du catalogue...");
        state.catalog = NeuralNetwork::loadRawCatalog(state.paths.dataDir);
        if (state.catalog.entries.empty())
            throw std::runtime_error("Aucune entite trouvee dans les donnees extraites.");
        state.localization = NeuralNetwork::loadLocalization(state.paths.dataDir / "data");
        state.searchMlp = std::make_unique<MLP_Parser>(std::vector<int>{6, 8, 1}, .12);
        state.intentMlp = std::make_unique<MLP_Parser>(std::vector<int>{8, 12, 5}, .12);
        InitMlp(*state.searchMlp, state.paths.weightsDir / "search_mlp.weights", BootstrapSearchMlp);
        InitMlp(*state.intentMlp, state.paths.weightsDir / "intent_mlp_v2.weights", BootstrapIntentMlp);
        state.ready = true;
    }
    catch (const std::exception& e)
    {
        state.error = e.what();
        state.failed = true;
    }
}