#pragma once
#include <atomic>
#include <mutex>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>
#include "PathResolver.h"
#include "CatalogTypes.h"
#include "MLP.h"
struct AppState
{
    AppPaths paths;
    CatalogData catalog;
    std::unordered_map<std::string, std::string> localization;
    std::unique_ptr<MLP_Parser> searchMlp;
    std::unique_ptr<MLP_Parser> intentMlp;
    std::atomic<bool> ready = false;
    std::atomic<bool> failed = false;
    std::mutex statusMutex;
    std::string status = "Initialisation...";
    std::string error;
};

struct SearchSession
{
    bool comparison = false;
    std::string query;
    std::string leftQuery;
    std::string rightQuery;
    std::vector<EntityEntry> leftResults;
    std::vector<EntityEntry> rightResults;
    std::vector<double> intent;
    int selectedLeft = 0;
    int selectedRight = 0;
    std::string report;
};
