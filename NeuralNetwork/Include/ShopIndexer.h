#ifndef SHOP_INDEXER_H
#define SHOP_INDEXER_H

#include <string>
#include <vector>
#include <unordered_map>
#include <unordered_set>
#include <filesystem>
#include <fstream>
#include <cctype>
#include "CatalogTypes.h"
#include "Json/json.hpp"

using json = nlohmann::json;

class ShopIndexer
{
public:
    static std::string cleanJsonKey(const std::string& rawKey)
    {
        size_t start = 0;
        while (start < rawKey.size() && (rawKey[start] == '@' || rawKey[start] == '-' || rawKey[start] == '$'))
            ++start;
        return TextUtils::toLowerStr(rawKey.substr(start));
    }

    static std::vector<std::string> extractEntityRootUuids(const json& root)
    {
        std::vector<std::string> found;
        std::unordered_set<std::string> seen;
        collectOwnUuidsAtRoot(root, 0, seen, found);
        return found;
    }

    static std::vector<std::string> extractEntityRootUuids(const std::string& rawJson)
    {
        json root = json::parse(rawJson, nullptr, false);
        if (root.is_discarded())
            return {};
        return extractEntityRootUuids(root);
    }

    static std::vector<std::string> extractXmlRootUuids(const std::string& rawXml)
    {
        std::vector<std::string> found;
        std::unordered_set<std::string> seen;
        size_t limit = std::min<size_t>(rawXml.size(), 1500);
        std::string head = TextUtils::toLowerStr(rawXml.substr(0, limit));

        for (const char* attr : { "__id=", "id=", "guid=", "recordid=", "uuid=" })
        {
            size_t pos = 0;
            size_t attrLen = std::char_traits<char>::length(attr);
            while ((pos = head.find(attr, pos)) != std::string::npos)
            {
                if (pos > 0 && std::isalnum(static_cast<unsigned char>(head[pos - 1])))
                {
                    pos += attrLen;
                    continue;
                }
                size_t q1 = head.find_first_of("\"'", pos + attrLen);
                if (q1 != std::string::npos && (q1 - (pos + attrLen)) <= 2)
                {
                    size_t q2 = head.find(head[q1], q1 + 1);
                    if (q2 != std::string::npos && (q2 - q1 - 1) <= 40)
                    {
                        std::string cand = TextUtils::normalizeUuid(rawXml.substr(q1 + 1, q2 - q1 - 1));
                        if (!cand.empty() && seen.insert(cand).second)
                            found.push_back(std::move(cand));
                    }
                }
                pos += attrLen;
            }
        }
        return found;
    }

    static void indexAllShops(const std::filesystem::path& dataDir, const std::unordered_map<std::string, std::string>& locDict, CatalogData& catalog)
    {
        namespace fs = std::filesystem;
        std::error_code ec;
        std::vector<fs::path> candidateFiles;

        if (fs::exists(dataDir, ec))
        {
            for (const auto& entry : fs::recursive_directory_iterator(dataDir, ec))
            {
                if (entry.is_regular_file() && isShopCandidateFile(entry.path()))
                    candidateFiles.push_back(entry.path());
            }
        }
        if (candidateFiles.empty())
            return;

        std::unordered_map<std::string, RetailProductInfo> retailMap;
        for (const auto& filePath : candidateFiles)
        {
            if (filePath.extension() != ".json")
                continue;
            std::ifstream f(filePath, std::ios::binary);
            if (!f.is_open())
                continue;
            json root = json::parse(f, nullptr, false);
            if (!root.is_discarded())
                extractRetailDefinitions(root, catalog, retailMap);
        }

        std::vector<ShopNodeRecord> allRecords;
        allRecords.reserve(candidateFiles.size());
        std::unordered_map<std::string, size_t> recordIdxByUuid;
        std::unordered_map<std::string, size_t> recordIdxByStem;

        for (const auto& filePath : candidateFiles)
        {
            std::ifstream f(filePath, std::ios::binary);
            if (!f.is_open())
                continue;

            ShopNodeRecord rec;
            rec.internalStem = TextUtils::toLowerStr(filePath.stem().string());
            std::string pathShop, pathLoc;
            extractShopMetadataFromPath(filePath, dataDir, pathShop, pathLoc);

            if (filePath.extension() == ".json")
            {
                json root = json::parse(f, nullptr, false);
                if (root.is_discarded())
                    continue;
                rec.selfUuids = extractEntityRootUuids(root);
                std::unordered_set<std::string> selfUuidSet(rec.selfUuids.begin(), rec.selfUuids.end());
                scanShopFileTree(root, "", "", selfUuidSet, locDict, retailMap, catalog, rec);
            }
            else
            {
                std::string rawXml((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
                rec.selfUuids = extractXmlRootUuids(rawXml);
                scanShopXmlText(rawXml, catalog, retailMap, rec);
            }

            if (rec.shopName.empty())
                rec.shopName = pathShop;
            if (rec.location.empty())
                rec.location = pathLoc;

            size_t idx = allRecords.size();
            for (const auto& u : rec.selfUuids)
                recordIdxByUuid[u] = idx;
            if (!rec.internalStem.empty())
                recordIdxByStem[rec.internalStem] = idx;
            allRecords.push_back(std::move(rec));
        }

        linkAndMergeAllShops(allRecords, recordIdxByUuid, recordIdxByStem, catalog);
    }

private:
    struct RetailProductInfo
    {
        std::string itemKey;
        double buyPrice = 0.0;
        double rentPrice = 0.0;
    };

    struct ShopNodeRecord
    {
        std::vector<std::string> selfUuids;
        std::string internalStem;
        std::string shopName;
        std::string location;
        bool hasExplicitShopName = false;
        std::vector<RetailProductInfo> directProducts;
        std::vector<std::string> linkedUuids;
        std::vector<std::string> linkedStems;
    };

    static void collectOwnUuidsAtRoot(const json& node, int depth, std::unordered_set<std::string>& seen, std::vector<std::string>& out)
    {
        if (depth > 1)
            return;

        if (node.is_object())
        {
            for (auto it = node.begin(); it != node.end(); ++it)
            {
                std::string lk = cleanJsonKey(it.key());
                if (it.value().is_string() && (lk == "__id" || lk == "id" || lk == "guid" || lk == "recordid" || lk == "uuid"))
                {
                    std::string cand = TextUtils::normalizeUuid(it.value().get<std::string>());
                    if (!cand.empty() && seen.insert(cand).second)
                        out.push_back(std::move(cand));
                }
            }
            if (foundOrDeepWrapper(node, depth, seen, out))
                return;
        }
        else if (node.is_array() && node.size() == 1)
        {
            collectOwnUuidsAtRoot(node[0], depth, seen, out);
        }
    }

    static bool foundOrDeepWrapper(const json& node, int depth, std::unordered_set<std::string>& seen, std::vector<std::string>& out)
    {
        if (!out.empty() || depth >= 1)
            return !out.empty();
        if (node.size() <= 3)
        {
            for (auto it = node.begin(); it != node.end(); ++it)
            {
                if (it.value().is_object())
                    collectOwnUuidsAtRoot(it.value(), depth + 1, seen, out);
            }
        }
        return !out.empty();
    }

    static bool isShopCandidateFile(const std::filesystem::path& filePath)
    {
        std::string ext = TextUtils::toLowerStr(filePath.extension().string());
        if (ext != ".json" && ext != ".xml")
            return false;
        std::string p = TextUtils::toLowerStr(filePath.generic_string());
        if (TextUtils::containsAny(p, { "/audio/", "/vfx/", "/sfx/", "/materials/", "/textures/", "/animations/", "/cinematic/", "landinggear", "dashboard", "scitemmanufacturer" }))
            return false;
        return TextUtils::containsAny(p, { "shop", "inventori", "inventory", "store", "kiosk", "retail", "vendor", "terminal", "commodity", "trading", "dealership", "rental", "economy", "merchant", "franchise", "shipyard", "asop" });
    }

    static std::string humanizeToken(const std::string& raw)
    {
        std::string out;
        bool newWord = true;
        for (char c : raw)
        {
            if (c == '_' || c == '-')
            {
                if (!out.empty() && out.back() != ' ')
                    out += ' ';
                newWord = true;
            }
            else if (std::isalnum(static_cast<unsigned char>(c)))
            {
                out += newWord ? static_cast<char>(std::toupper(static_cast<unsigned char>(c))) : c;
                newWord = false;
            }
        }
        return TextUtils::trimStr(out);
    }

    static void extractShopMetadataFromPath(const std::filesystem::path& filePath, const std::filesystem::path& baseDir, std::string& outShopName, std::string& outLocation)
    {
        std::error_code ec;
        std::filesystem::path rel = std::filesystem::relative(filePath, baseDir, ec);
        if (ec)
            rel = filePath.filename();

        static const std::unordered_set<std::string> ignoredFolders = {
            "data", "entities", "libs", "foundry", "records", "shops", "shopinventories", "shoplocations",
            "inventories", "inventory", "retailproducts", "stores", "kiosks", "scitem", "stanton", "pyro"
        };

        std::vector<std::string> parts;
        for (const auto& comp : rel.parent_path())
        {
            std::string tok = TextUtils::toLowerStr(comp.string());
            if (!tok.empty() && ignoredFolders.find(tok) == ignoredFolders.end())
                parts.push_back(humanizeToken(comp.string()));
        }

        std::string stem = filePath.stem().string();
        std::string lowStem = TextUtils::toLowerStr(stem);
        for (const char* prefix : { "inv_", "shop_", "shoplocation_", "shopinventory_", "store_", "kiosk_" })
        {
            size_t len = std::char_traits<char>::length(prefix);
            if (lowStem.rfind(prefix, 0) == 0)
            {
                stem = stem.substr(len);
                break;
            }
        }

        for (size_t i = 0; i < parts.size(); ++i)
            outLocation += (i > 0 ? " - " : "") + parts[i];
        std::string cleanStem = humanizeToken(stem);
        outShopName = cleanStem.empty() ? "Boutique" : cleanStem;
    }

    static std::string resolveLocValue(const std::string& valStr, const std::unordered_map<std::string, std::string>& locDict)
    {
        if (valStr.empty() || !TextUtils::normalizeUuid(valStr).empty() || valStr.rfind("file://", 0) == 0)
            return "";
        std::string lowVal = TextUtils::toLowerStr(valStr);
        if (lowVal.find("loc_empty") != std::string::npos || lowVal.find("loc_uninitialized") != std::string::npos)
            return "";
        if (valStr[0] == '@')
        {
            auto it = locDict.find(TextUtils::toLowerStr(valStr.substr(1)));
            return (it != locDict.end() && !it->second.empty()) ? TextUtils::trimStr(TextUtils::sanitizeText(it->second)) : "";
        }
        return TextUtils::trimStr(TextUtils::sanitizeText(valStr));
    }

    static std::string resolveEntityKey(const std::string& rawVal, const CatalogData& catalog, bool filterNonItems)
    {
        std::string normUuid = TextUtils::normalizeUuid(rawVal);
        if (!normUuid.empty())
        {
            auto pathIt = catalog.byUuid.find(normUuid);
            if (pathIt == catalog.byUuid.end())
                return "";
            std::string lowPath = TextUtils::toLowerStr(pathIt->second.generic_string());
            if (filterNonItems && (lowPath.find("manufacturer") != std::string::npos || lowPath.find("/tags/") != std::string::npos))
                return "";
            std::string stem = TextUtils::toLowerStr(pathIt->second.stem().string());
            auto kIt = catalog.itemKeyByInternalName.find(stem);
            return (kIt != catalog.itemKeyByInternalName.end()) ? kIt->second : normUuid;
        }

        std::string lowVal = TextUtils::toLowerStr(rawVal);
        if (lowVal.find('/') != std::string::npos || lowVal.find('\\') != std::string::npos)
        {
            std::string cleaned = (lowVal.rfind("file://", 0) == 0) ? lowVal.substr(7) : lowVal;
            std::string stem = TextUtils::toLowerStr(std::filesystem::path(cleaned).stem().string());
            auto it = catalog.itemKeyByInternalName.find(stem);
            return (it != catalog.itemKeyByInternalName.end()) ? it->second : "";
        }

        if (lowVal.size() >= 4 && lowVal.find('_') != std::string::npos)
        {
            auto it = catalog.itemKeyByInternalName.find(lowVal);
            if (it != catalog.itemKeyByInternalName.end())
                return it->second;
        }
        return "";
    }

    static bool isBuyKey(const std::string& lk, const std::string& lp)
    {
        return lk == "baseprice" || lk == "buyprice" || lk == "price" || lk == "unitprice" || lk == "standardprice" || lk == "purchaseprice" || lk == "alphavec" || lk == "auec" ||
            ((lk == "value" || lk == "amount" || lk == "cost") && (lp.find("price") != std::string::npos || lp.find("buy") != std::string::npos || lp.find("cost") != std::string::npos));
    }

    static bool isRentKey(const std::string& lk, const std::string& lp)
    {
        return lk == "rentalprice" || lk == "rentprice" || lk == "baserentalprice" || lk == "rentalcost" ||
            ((lk == "value" || lk == "amount" || lk == "cost") && lp.find("rent") != std::string::npos);
    }

    static void scanRetailSubtree(const json& node, const std::string& parentKey, const std::unordered_set<std::string>& selfIds, const CatalogData& catalog, std::unordered_set<std::string>& primaryKeys, std::unordered_set<std::string>& fallbackKeys, double& buyP, double& rentP)
    {
        if (node.is_object())
        {
            for (auto it = node.begin(); it != node.end(); ++it)
            {
                std::string lk = cleanJsonKey(it.key());
                std::string lp = cleanJsonKey(parentKey);
                if (it.value().is_string())
                {
                    std::string val = it.value().get<std::string>();
                    std::string u = TextUtils::normalizeUuid(val);
                    if (u.empty() || selfIds.find(u) == selfIds.end())
                    {
                        std::string k = resolveEntityKey(val, catalog, true);
                        if (!k.empty())
                        {
                            bool isDirect = TextUtils::containsAny(lk, { "item", "entity", "product", "ship", "vehicle", "target", "ref" }) ||
                                TextUtils::containsAny(lp, { "item", "entity", "product", "ship", "vehicle" });
                            (isDirect ? primaryKeys : fallbackKeys).insert(k);
                        }
                    }
                }
                else if (it.value().is_number())
                {
                    double v = it.value().get<double>();
                    if (v > 0.0 && isBuyKey(lk, lp) && buyP == 0.0)
                        buyP = v;
                    else if (v > 0.0 && isRentKey(lk, lp) && rentP == 0.0)
                        rentP = v;
                }
                scanRetailSubtree(it.value(), it.key(), selfIds, catalog, primaryKeys, fallbackKeys, buyP, rentP);
            }
        }
        else if (node.is_array())
        {
            for (const auto& el : node)
                scanRetailSubtree(el, parentKey, selfIds, catalog, primaryKeys, fallbackKeys, buyP, rentP);
        }
    }

    static void extractRetailDefinitions(const json& node, const CatalogData& catalog, std::unordered_map<std::string, RetailProductInfo>& retailMap)
    {
        if (node.is_object())
        {
            std::unordered_set<std::string> objIds;
            for (auto it = node.begin(); it != node.end(); ++it)
            {
                std::string lk = cleanJsonKey(it.key());
                if (it.value().is_string() && (lk == "__id" || lk == "id" || lk == "guid" || lk == "recordid" || lk == "uuid"))
                {
                    std::string cand = TextUtils::normalizeUuid(it.value().get<std::string>());
                    if (!cand.empty() && catalog.byUuid.find(cand) == catalog.byUuid.end())
                        objIds.insert(cand);
                }
            }
            if (!objIds.empty())
            {
                std::unordered_set<std::string> primaryKeys, fallbackKeys;
                double buyP = 0.0, rentP = 0.0;
                scanRetailSubtree(node, "", objIds, catalog, primaryKeys, fallbackKeys, buyP, rentP);
                const auto& chosen = !primaryKeys.empty() ? primaryKeys : fallbackKeys;
                for (const auto& ik : chosen)
                {
                    for (const auto& oid : objIds)
                    {
                        auto it = retailMap.find(oid);
                        if (it == retailMap.end())
                            retailMap[oid] = { ik, buyP, rentP };
                        else if (it->second.itemKey == ik)
                        {
                            if (buyP > 0.0 && it->second.buyPrice == 0.0)
                                it->second.buyPrice = buyP;
                            if (rentP > 0.0 && it->second.rentPrice == 0.0)
                                it->second.rentPrice = rentP;
                        }
                    }
                }
            }
            for (auto it = node.begin(); it != node.end(); ++it)
                extractRetailDefinitions(it.value(), catalog, retailMap);
        }
        else if (node.is_array())
        {
            for (const auto& el : node)
                extractRetailDefinitions(el, catalog, retailMap);
        }
    }

    static void extractLocalPrices(const json& node, const std::string& parentKey, int depth, double& buyP, double& rentP)
    {
        if (depth > 2 || !node.is_object())
            return;
        std::string lp = cleanJsonKey(parentKey);
        for (auto it = node.begin(); it != node.end(); ++it)
        {
            std::string lk = cleanJsonKey(it.key());
            if (it.value().is_number())
            {
                double v = it.value().get<double>();
                if (v > 0.0 && isBuyKey(lk, lp) && buyP == 0.0)
                    buyP = v;
                else if (v > 0.0 && isRentKey(lk, lp) && rentP == 0.0)
                    rentP = v;
            }
            else if (it.value().is_object() && (lk.find("price") != std::string::npos || lk.find("rent") != std::string::npos || lk.find("cost") != std::string::npos))
                extractLocalPrices(it.value(), it.key(), depth + 1, buyP, rentP);
        }
    }

    static void scanShopXmlText(const std::string& rawXml, const CatalogData& catalog, const std::unordered_map<std::string, RetailProductInfo>& retailMap, ShopNodeRecord& outRecord)
    {
        std::unordered_set<std::string> selfSet(outRecord.selfUuids.begin(), outRecord.selfUuids.end());
        size_t pos = 0;
        while ((pos = rawXml.find('"', pos)) != std::string::npos)
        {
            size_t endQ = rawXml.find('"', pos + 1);
            if (endQ == std::string::npos)
                break;
            std::string token = rawXml.substr(pos + 1, endQ - pos - 1);
            pos = endQ + 1;
            if (token.size() < 4 || token.size() > 160)
                continue;

            std::string u = TextUtils::normalizeUuid(token);
            if (!u.empty() && selfSet.find(u) == selfSet.end())
            {
                outRecord.linkedUuids.push_back(u);
                auto rIt = retailMap.find(u);
                if (rIt != retailMap.end())
                    outRecord.directProducts.push_back(rIt->second);
                else
                {
                    std::string eKey = resolveEntityKey(token, catalog, false);
                    if (!eKey.empty())
                        outRecord.directProducts.push_back({ eKey, 0.0, 0.0 });
                }
            }
            else
            {
                std::string eKey = resolveEntityKey(token, catalog, false);
                if (!eKey.empty())
                    outRecord.directProducts.push_back({ eKey, 0.0, 0.0 });
            }
        }
    }

    static void scanShopFileTree(const json& node, const std::string& key, const std::string& parentKey, const std::unordered_set<std::string>& selfUuidSet, const std::unordered_map<std::string, std::string>& locDict, const std::unordered_map<std::string, RetailProductInfo>& retailMap, const CatalogData& catalog, ShopNodeRecord& outRecord)
    {
        if (node.is_object())
        {
            std::vector<RetailProductInfo> localMatches;
            bool hidden = false, unbuyable = false;

            for (auto it = node.begin(); it != node.end(); ++it)
            {
                std::string lk = cleanJsonKey(it.key());
                if (it.value().is_boolean())
                {
                    bool b = it.value().get<bool>();
                    if ((lk == "hidden" || lk == "ishidden") && b)
                        hidden = true;
                    if ((lk == "canbebought" || lk == "bbuyable" || lk == "buyable") && !b)
                        unbuyable = true;
                }
                else if (it.value().is_string())
                {
                    std::string rawVal = it.value().get<std::string>();
                    std::string lowVal = TextUtils::toLowerStr(rawVal);

                    if (outRecord.shopName.empty() && (lk == "shopname" || lk == "storename" || lk == "displayname" || lk == "vendorname" || lk == "name"))
                    {
                        std::string resolved = resolveLocValue(rawVal, locDict);
                        if (!resolved.empty())
                        {
                            outRecord.shopName = resolved;
                            outRecord.hasExplicitShopName = true;
                        }
                    }
                    else if (outRecord.location.empty() && (lk == "locationname" || lk == "stationname" || lk == "outpostname" || lk == "planetname"))
                    {
                        std::string resolved = resolveLocValue(rawVal, locDict);
                        if (!resolved.empty())
                            outRecord.location = resolved;
                    }

                    if (lowVal.find('/') != std::string::npos || lowVal.find('\\') != std::string::npos)
                    {
                        std::string cleaned = (lowVal.rfind("file://", 0) == 0) ? lowVal.substr(7) : lowVal;
                        std::string stem = TextUtils::toLowerStr(std::filesystem::path(cleaned).stem().string());
                        if (!stem.empty())
                            outRecord.linkedStems.push_back(stem);
                    }

                    std::string normU = TextUtils::normalizeUuid(rawVal);
                    if (!normU.empty() && selfUuidSet.find(normU) == selfUuidSet.end())
                    {
                        outRecord.linkedUuids.push_back(normU);
                        auto rIt = retailMap.find(normU);
                        if (rIt != retailMap.end())
                            localMatches.push_back(rIt->second);
                        else
                        {
                            std::string eKey = resolveEntityKey(rawVal, catalog, false);
                            if (!eKey.empty())
                                localMatches.push_back({ eKey, 0.0, 0.0 });
                        }
                    }
                    else
                    {
                        std::string eKey = resolveEntityKey(rawVal, catalog, false);
                        if (!eKey.empty())
                            localMatches.push_back({ eKey, 0.0, 0.0 });
                    }
                }
            }

            if (!hidden && !localMatches.empty())
            {
                double localBuy = 0.0, localRent = 0.0;
                extractLocalPrices(node, parentKey, 0, localBuy, localRent);
                if (!unbuyable || localRent > 0.0)
                {
                    for (auto& m : localMatches)
                    {
                        if (localBuy > 0.0)
                            m.buyPrice = localBuy;
                        if (localRent > 0.0)
                            m.rentPrice = localRent;
                        outRecord.directProducts.push_back(std::move(m));
                    }
                }
            }

            for (auto it = node.begin(); it != node.end(); ++it)
                scanShopFileTree(it.value(), it.key(), key, selfUuidSet, locDict, retailMap, catalog, outRecord);
        }
        else if (node.is_array())
        {
            for (const auto& el : node)
                scanShopFileTree(el, key, parentKey, selfUuidSet, locDict, retailMap, catalog, outRecord);
        }
    }

    static void collectReachable(size_t idx, int depth, std::unordered_set<size_t>& visited, const std::vector<ShopNodeRecord>& records, const std::unordered_map<std::string, size_t>& byUuid, const std::unordered_map<std::string, size_t>& byStem, std::vector<RetailProductInfo>& out)
    {
        if (depth > 6 || !visited.insert(idx).second)
            return;
        for (const auto& p : records[idx].directProducts)
            out.push_back(p);
        for (const auto& u : records[idx].linkedUuids)
        {
            auto it = byUuid.find(u);
            if (it != byUuid.end())
                collectReachable(it->second, depth + 1, visited, records, byUuid, byStem, out);
        }
        for (const auto& s : records[idx].linkedStems)
        {
            auto it = byStem.find(s);
            if (it != byStem.end())
                collectReachable(it->second, depth + 1, visited, records, byUuid, byStem, out);
        }
    }

    static void linkAndMergeAllShops(const std::vector<ShopNodeRecord>& records, const std::unordered_map<std::string, size_t>& byUuid, const std::unordered_map<std::string, size_t>& byStem, CatalogData& catalog)
    {
        auto mergeListing = [&](const std::string& itemKey, const ShopNodeRecord& rec, const RetailProductInfo& prod)
            {
                double effectiveBuy = (prod.buyPrice > 0.0) ? prod.buyPrice : catalog.defaultBuyPrice[itemKey];
                double effectiveRent = (prod.rentPrice > 0.0) ? prod.rentPrice : catalog.defaultRentPrice[itemKey];

                auto& list = catalog.shopsByItemUuid[itemKey];
                for (auto& ex : list)
                {
                    if (ex.shopName == rec.shopName && ex.location == rec.location)
                    {
                        if (effectiveBuy > 0.0 && ex.buyPrice == 0.0)
                            ex.buyPrice = effectiveBuy;
                        if (effectiveRent > 0.0 && ex.rentPrice == 0.0)
                            ex.rentPrice = effectiveRent;
                        return;
                    }
                }
                list.push_back({ rec.shopName, rec.location, effectiveBuy, effectiveRent });
            };

        std::unordered_set<size_t> claimed;
        for (size_t i = 0; i < records.size(); ++i)
        {
            const auto& rec = records[i];
            if (rec.linkedUuids.empty() && rec.linkedStems.empty() && !rec.hasExplicitShopName)
                continue;
            std::unordered_set<size_t> visited = { i };
            std::vector<RetailProductInfo> reachable;
            for (const auto& u : rec.linkedUuids)
            {
                auto it = byUuid.find(u);
                if (it != byUuid.end())
                {
                    claimed.insert(it->second);
                    collectReachable(it->second, 1, visited, records, byUuid, byStem, reachable);
                }
            }
            for (const auto& s : rec.linkedStems)
            {
                auto it = byStem.find(s);
                if (it != byStem.end())
                {
                    claimed.insert(it->second);
                    collectReachable(it->second, 1, visited, records, byUuid, byStem, reachable);
                }
            }
            for (const auto& prod : reachable)
                mergeListing(prod.itemKey, rec, prod);
        }

        for (size_t i = 0; i < records.size(); ++i)
        {
            if (claimed.find(i) != claimed.end() && !records[i].hasExplicitShopName)
                continue;
            for (const auto& prod : records[i].directProducts)
                mergeListing(prod.itemKey, records[i], prod);
        }
    }
};

#endif