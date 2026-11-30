#ifndef NEURALNETWORK
#define NEURALNETWORK

#include <unordered_set>
#include <string>
#include <vector>
#include <algorithm>
#include <cmath>
#include "CatalogTypes.h"
#include "CatalogLoader.h"
#include "MLP.h"

class NeuralNetwork
{
public:
    static std::unordered_map<std::string, std::string> loadLocalization(const std::filesystem::path& subDataDir)
    {
        return CatalogLoader::loadLocalization(subDataDir);
    }

    static CatalogData loadRawCatalog(const std::filesystem::path& dataDir, bool forceRebuild = false)
    {
        return CatalogLoader::loadRawCatalog(dataDir, forceRebuild);
    }

    static bool hasShopIntent(const std::string& query)
    {
        static const std::unordered_set<std::string> shopWords = {
            "acheter", "achat", "achete", "ou", "oou", "where", "buy", "purchase",
            "shop", "shops", "magasin", "magasins", "boutique", "boutiques",
            "prix", "price", "prices", "cout", "cost", "auec", "uec",
            "vend", "vendu", "vendeur", "louer", "location", "rent", "rental"
        };
        for (const auto& tok : TextUtils::tokenizeSentence(query))
        {
            if (shopWords.find(tok) != shopWords.end())
                return true;
        }
        return false;
    }

    static ComparisonQuery parseComparisonQuery(const std::string& rawQuery)
    {
        ComparisonQuery res;
        std::string lower = " " + TextUtils::toLowerStr(rawQuery) + " ";
        std::string paddedRaw = " " + rawQuery + " ";

        for (const std::string& sep : { " vs. ", " vs ", " versus ", " / " })
        {
            if (splitBySeparator(lower, paddedRaw, sep, res.leftQuery, res.rightQuery))
            {
                res.isComparison = true;
                return res;
            }
        }

        if (TextUtils::containsAny(lower, { "compar", "differ", "diff ", "contre", "face " }))
        {
            for (const std::string& sep : { " et ", " and ", " avec ", " with ", " au ", " a " })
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
        std::string q = TextUtils::toLowerStr(query);
        std::string disp = TextUtils::toLowerStr(entry.displayName);
        std::string intern = TextUtils::toLowerStr(entry.internalName);
        std::string pathStr = TextUtils::toLowerStr(entry.filePath.generic_string());

        static const std::unordered_set<std::string> ignoreInSearch = {
            "le", "la", "les", "un", "une", "des", "du", "de", "d", "l",
            "donne", "moi", "trouve", "affiche", "montre", "quel", "quelle", "quels", "quelles",
            "combien", "est", "ce", "que", "je", "peux", "sont", "a", "au", "aux", "pour", "sur", "avec", "dans", "entre", "et",
            "the", "of", "for", "what", "is", "are", "can", "i", "give", "me", "find", "show", "and", "with",
            "compare", "comparer", "comparaison", "difference", "differences", "diff", "vs", "versus", "face", "contre",
            "acheter", "achat", "achete", "ou", "oou", "where", "buy", "purchase",
            "magasin", "magasins", "boutique", "boutiques", "prix", "price", "cout", "auec",
            "vend", "vendu", "louer", "rent", "stat", "stats", "global", "globale", "globales", "complet", "complete", "fiche", "info", "infos",
            "dps", "degat", "degats", "dgt", "dgts", "damage", "dmg", "alpha", "velocite", "velocity", "vel", "cadence", "rpm", "rof", "portee", "range", "puissance",
            "pv", "hp", "vie", "sante", "health", "resistance", "coque", "hull", "vitesse", "speed", "scm", "boost", "carburant", "fuel", "cargo", "scu", "capacite", "soin", "heal", "signature"
        };

        std::vector<std::string> rawTokens = TextUtils::tokenizeSentence(query);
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
                if (tok.size() >= 3 && (TextUtils::hasExactWord(disp, tok) || TextUtils::hasExactWord(intern, tok)))
                {
                    wordExact = true;
                    break;
                }
            }
        }

        double matchedTokens = 0.0;
        for (const auto& tok : tokens)
        {
            if (disp.find(tok) != std::string::npos || intern.find(tok) != std::string::npos || pathStr.find(tok) != std::string::npos)
                matchedTokens += 1.0;
        }

        double tokenRatio = tokens.empty() ? 0.0 : (matchedTokens / static_cast<double>(tokens.size()));
        bool genericPlaceholder = (disp == intern || disp == "<= placeholder =>" || disp == "slot" || disp == "internal tank" || disp == "power on" || disp == "ejection");
        double hasDisplayName = genericPlaceholder ? 0.0 : 1.0;
        double logSize = std::min(1.0, std::log10(static_cast<double>(entry.fileSize) + 1.0) / 5.5);

        static const std::vector<std::string> variantKeywords = {
            "paint", "wreck", "derelict", "skin", "tint", "_ai_", "test", "template", "cinematic",
            "_pir", "pirate", "unmanned", "salvage", "fleetweek", "restoration",
            "valiant", "dunlevy", "controller_", "_scitem_", "_cml_", "dashboard", "seataccess",
            "_turret", "_thruster", "htnk_", "qtnk_", "intk_", "armr_", "radar_display", "_seat_",
            "dockingtube", "shipatcdatamanager", "chevron_", "placeholder"
        };
        double isVariant = (TextUtils::containsAny(pathStr, variantKeywords) || TextUtils::containsAny(disp, variantKeywords)) ? 1.0 : 0.0;
        double queryWantsVariant = TextUtils::containsAny(q, variantKeywords) ? 1.0 : 0.0;

        return { wordExact ? 1.0 : 0.0, tokenRatio, hasDisplayName, logSize, isVariant, queryWantsVariant };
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
            double pred = mlp1.predict(x)[0];
            if (x[4] > 0.5 && x[5] < 0.5)
                pred *= 0.45;
            if (x[2] < 0.5)
                pred *= 0.65;
            copy.score = pred;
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
        std::vector<std::string> tokens = TextUtils::tokenizeSentence(query);
        auto hasMatch = [&](const std::unordered_set<std::string>& dict) -> double
            {
                for (const auto& tok : tokens)
                    if (dict.find(tok) != dict.end())
                        return 1.0;
                return 0.0;
            };

        return {
            hasMatch({ "dps", "degat", "degats", "dgt", "dgts", "damage", "dmg", "alpha", "burst", "puissance", "arme", "armes", "weapon", "weapons", "tir", "tirs", "fire", "velocite", "velocity", "vel", "projectile", "projectiles", "balle", "balles", "cadence", "rpm", "rof", "firerate", "portee", "range", "dispersion", "spread", "recul", "recoil", "munition", "munitions", "ammo", "missile", "torpille", "tourelle", "turret" }),
            hasMatch({ "pv", "hp", "vie", "sante", "health", "coque", "hull", "bouclier", "boucliers", "shield", "shields", "regen", "armure", "armor", "resistance", "protection" }),
            hasMatch({ "vitesse", "speed", "scm", "nav", "boost", "accel", "acceleration", "poussee", "thrust", "pitch", "yaw", "roll", "quantum", "qt", "fuel", "carburant" }),
            hasMatch({ "cargo", "scu", "soute", "capacite", "capacity", "stockage", "energie", "energy", "power", "refroidissement", "cooler", "soin", "heal", "radar", "scan", "signature" }),
            hasMatch({ "?", "combien", "quel", "quelle", "quels", "quelles", "comment", "quoi", "donne", "affiche", "montre", "est", "sont", "what", "how", "give", "show", "ou", "oou", "where" }),
            hasMatch({ "meilleur", "meilleure", "best", "comparer", "compare", "comparaison", "vs", "versus", "difference", "mieux", "pire" }),
            hasMatch({ "vaisseau", "ship", "ships", "armure", "armor", "casque", "helmet", "torse", "core", "arme", "weapon", "fusil", "repeater", "composant", "component" }),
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

private:
    static bool splitBySeparator(const std::string& lowerPadded, const std::string& rawPadded, const std::string& sep, std::string& outLeft, std::string& outRight)
    {
        size_t pos = lowerPadded.find(sep);
        if (pos == std::string::npos)
            return false;
        std::string left = TextUtils::trimStr(rawPadded.substr(0, pos));
        std::string right = TextUtils::trimStr(rawPadded.substr(pos + sep.size()));
        if (left.empty() || right.empty())
            return false;
        outLeft = left;
        outRight = right;
        return true;
    }
};

#endif