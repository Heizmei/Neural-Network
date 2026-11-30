#ifndef SHOP_FORMATTER_H
#define SHOP_FORMATTER_H

#include <string>
#include <vector>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <cmath>
#include "JsonExtractionCore.h"

class ShopFormatter
{
public:
    static std::vector<std::string> resolveEntityLookupKeys(const std::filesystem::path& jsonPath, const CatalogData& catalog)
    {
        std::vector<std::string> keys;
        std::string targetGeneric = jsonPath.generic_string();
        std::string lowStem = TextUtils::toLowerStr(jsonPath.stem().string());

        for (const auto& entry : catalog.entries)
        {
            if (entry.filePath.generic_string() == targetGeneric && !entry.uuid.empty())
            {
                keys.push_back(entry.uuid);
                break;
            }
        }

        if (keys.empty())
        {
            std::ifstream f(jsonPath, std::ios::binary);
            if (f.is_open())
            {
                std::string raw((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
                for (const auto& u : ShopIndexer::extractEntityRootUuids(raw))
                    keys.push_back(u);
            }
        }

        if (!lowStem.empty())
            keys.push_back("name:" + lowStem);
        return keys;
    }

    static std::vector<ShopListing> getSortedShopListings(const std::filesystem::path& jsonPath, const CatalogData& catalog)
    {
        std::vector<ShopListing> listings;
        for (const auto& key : resolveEntityLookupKeys(jsonPath, catalog))
        {
            auto it = catalog.shopsByItemUuid.find(key);
            if (it == catalog.shopsByItemUuid.end())
                continue;
            for (const auto& sl : it->second)
            {
                bool exists = false;
                for (auto& cur : listings)
                {
                    if (cur.shopName == sl.shopName && cur.location == sl.location)
                    {
                        if (sl.buyPrice > 0.0 && cur.buyPrice == 0.0)
                            cur.buyPrice = sl.buyPrice;
                        if (sl.rentPrice > 0.0 && cur.rentPrice == 0.0)
                            cur.rentPrice = sl.rentPrice;
                        exists = true;
                        break;
                    }
                }
                if (!exists)
                    listings.push_back(sl);
            }
        }

        std::sort(listings.begin(), listings.end(), [](const ShopListing& a, const ShopListing& b)
            {
                double pa = (a.buyPrice > 0.0) ? a.buyPrice : a.rentPrice;
                double pb = (b.buyPrice > 0.0) ? b.buyPrice : b.rentPrice;
                if (std::abs(pa - pb) > 0.01)
                    return pa < pb;
                return a.shopName < b.shopName;
            });
        return listings;
    }

    static std::string formatShopDisplayTitle(const ShopListing& sl)
    {
        if (sl.location.empty() || TextUtils::toLowerStr(sl.shopName).find(TextUtils::toLowerStr(sl.location)) != std::string::npos)
            return sl.shopName;
        return sl.shopName + " (" + sl.location + ")";
    }

    static std::string formatShopSection(const std::filesystem::path& jsonPath, const CatalogData& catalog)
    {
        std::vector<ShopListing> listings = getSortedShopListings(jsonPath, catalog);
        if (listings.empty())
            return "  [Boutiques] Non vendu en boutique (loot / recompense / pledge)\n";

        std::string out = "  [Boutiques] " + std::to_string(listings.size()) + " point(s) de vente :\n";
        size_t maxDisplay = std::min<size_t>(12, listings.size());
        for (size_t i = 0; i < maxDisplay; ++i)
        {
            const auto& sl = listings[i];
            out += "    - " + formatShopDisplayTitle(sl) + " : ";
            out += (sl.buyPrice > 0.0) ? (JsonExtractionCore::formatPrice(sl.buyPrice) + " aUEC") : "Achat indisponible";
            if (sl.rentPrice > 0.0)
                out += " | Location : " + JsonExtractionCore::formatPrice(sl.rentPrice) + " aUEC";
            out += "\n";
        }
        return out;
    }

    static std::string formatShopComparison(const std::filesystem::path& jsonPathA, const std::filesystem::path& jsonPathB, const CatalogData& catalog, const std::string& rowBuy, const std::string& rowRent)
    {
        std::vector<ShopListing> listA = getSortedShopListings(jsonPathA, catalog);
        std::vector<ShopListing> listB = getSortedShopListings(jsonPathB, catalog);

        std::string out = rowBuy + rowRent;
        out += !listA.empty()
            ? ("  [Boutiques #1] " + formatShopDisplayTitle(listA[0]) + (listA.size() > 1 ? (" (+" + std::to_string(listA.size() - 1) + " autres)") : "") + "\n")
            : "  [Boutiques #1] Non vendu en boutique\n";
        out += !listB.empty()
            ? ("  [Boutiques #2] " + formatShopDisplayTitle(listB[0]) + (listB.size() > 1 ? (" (+" + std::to_string(listB.size() - 1) + " autres)") : "") + "\n")
            : "  [Boutiques #2] Non vendu en boutique\n";
        return out;
    }
};

#endif