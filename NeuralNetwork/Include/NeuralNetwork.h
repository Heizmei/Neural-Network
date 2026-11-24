#ifndef NEURALNETWORK
#define NEURALNETWORK

#include <unordered_map>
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

struct EntityEntry {
    std::string displayName;
    std::string internalName;
    std::filesystem::path filePath;
    size_t fileSize = 0;
    double score = 0.0;
};

class NeuralNetwork {
public:
    static std::unordered_map<std::string, std::string> loadLocalization(const std::filesystem::path& subDataDir) {
        namespace fs = std::filesystem;
        std::unordered_map<std::string, std::string> dict;
        std::error_code ec;

        fs::path iniPath = subDataDir / "Localization" / "english" / "global.ini";
        if (!fs::exists(iniPath, ec) && fs::exists(subDataDir, ec)) {
            for (const auto& entry : fs::recursive_directory_iterator(subDataDir, ec)) {
                if (entry.is_regular_file() && toLowerStr(entry.path().filename().string()) == "global.ini") {
                    iniPath = entry.path();
                    break;
                }
            }
        }

        std::ifstream file(iniPath);
        if (!file.is_open()) return dict;

        dict.reserve(120000);
        std::string line;
        bool firstLine = true;
        while (std::getline(file, line)) {
            if (firstLine) {
                firstLine = false;
                if (line.size() >= 3 && (unsigned char)line[0] == 0xEF &&
                    (unsigned char)line[1] == 0xBB && (unsigned char)line[2] == 0xBF) {
                    line.erase(0, 3);
                }
            }
            if (!line.empty() && line.back() == '\r') line.pop_back();

            size_t eqPos = line.find('=');
            if (eqPos == std::string::npos || eqPos == 0) continue;

            std::string key = line.substr(0, eqPos);
            std::string val = line.substr(eqPos + 1);
            if (!key.empty() && key[0] == '@') key.erase(0, 1);

            std::string lowerKey = toLowerStr(std::move(key));
            // Retire le marqueur de contexte CIG (",P", ",S", etc.) pour correspondre aux cles "@..." des JSON
            size_t commaPos = lowerKey.find(',');
            if (commaPos != std::string::npos) {
                dict[lowerKey.substr(0, commaPos)] = val;
            }
            dict[std::move(lowerKey)] = std::move(val);
        }
        return dict;
    }

    static std::vector<EntityEntry> loadRawCatalog(const std::filesystem::path& dataDir, bool forceRebuild = false) {
        namespace fs = std::filesystem;
        fs::path cacheFile = dataDir / "raw_catalog_v2.json";
        std::vector<EntityEntry> catalog;
        std::error_code ec;

        if (!forceRebuild && fs::exists(cacheFile, ec)) {
            std::ifstream in(cacheFile);
            json cached = json::parse(in, nullptr, false);
            if (cached.is_array() && !cached.empty()) {
                catalog.reserve(cached.size());
                for (const auto& item : cached) {
                    catalog.push_back({
                        item.value("displayName", ""),
                        item.value("internalName", ""),
                        fs::path(item.value("filePath", "")),
                        item.value("fileSize", size_t(0)),
                        0.0
                        });
                }
                return catalog;
            }
        }

        std::cout << "[Catalogue] Chargement des traductions...\n";
        auto locDict = loadLocalization(dataDir / "data");

        fs::path entitiesDir = dataDir / "entities";
        if (!fs::exists(entitiesDir, ec)) return catalog;

        std::cout << "[Catalogue] Indexation rapide des fichiers bruts...\n";
        catalog.reserve(65000);
        json cacheJson = json::array();
        size_t scanned = 0;

        for (const auto& entry : fs::recursive_directory_iterator(entitiesDir, ec)) {
            if (!entry.is_regular_file() || entry.path().extension() != ".json") continue;

            std::ifstream f(entry.path(), std::ios::binary);
            if (!f.is_open()) continue;

            std::string rawContent((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
            size_t bytes = rawContent.size();

            std::string internalName = entry.path().stem().string();
            std::string displayName = extractDisplayNameFast(rawContent, locDict, internalName);

            catalog.push_back({ displayName, internalName, entry.path(), bytes, 0.0 });
            cacheJson.push_back({
                { "displayName", displayName },
                { "internalName", internalName },
                { "filePath", entry.path().generic_string() },
                { "fileSize", bytes }
                });

            if (++scanned % 10000 == 0) {
                std::cout << "[Catalogue] " << scanned << " fichiers traites...\n";
            }
        }

        std::ofstream out(cacheFile);
        if (out.is_open()) out << cacheJson.dump();
        return catalog;
    }

    static std::vector<double> buildSearchFeatures(const EntityEntry& entry, const std::string& query) {
        std::string q = toLowerStr(query);
        std::string disp = toLowerStr(entry.displayName);
        std::string intern = toLowerStr(entry.internalName);
        std::string pathStr = toLowerStr(entry.filePath.generic_string());

        // 1. Correspondance exacte ou mot entier exact dans le nom affiche (ex: "morozov" dans "Morozov-SH Core")
        double exactMatch = (disp == q || intern == q || hasExactWord(disp, q)) ? 1.0 : 0.0;

        // 2. Proportion des mots de la requete presents
        std::vector<std::string> tokens = splitWords(q);
        double matchedTokens = 0.0;
        for (const auto& tok : tokens) {
            if (disp.find(tok) != std::string::npos ||
                intern.find(tok) != std::string::npos ||
                pathStr.find(tok) != std::string::npos) {
                matchedTokens += 1.0;
            }
        }
        double tokenRatio = tokens.empty() ? 0.0 : (matchedTokens / static_cast<double>(tokens.size()));

        // 3. Possede un vrai nom traduit depuis global.ini
        double hasDisplayName = (entry.displayName != entry.internalName) ? 1.0 : 0.0;

        // 4. Taille logarithmique du fichier
        double logSize = std::min(1.0, std::log10(static_cast<double>(entry.fileSize) + 1.0) / 5.5);

        // 5. Variante/sous-objet (peinture, epave, test, IA, skin)
        static const std::vector<std::string> variantKeywords = {
            "paint", "wreck", "derelict", "skin", "tint", "_ai_", "test", "template", "cinematic"
        };
        double isVariant = (containsAny(pathStr, variantKeywords) || containsAny(disp, variantKeywords)) ? 1.0 : 0.0;

        // 6. L'utilisateur a explicitement demande une variante
        double queryWantsVariant = containsAny(q, variantKeywords) ? 1.0 : 0.0;

        return { exactMatch, tokenRatio, hasDisplayName, logSize, isVariant, queryWantsVariant };
    }

    static std::vector<EntityEntry> searchWithMlp1(MLP_Parser& mlp1,
        const std::vector<EntityEntry>& catalog,
        const std::string& query) {
        std::vector<EntityEntry> results;
        for (const auto& item : catalog) {
            std::vector<double> x = buildSearchFeatures(item, query);
            if (x[1] <= 0.0) continue;

            EntityEntry copy = item;
            copy.score = mlp1.predict(x)[0];
            results.push_back(std::move(copy));
        }

        std::sort(results.begin(), results.end(), [](const EntityEntry& a, const EntityEntry& b) {
            return a.score > b.score;
            });
        return results;
    }

    static void trainMlp1Feedback(MLP_Parser& mlp1,
        const EntityEntry& entry,
        const std::string& query,
        bool isRelevant,
        int iterations = 15) {
        std::vector<double> x = buildSearchFeatures(entry, query);
        double target = isRelevant ? 1.0 : 0.05;

        for (int i = 0; i < iterations; ++i) {
            mlp1.train(x, { target });
            mlp1.train({ 1.0, 1.0, 1.0, 0.90, 0.0, 0.0 }, { 0.98 });
            mlp1.train({ 0.0, 1.0, 1.0, 0.85, 0.0, 0.0 }, { 0.85 });
        }
    }

private:
    static std::string extractDisplayNameFast(const std::string& rawJson,
        const std::unordered_map<std::string, std::string>& locDict,
        const std::string& fallbackStem) {
        if (locDict.empty()) return fallbackStem;

        for (const char* field : { "\"displayName\"", "\"DisplayName\"", "\"name\"", "\"Name\"" }) {
            size_t pos = 0;
            while ((pos = rawJson.find(field, pos)) != std::string::npos) {
                pos += std::char_traits<char>::length(field);
                size_t colon = rawJson.find(':', pos);
                if (colon == std::string::npos) break;

                size_t quoteStart = rawJson.find('"', colon + 1);
                if (quoteStart == std::string::npos) break;

                if (quoteStart + 1 < rawJson.size() && rawJson[quoteStart + 1] == '@') {
                    size_t quoteEnd = rawJson.find('"', quoteStart + 2);
                    if (quoteEnd != std::string::npos) {
                        std::string key = toLowerStr(rawJson.substr(quoteStart + 2, quoteEnd - (quoteStart + 2)));
                        if (key != "loc_empty" && key != "loc_uninitialized") {
                            auto it = locDict.find(key);
                            if (it != locDict.end() && !it->second.empty()) {
                                return it->second;
                            }
                        }
                    }
                }
                pos = quoteStart + 1;
            }
        }
        return fallbackStem;
    }

    static bool hasExactWord(const std::string& text, const std::string& word) {
        if (word.empty()) return false;
        size_t pos = text.find(word);
        while (pos != std::string::npos) {
            bool leftOk = (pos == 0) || !std::isalnum(static_cast<unsigned char>(text[pos - 1]));
            bool rightOk = (pos + word.size() == text.size()) || !std::isalnum(static_cast<unsigned char>(text[pos + word.size()]));
            if (leftOk && rightOk) return true;
            pos = text.find(word, pos + 1);
        }
        return false;
    }

    static bool containsAny(const std::string& haystack, const std::vector<std::string>& needles) {
        for (const auto& n : needles) {
            if (haystack.find(n) != std::string::npos) return true;
        }
        return false;
    }

    static std::vector<std::string> splitWords(const std::string& text) {
        std::vector<std::string> words;
        std::istringstream iss(text);
        std::string w;
        while (iss >> w) words.push_back(w);
        return words;
    }

    static std::string toLowerStr(std::string s) {
        std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
            return static_cast<char>(std::tolower(c));
            });
        return s;
    }
};

#endif