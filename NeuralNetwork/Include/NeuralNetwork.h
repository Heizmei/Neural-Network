#ifndef NEURALNETWORK
#define NEURALNETWORK

#include <unordered_map>
#include <unordered_set>
#include <iomanip>
#include <string>
#include <vector>
#include <iostream>
#include <fstream>
#include <sstream>
#include <algorithm>
#include <filesystem>
#include <cctype>
#include <cmath>
#include "Json/json.hpp"
#include "MLP.h"

using json = nlohmann::json;

struct EntityEntry
{
    std::string displayName;
    std::string internalName;
    std::filesystem::path filePath;
    size_t fileSize = 0;
    double score = 0.0;
};

struct CatalogData
{
    std::vector<EntityEntry> entries;
    std::unordered_map<std::string, std::filesystem::path> byUuid;
    std::unordered_map<std::string, std::filesystem::path> byInternalName;
};

struct ComparisonQuery
{
    bool isComparison = false;
    std::string leftQuery;
    std::string rightQuery;
};

class NeuralNetwork
{
public:
    static std::unordered_map<std::string, std::string> loadLocalization(const std::filesystem::path& subDataDir)
    {
        namespace fs = std::filesystem;
        std::unordered_map<std::string, std::string> dict;
        std::error_code ec;

        fs::path iniPath = subDataDir / "Localization" / "english" / "global.ini";
        if (!fs::exists(iniPath, ec) && fs::exists(subDataDir, ec))
        {
            for (const auto& entry : fs::recursive_directory_iterator(subDataDir, ec))
            {
                if (entry.is_regular_file() && toLowerStr(entry.path().filename().string()) == "global.ini")
                {
                    iniPath = entry.path();
                    break;
                }
            }
        }

        std::ifstream file(iniPath);
        if (!file.is_open())
            return dict;

        dict.reserve(120000);
        std::string line;
        bool firstLine = true;
        while (std::getline(file, line))
        {
            if (firstLine)
            {
                firstLine = false;
                if (line.size() >= 3 && (unsigned char)line[0] == 0xEF && (unsigned char)line[1] == 0xBB && (unsigned char)line[2] == 0xBF)
                    line.erase(0, 3);
            }
            if (!line.empty() && line.back() == '\r')
                line.pop_back();

            size_t eqPos = line.find('=');
            if (eqPos == std::string::npos || eqPos == 0)
                continue;

            std::string key = line.substr(0, eqPos);
            std::string val = line.substr(eqPos + 1);
            if (!key.empty() && key[0] == '@')
                key.erase(0, 1);

            std::string lowerKey = toLowerStr(std::move(key));
            size_t commaPos = lowerKey.find(',');
            if (commaPos != std::string::npos)
                dict[lowerKey.substr(0, commaPos)] = val;
            dict[std::move(lowerKey)] = std::move(val);
        }
        return dict;
    }

    static CatalogData loadRawCatalog(const std::filesystem::path& dataDir, bool forceRebuild = false)
    {
        namespace fs = std::filesystem;
        fs::path cacheFile = dataDir / "raw_catalog_v3.json";
        CatalogData catalog;
        std::error_code ec;

        if (!forceRebuild && fs::exists(cacheFile, ec))
        {
            std::ifstream in(cacheFile);
            json cached = json::parse(in, nullptr, false);
            if (cached.is_array() && !cached.empty())
            {
                catalog.entries.reserve(cached.size());
                catalog.byUuid.reserve(cached.size());
                catalog.byInternalName.reserve(cached.size());

                for (const auto& item : cached)
                {
                    std::string disp = item.value("displayName", "");
                    std::string intern = item.value("internalName", "");
                    std::string uuid = item.value("uuid", "");
                    fs::path fPath(item.value("filePath", ""));
                    size_t fSize = item.value("fileSize", size_t(0));

                    if (!uuid.empty())
                        catalog.byUuid[uuid] = fPath;
                    if (!intern.empty())
                        catalog.byInternalName[toLowerStr(intern)] = fPath;

                    catalog.entries.push_back({ disp, intern, fPath, fSize, 0.0 });
                }
                return catalog;
            }
        }

        std::cout << "[Catalogue] Chargement des traductions...\n";
        auto locDict = loadLocalization(dataDir / "data");

        fs::path entitiesDir = dataDir / "entities";
        if (!fs::exists(entitiesDir, ec))
            return catalog;

        std::cout << "[Catalogue] Indexation globale des fichiers et references...\n";
        catalog.entries.reserve(65000);
        catalog.byUuid.reserve(65000);
        catalog.byInternalName.reserve(65000);
        json cacheJson = json::array();
        size_t scanned = 0;

        for (const auto& entry : fs::recursive_directory_iterator(entitiesDir, ec))
        {
            if (!entry.is_regular_file() || entry.path().extension() != ".json")
                continue;

            std::ifstream f(entry.path(), std::ios::binary);
            if (!f.is_open())
                continue;

            std::string rawContent((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
            size_t bytes = rawContent.size();

            std::string internalName = entry.path().stem().string();
            std::string displayName = extractDisplayNameFast(rawContent, locDict, internalName);
            std::string rootUuid = extractRootUuidFast(rawContent);

            if (!rootUuid.empty())
                catalog.byUuid[rootUuid] = entry.path();
            catalog.byInternalName[toLowerStr(internalName)] = entry.path();

            catalog.entries.push_back({ displayName, internalName, entry.path(), bytes, 0.0 });
            cacheJson.push_back({
                { "displayName", displayName },
                { "internalName", internalName },
                { "uuid", rootUuid },
                { "filePath", entry.path().generic_string() },
                { "fileSize", bytes }
                });

            if (++scanned % 10000 == 0)
                std::cout << "[Catalogue] " << scanned << " fichiers traites...\n";
        }

        std::ofstream out(cacheFile);
        if (out.is_open())
            out << cacheJson.dump();
        return catalog;
    }

    static ComparisonQuery parseComparisonQuery(const std::string& rawQuery)
    {
        ComparisonQuery res;
        std::string lower = " " + toLowerStr(rawQuery) + " ";
        std::string paddedRaw = " " + rawQuery + " ";

        static const std::vector<std::string> directSeparators = {
            " vs. ", " vs ", " versus ", " / "
        };

        for (const auto& sep : directSeparators)
        {
            if (splitBySeparator(lower, paddedRaw, sep, res.leftQuery, res.rightQuery))
            {
                res.isComparison = true;
                return res;
            }
        }

        static const std::vector<std::string> comparisonTriggers = {
            "compar", "differ", "diff ", "contre", "face "
        };

        if (containsAny(lower, comparisonTriggers))
        {
            static const std::vector<std::string> conditionalSeparators = {
                " et ", " and ", " avec ", " with ", " au ", " a "
            };

            for (const auto& sep : conditionalSeparators)
            {
                if (splitBySeparator(lower, paddedRaw, sep, res.leftQuery, res.rightQuery))
                {
                    res.isComparison = true;
                    return res;
                }
            }
        }

        return res;
    }

    static std::vector<double> buildSearchFeatures(const EntityEntry& entry, const std::string& query)
    {
        std::string q = toLowerStr(query);
        std::string disp = toLowerStr(entry.displayName);
        std::string intern = toLowerStr(entry.internalName);
        std::string pathStr = toLowerStr(entry.filePath.generic_string());

        static const std::unordered_set<std::string> ignoreInSearch = {
            "le", "la", "les", "un", "une", "des", "du", "de", "d", "l",
            "donne", "moi", "affiche", "montre", "quel", "quelle", "quels", "quelles",
            "combien", "est", "sont", "a", "au", "aux", "pour", "sur", "avec", "dans", "entre", "et",
            "the", "of", "for", "what", "is", "are", "give", "me", "show", "and", "with",
            "compare", "comparer", "comparaison", "difference", "differences", "diff", "vs", "versus", "face", "contre",
            "stat", "stats", "global", "globale", "globales", "complet", "complete", "fiche", "info", "infos",
            "dps", "degat", "degats", "dgt", "dgts", "damage", "dmg", "alpha",
            "velocite", "velocity", "vel", "cadence", "rpm", "rof", "portee", "range", "puissance",
            "pv", "hp", "vie", "sante", "health", "resistance", "coque", "hull",
            "vitesse", "speed", "scm", "boost", "carburant", "fuel",
            "cargo", "scu", "capacite", "soin", "heal", "signature"
        };

        std::vector<std::string> rawTokens = tokenizeSentence(query);
        std::vector<std::string> tokens;
        for (const auto& t : rawTokens)
        {
            if (t.size() >= 2 && ignoreInSearch.find(t) == ignoreInSearch.end())
                tokens.push_back(t);
        }
        if (tokens.empty())
            tokens = rawTokens;

        bool wordExact = (disp == q || intern == q);
        if (!wordExact)
        {
            for (const auto& tok : tokens)
            {
                if (tok.size() >= 3 && (hasExactWord(disp, tok) || hasExactWord(intern, tok)))
                {
                    wordExact = true;
                    break;
                }
            }
        }

        double exactMatch = wordExact ? 1.0 : 0.0;
        double matchedTokens = 0.0;
        for (const auto& tok : tokens)
        {
            if (disp.find(tok) != std::string::npos || intern.find(tok) != std::string::npos || pathStr.find(tok) != std::string::npos)
                matchedTokens += 1.0;
        }

        double tokenRatio = tokens.empty() ? 0.0 : (matchedTokens / static_cast<double>(tokens.size()));
        double hasDisplayName = (entry.displayName != entry.internalName) ? 1.0 : 0.0;
        double logSize = std::min(1.0, std::log10(static_cast<double>(entry.fileSize) + 1.0) / 5.5);

        static const std::vector<std::string> variantKeywords = {
            "paint", "wreck", "derelict", "skin", "tint", "_ai_", "test", "template", "cinematic",
            "_pir", "pirate", "unmanned", "salvage", "fleetweek", "restoration",
            "valiant", "dunlevy", "controller_", "_scitem_", "_cml_", "dashboard", "seataccess"
        };
        double isVariant = (containsAny(pathStr, variantKeywords) || containsAny(disp, variantKeywords)) ? 1.0 : 0.0;
        double queryWantsVariant = containsAny(q, variantKeywords) ? 1.0 : 0.0;

        return { exactMatch, tokenRatio, hasDisplayName, logSize, isVariant, queryWantsVariant };
    }

    static std::vector<EntityEntry> searchWithMlp1(MLP_Parser& mlp1, const std::vector<EntityEntry>& catalog, const std::string& query)
    {
        std::vector<EntityEntry> results;
        for (const auto& item : catalog)
        {
            std::vector<double> x = buildSearchFeatures(item, query);
            if (x[1] <= 0.0)
                continue;

            EntityEntry copy = item;
            copy.score = mlp1.predict(x)[0];
            results.push_back(std::move(copy));
        }

        std::sort(results.begin(), results.end(), [](const EntityEntry& a, const EntityEntry& b)
            {
                if (std::abs(a.score - b.score) > 0.02)
                    return a.score > b.score;
                return a.internalName.size() < b.internalName.size();
            });
        return results;
    }

    static void trainMlp1Feedback(MLP_Parser& mlp1, const EntityEntry& entry, const std::string& query, bool isRelevant, int iterations)
    {
        std::vector<double> x = buildSearchFeatures(entry, query);
        double target = isRelevant ? 1.0 : 0.05;

        for (int i = 0; i < iterations; ++i)
        {
            mlp1.train(x, { target });
            mlp1.train({ 1.0, 1.0, 1.0, 0.90, 0.0, 0.0 }, { 0.98 });
            mlp1.train({ 0.0, 1.0, 1.0, 0.85, 0.0, 0.0 }, { 0.85 });
        }
    }

    static std::vector<double> buildIntentFeatures(const std::string& query)
    {
        std::vector<std::string> tokens = tokenizeSentence(query);

        static const std::unordered_set<std::string> combatWords = {
            "dps", "degat", "degats", "dgt", "dgts", "damage", "dmg", "alpha", "burst",
            "puissance", "arme", "armes", "weapon", "weapons", "tir", "tirs", "fire",
            "velocite", "velocity", "vel", "projectile", "projectiles", "balle", "balles",
            "cadence", "rpm", "rof", "firerate", "portee", "range", "dispersion", "spread",
            "recul", "recoil", "munition", "munitions", "ammo", "missile", "torpille", "tourelle", "turret"
        };
        static const std::unordered_set<std::string> survivalWords = {
            "pv", "hp", "vie", "sante", "health", "coque", "hull", "bouclier", "boucliers",
            "shield", "shields", "regen", "armure", "armor", "resistance", "protection"
        };
        static const std::unordered_set<std::string> mobilityWords = {
            "vitesse", "speed", "scm", "nav", "boost", "accel", "acceleration",
            "poussee", "thrust", "pitch", "yaw", "roll", "quantum", "qt", "fuel", "carburant"
        };
        static const std::unordered_set<std::string> utilityWords = {
            "cargo", "scu", "soute", "capacite", "capacity", "stockage", "energie", "energy",
            "power", "refroidissement", "cooler", "soin", "heal", "radar", "scan", "signature"
        };
        static const std::unordered_set<std::string> questionWords = {
            "?", "combien", "quel", "quelle", "quels", "quelles", "comment", "quoi",
            "donne", "affiche", "montre", "est", "sont", "what", "how", "give", "show"
        };
        static const std::unordered_set<std::string> comparisonWords = {
            "meilleur", "meilleure", "best", "comparer", "compare", "comparaison", "vs", "versus", "difference", "mieux", "pire"
        };
        static const std::unordered_set<std::string> categoryWords = {
            "vaisseau", "ship", "ships", "armure", "armor", "casque", "helmet",
            "torse", "core", "arme", "weapon", "fusil", "repeater", "composant", "component"
        };

        auto hasMatch = [&](const std::unordered_set<std::string>& dict) -> double
            {
                for (const auto& tok : tokens)
                {
                    if (dict.find(tok) != dict.end())
                        return 1.0;
                }
                return 0.0;
            };

        return {
            hasMatch(combatWords),
            hasMatch(survivalWords),
            hasMatch(mobilityWords),
            hasMatch(utilityWords),
            hasMatch(questionWords),
            hasMatch(comparisonWords),
            hasMatch(categoryWords),
            std::min(1.0, static_cast<double>(tokens.size()) / 10.0)
        };
    }

    static void trainMlp2Feedback(MLP_Parser& mlp2, const std::string& query, const std::vector<double>& targetOutputs, int iterations)
    {
        std::vector<double> inputVec = buildIntentFeatures(query);
        if (inputVec.size() != 8 || targetOutputs.size() != 5)
            return;

        for (int i = 0; i < iterations; ++i)
        {
            mlp2.train(inputVec, targetOutputs);
            mlp2.train({ 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.1 }, { 0.0, 0.0, 0.0, 0.0, 1.0 });
            mlp2.train({ 1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.6 }, { 1.0, 0.0, 0.0, 0.0, 0.0 });
        }
    }

    static std::vector<std::string> tokenizeSentence(const std::string& raw)
    {
        std::string cleaned;
        cleaned.reserve(raw.size() * 2);

        for (size_t i = 0; i < raw.size(); ++i)
        {
            unsigned char c = static_cast<unsigned char>(raw[i]);

            if (c == 0xC3 && i + 1 < raw.size())
            {
                unsigned char next = static_cast<unsigned char>(raw[i + 1]);
                if (next == 0xA9 || next == 0xA8 || next == 0xAA || next == 0xAB ||
                    next == 0x89 || next == 0x88 || next == 0x8A || next == 0x8B)
                {
                    cleaned += 'e';
                    ++i;
                    continue;
                }
                if (next == 0xA0 || next == 0xA2 || next == 0xA4 ||
                    next == 0x80 || next == 0x82 || next == 0x84)
                {
                    cleaned += 'a';
                    ++i;
                    continue;
                }
            }

            if (c == 0x82 || c == 0x8A || c == 0x88 || c == 0xE9 || c == 0xE8 || c == 0xEA)
            {
                cleaned += 'e';
                continue;
            }
            if (c == 0x85 || c == 0x83 || c == 0xE0 || c == 0xE2)
            {
                cleaned += 'a';
                continue;
            }

            char lower = static_cast<char>(std::tolower(c));
            if (lower == '?')
                cleaned += " ? ";
            else if (lower == '\'' || lower == '"' || lower == ',' || lower == '.' ||
                lower == '!' || lower == ';' || lower == ':' || lower == '(' ||
                lower == ')' || lower == '-' || lower == '_')
                cleaned += ' ';
            else
                cleaned += lower;
        }

        std::vector<std::string> tokens;
        std::istringstream iss(cleaned);
        std::string word;
        while (iss >> word)
            tokens.push_back(word);
        return tokens;
    }

    static bool containsAny(const std::string& haystack, const std::vector<std::string>& needles)
    {
        for (const auto& n : needles)
        {
            if (haystack.find(n) != std::string::npos)
                return true;
        }
        return false;
    }

    static std::string toLowerStr(std::string s)
    {
        std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c)
            {
                return static_cast<char>(std::tolower(c));
            });
        return s;
    }

private:
    static std::string trimStr(const std::string& s)
    {
        size_t start = 0;
        while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start])))
            ++start;
        size_t end = s.size();
        while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1])))
            --end;
        return s.substr(start, end - start);
    }

    static bool splitBySeparator(const std::string& lowerPadded, const std::string& rawPadded, const std::string& sep, std::string& outLeft, std::string& outRight)
    {
        size_t pos = lowerPadded.find(sep);
        if (pos == std::string::npos)
            return false;

        std::string left = trimStr(rawPadded.substr(0, pos));
        std::string right = trimStr(rawPadded.substr(pos + sep.size()));
        if (left.empty() || right.empty())
            return false;

        outLeft = left;
        outRight = right;
        return true;
    }

    static std::string extractRootUuidFast(const std::string& rawJson)
    {
        size_t limit = std::min<size_t>(rawJson.size(), 1024);
        std::string head = rawJson.substr(0, limit);

        for (const char* tag : { "\"__id\"", "\"id\"", "\"Id\"", "\"ID\"" })
        {
            size_t pos = head.find(tag);
            if (pos == std::string::npos)
                continue;

            size_t colon = head.find(':', pos);
            if (colon == std::string::npos)
                continue;

            size_t q1 = head.find('"', colon + 1);
            if (q1 == std::string::npos)
                continue;

            size_t q2 = head.find('"', q1 + 1);
            if (q2 != std::string::npos && (q2 - q1 - 1) == 36)
            {
                std::string candidate = head.substr(q1 + 1, 36);
                if (candidate[8] == '-' && candidate[13] == '-' && candidate[18] == '-' && candidate[23] == '-')
                    return toLowerStr(candidate);
            }
        }
        return "";
    }

    static std::string extractDisplayNameFast(const std::string& rawJson, const std::unordered_map<std::string, std::string>& locDict, const std::string& fallbackStem)
    {
        if (locDict.empty())
            return fallbackStem;

        for (const char* field : { "\"displayName\"", "\"DisplayName\"", "\"name\"", "\"Name\"" })
        {
            size_t pos = 0;
            while ((pos = rawJson.find(field, pos)) != std::string::npos)
            {
                pos += std::char_traits<char>::length(field);
                size_t colon = rawJson.find(':', pos);
                if (colon == std::string::npos)
                    break;

                size_t quoteStart = rawJson.find('"', colon + 1);
                if (quoteStart == std::string::npos)
                    break;

                if (quoteStart + 1 < rawJson.size() && rawJson[quoteStart + 1] == '@')
                {
                    size_t quoteEnd = rawJson.find('"', quoteStart + 2);
                    if (quoteEnd != std::string::npos)
                    {
                        std::string key = toLowerStr(rawJson.substr(quoteStart + 2, quoteEnd - (quoteStart + 2)));
                        if (key != "loc_empty" && key != "loc_uninitialized")
                        {
                            auto it = locDict.find(key);
                            if (it != locDict.end() && !it->second.empty())
                                return it->second;
                        }
                    }
                }
                pos = quoteStart + 1;
            }
        }
        return fallbackStem;
    }

    static bool hasExactWord(const std::string& text, const std::string& word)
    {
        if (word.empty())
            return false;
        size_t pos = text.find(word);
        while (pos != std::string::npos)
        {
            bool leftOk = (pos == 0) || !std::isalnum(static_cast<unsigned char>(text[pos - 1]));
            bool rightOk = (pos + word.size() == text.size()) || !std::isalnum(static_cast<unsigned char>(text[pos + word.size()]));
            if (leftOk && rightOk)
                return true;
            pos = text.find(word, pos + 1);
        }
        return false;
    }
};

#endif