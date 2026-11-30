#ifndef CATALOG_LOADER_H
#define CATALOG_LOADER_H

#include <string>
#include <vector>
#include <unordered_map>
#include <filesystem>
#include <fstream>
#include <iostream>
#include "CatalogTypes.h"
#include "ShopIndexer.h"
#include "Json/json.hpp"

using json = nlohmann::json;

class CatalogLoader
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
                if (entry.is_regular_file() && TextUtils::toLowerStr(entry.path().filename().string()) == "global.ini")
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
            std::string val = TextUtils::sanitizeText(line.substr(eqPos + 1));
            if (!key.empty() && key[0] == '@')
                key.erase(0, 1);

            std::string lowerKey = TextUtils::toLowerStr(std::move(key));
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
        fs::path cacheFile = dataDir / "raw_catalog_v16.json";
        CatalogData catalog;
        std::error_code ec;

        if (!forceRebuild && fs::exists(cacheFile, ec))
        {
            if (loadFromCache(cacheFile, catalog))
                return catalog;
        }

        std::cout << "[Indexation] Construction du catalogue...\n";
        auto locDict = loadLocalization(dataDir / "Data");

        fs::path entitiesDir = dataDir / "entities";
        if (!fs::exists(entitiesDir, ec))
            return catalog;

        catalog.entries.reserve(65000);
        catalog.byUuid.reserve(150000);
        catalog.byInternalName.reserve(65000);
        catalog.itemKeyByInternalName.reserve(65000);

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
            std::string lowInternal = TextUtils::toLowerStr(internalName);
            std::string displayName = extractDisplayNameFast(rawContent, locDict, internalName);

            std::vector<std::string> rootUuids;
            double buyP = 0.0, rentP = 0.0;
            json parsed = json::parse(rawContent, nullptr, false);
            if (!parsed.is_discarded())
            {
                rootUuids = ShopIndexer::extractEntityRootUuids(parsed);
                extractEntityDefaultPrices(parsed, "", buyP, rentP);
            }

            std::string primaryUuid = rootUuids.empty() ? "" : rootUuids[0];
            for (const auto& u : rootUuids)
                catalog.byUuid[u] = entry.path();

            std::string itemKey = primaryUuid.empty() ? ("name:" + lowInternal) : primaryUuid;
            catalog.byInternalName[lowInternal] = entry.path();
            catalog.itemKeyByInternalName[lowInternal] = itemKey;
            if (buyP > 0.0)
                catalog.defaultBuyPrice[itemKey] = buyP;
            if (rentP > 0.0)
                catalog.defaultRentPrice[itemKey] = rentP;

            catalog.entries.push_back({ displayName, internalName, primaryUuid, entry.path(), bytes, 0.0 });
        }

        ShopIndexer::indexAllShops(dataDir, locDict, catalog);
        saveToCache(cacheFile, catalog);
        return catalog;
    }

private:
    static void extractEntityDefaultPrices(const json& node, const std::string& parentKey, double& buyP, double& rentP)
    {
        if (node.is_object())
        {
            std::string lp = ShopIndexer::cleanJsonKey(parentKey);
            for (auto it = node.begin(); it != node.end(); ++it)
            {
                std::string lk = ShopIndexer::cleanJsonKey(it.key());
                if (it.value().is_number())
                {
                    double v = it.value().get<double>();
                    if (v > 0.0 && buyP == 0.0 && (lk == "baseprice" || lk == "buyprice" || lk == "standardprice" || (lk == "price" && lp.find("purchas") != std::string::npos)))
                        buyP = v;
                    else if (v > 0.0 && rentP == 0.0 && (lk == "rentalprice" || lk == "baserentalprice" || lk == "rentprice"))
                        rentP = v;
                }
                else if (it.value().is_object() || it.value().is_array())
                    extractEntityDefaultPrices(it.value(), it.key(), buyP, rentP);
            }
        }
        else if (node.is_array())
        {
            for (const auto& el : node)
                extractEntityDefaultPrices(el, parentKey, buyP, rentP);
        }
    }

    static std::string extractDisplayNameFast(const std::string& rawJson, const std::unordered_map<std::string, std::string>& locDict, const std::string& fallbackStem)
    {
        if (locDict.empty())
            return fallbackStem;

        for (const char* field : { "displayName\"", "DisplayName\"", "name\"", "Name\"" })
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
                        std::string key = TextUtils::toLowerStr(rawJson.substr(quoteStart + 2, quoteEnd - (quoteStart + 2)));
                        if (key != "loc_empty" && key != "loc_uninitialized")
                        {
                            auto it = locDict.find(key);
                            if (it != locDict.end() && !it->second.empty())
                                return TextUtils::sanitizeText(it->second);
                        }
                    }
                }
                pos = quoteStart + 1;
            }
        }
        return fallbackStem;
    }

    static bool loadFromCache(const std::filesystem::path& cacheFile, CatalogData& catalog)
    {
        std::ifstream in(cacheFile);
        json cached = json::parse(in, nullptr, false);
        if (!cached.is_object() || !cached.contains("entries") || !cached["entries"].is_array() || cached["entries"].empty())
            return false;

        const auto& entriesArr = cached["entries"];
        catalog.entries.reserve(entriesArr.size());
        catalog.byUuid.reserve(entriesArr.size());
        catalog.byInternalName.reserve(entriesArr.size());
        catalog.itemKeyByInternalName.reserve(entriesArr.size());

        for (const auto& item : entriesArr)
        {
            std::string disp = TextUtils::sanitizeText(item.value("displayName", ""));
            std::string intern = item.value("internalName", "");
            std::string uuid = item.value("uuid", "");
            std::filesystem::path fPath(item.value("filePath", ""));
            size_t fSize = item.value("fileSize", size_t(0));
            std::string lowIntern = TextUtils::toLowerStr(intern);

            if (!uuid.empty())
                catalog.byUuid[uuid] = fPath;
            if (!lowIntern.empty())
            {
                catalog.byInternalName[lowIntern] = fPath;
                catalog.itemKeyByInternalName[lowIntern] = uuid.empty() ? ("name:" + lowIntern) : uuid;
            }
            catalog.entries.push_back({ disp, intern, uuid, fPath, fSize, 0.0 });
        }

        if (cached.contains("shops") && cached["shops"].is_object())
        {
            for (auto it = cached["shops"].begin(); it != cached["shops"].end(); ++it)
            {
                if (!it.value().is_array())
                    continue;
                std::vector<ShopListing> listings;
                for (const auto& sItem : it.value())
                    listings.push_back({ TextUtils::sanitizeText(sItem.value("shopName", "")), TextUtils::sanitizeText(sItem.value("location", "")), sItem.value("buyPrice", 0.0), sItem.value("rentPrice", 0.0) });
                if (!listings.empty())
                    catalog.shopsByItemUuid[it.key()] = std::move(listings);
            }
        }
        return true;
    }

    static void saveToCache(const std::filesystem::path& cacheFile, const CatalogData& catalog)
    {
        json entriesJson = json::array();
        for (const auto& entry : catalog.entries)
        {
            entriesJson.push_back({
                { "displayName", entry.displayName },
                { "internalName", entry.internalName },
                { "uuid", entry.uuid },
                { "filePath", entry.filePath.generic_string() },
                { "fileSize", entry.fileSize }
                });
        }

        json shopsJson = json::object();
        for (const auto& kv : catalog.shopsByItemUuid)
        {
            json arr = json::array();
            for (const auto& sl : kv.second)
                arr.push_back({ { "shopName", sl.shopName },{ "location", sl.location },{ "buyPrice", sl.buyPrice },{ "rentPrice", sl.rentPrice } });
            shopsJson[kv.first] = std::move(arr);
        }

        json rootCache = { { "entries", std::move(entriesJson) },{ "shops", std::move(shopsJson) } };
        std::ofstream out(cacheFile);
        if (out.is_open())
            out << rootCache.dump();
    }
};

#endif