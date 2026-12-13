#ifndef ARMOR_ANALYZER_H
#define ARMOR_ANALYZER_H

#include <map>
#include <set>
#include <string>
#include <vector>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include "JsonExtractionCore.h"

class ArmorAnalyzer
{
public:
    static std::vector<ArmorPartData> collectArmorParts(const std::filesystem::path& jsonPath, const CatalogData& catalog)
    {
        std::string stemLow = TextUtils::toLowerStr(jsonPath.stem().string());
        std::string pathLow = TextUtils::toLowerStr(jsonPath.generic_string());

        std::string detectedSlot, prefix, suffix;
        bool isArmorSlot = detectArmorSlot(stemLow, detectedSlot, prefix, suffix);
        if (!isArmorSlot && pathLow.find("/armor/") == std::string::npos)
            return {};

        struct SlotInfo { std::string token; std::string label; };
        static const std::vector<SlotInfo> allSlots = {
            { "helmet", "Casque" },{ "core", "Torse" },{ "arms", "Bras" },{ "legs", "Jambes" }
        };

        std::vector<ArmorPartData> parts;
        if (!isArmorSlot)
        {
            parts.push_back(parseSingleArmorPiece(jsonPath, "Piece", catalog));
            return parts;
        }

        for (const auto& s : allSlots)
        {
            std::filesystem::path targetPath;
            if (s.token == detectedSlot)
                targetPath = jsonPath;
            else
            {
                std::string exact = suffix.empty() ? (prefix + "_" + s.token) : (prefix + "_" + s.token + "_" + suffix);
                auto it = catalog.byInternalName.find(exact);
                if (it != catalog.byInternalName.end())
                    targetPath = it->second;
                else
                {
                    std::string needle = prefix + "_" + s.token;
                    for (const auto& entry : catalog.entries)
                    {
                        std::string candLow = TextUtils::toLowerStr(entry.internalName);
                        if (candLow.rfind(needle, 0) == 0 && candLow.find("paint") == std::string::npos && candLow.find("test") == std::string::npos)
                        {
                            targetPath = entry.filePath;
                            break;
                        }
                    }
                }
            }
            if (!targetPath.empty())
                parts.push_back(parseSingleArmorPiece(targetPath, s.label, catalog));
        }
        return parts;
    }

    static std::string buildArmorSetReport(const std::filesystem::path& jsonPath, const CatalogData& catalog)
    {
        std::vector<ArmorPartData> parts = collectArmorParts(jsonPath, catalog);
        if (parts.empty())
            return "";

        std::map<std::string, double> sumMult;
        std::map<std::string, int> countMult;
        double totalMicroScu = 0.0, minTemp = 9999.0, maxTemp = -9999.0;
        double totalGForceResistance = 0.0;
        int gForceResistanceCount = 0;
        bool anyTemp = false;

        for (const auto& p : parts)
        {
            totalMicroScu += p.microScu;
            if (p.hasGForceResistance)
            {
                totalGForceResistance += p.gForceResistance;
                ++gForceResistanceCount;
            }
            if (p.hasTemp)
            {
                minTemp = std::min(minTemp, p.tempMin);
                maxTemp = std::max(maxTemp, p.tempMax);
                anyTemp = true;
            }
            for (const auto& kv : p.damageMultipliers)
            {
                sumMult[kv.first] += kv.second;
                countMult[kv.first] += 1;
            }
        }

        std::string out;
        if (parts.size() > 1)
        {
            out += "  [Set Armure] Pieces : " + std::to_string(parts.size()) + "/4\n";
            if (gForceResistanceCount > 0)
                out += "  [Set Armure] Resistance aux forces G (bonus cumule) : " + formatSignedPercent(totalGForceResistance) + "\n";
            for (const auto& kv : sumMult)
                out += "  [Set Armure] Reduction " + kv.first + " : " + JsonExtractionCore::formatNumber((1.0 - (kv.second / countMult[kv.first])) * 100.0) + "% des degats recus\n";
            if (anyTemp)
                out += "  [Set Armure] Temperature : " + JsonExtractionCore::formatNumber(minTemp) + " C a +" + JsonExtractionCore::formatNumber(maxTemp) + " C\n";
            if (totalMicroScu > 0.0)
                out += "  [Set Armure] Stockage total : " + JsonExtractionCore::formatNumber(totalMicroScu / 1000.0) + " mSCU\n";
        }

        for (const auto& p : parts)
        {
            out += "  [" + p.slotLabel + "]\n";
            if (p.hasGForceResistance)
                out += "    Resistance aux forces G : " + formatSignedPercent(p.gForceResistance) + "\n";
            if (p.health > 0.0)
                out += "    PV : " + JsonExtractionCore::formatNumber(p.health) + "\n";
            for (const auto& kv : p.damageMultipliers)
                out += "    Reduction " + kv.first + " : " + JsonExtractionCore::formatNumber((1.0 - kv.second) * 100.0) + "% des degats recus\n";
            if (p.hasTemp)
                out += "    Temp : " + JsonExtractionCore::formatNumber(p.tempMin) + " C / +" + JsonExtractionCore::formatNumber(p.tempMax) + " C\n";
            if (p.microScu > 0.0)
                out += "    Stockage : " + JsonExtractionCore::formatNumber(p.microScu / 1000.0) + " mSCU\n";
        }
        return out;
    }

    static void summarizeArmor(const std::vector<ArmorPartData>& parts, std::map<std::string, double>& outRed, double& minT, double& maxT, bool& hasT, double& scu, double& hp)
    {
        std::map<std::string, double> sumMult;
        std::map<std::string, int> countMult;
        minT = 9999.0; maxT = -9999.0; hasT = false; scu = 0.0; hp = 0.0;
        for (const auto& p : parts)
        {
            scu += p.microScu;
            hp += p.health;
            if (p.hasTemp) {
                minT = std::min(minT, p.tempMin);
                maxT = std::max(maxT, p.tempMax);
                hasT = true;
            }
            for (const auto& kv : p.damageMultipliers) { 
                sumMult[kv.first] += kv.second;
                countMult[kv.first] += 1;
            }
        }
        for (const auto& kv : sumMult)
            outRed[kv.first] = (1.0 - (kv.second / countMult[kv.first])) * 100.0;
    }

private:
    static bool detectArmorSlot(const std::string& internalNameLower, std::string& outSlot, std::string& outPrefix, std::string& outSuffix)
    {
        for (const std::string& slot : { "helmet", "core", "arms", "legs" })
        {
            std::string midToken = "_" + slot + "_";
            size_t pos = internalNameLower.find(midToken);
            if (pos != std::string::npos)
            {
                outSlot = slot;
                outPrefix = internalNameLower.substr(0, pos);
                outSuffix = internalNameLower.substr(pos + midToken.size());
                return true;
            }
            std::string endToken = "_" + slot;
            if (internalNameLower.size() > endToken.size() && internalNameLower.compare(internalNameLower.size() - endToken.size(), endToken.size(), endToken) == 0)
            {
                outSlot = slot;
                outPrefix = internalNameLower.substr(0, internalNameLower.size() - endToken.size());
                outSuffix = "";
                return true;
            }
        }
        return false;
    }

    static void scanArmorPieceNode(const json& node, const std::string& key, const std::string& parentKey, ArmorPartData& data)
    {
        if (node.is_object())
        {
            for (auto it = node.begin(); it != node.end(); ++it)
                scanArmorPieceNode(it.value(), it.key(), key, data);
            return;
        }
        if (node.is_array())
        {
            for (const auto& el : node)
                scanArmorPieceNode(el, key, parentKey, data);
            return;
        }
        if (!node.is_number())
            return;

        double val = node.get<double>();
        std::string lowKey = TextUtils::toLowerStr(key);
        std::string lowParent = TextUtils::toLowerStr(parentKey);

        if (lowKey == "gforceresistance")
        {
            data.gForceResistance = val;
            data.hasGForceResistance = true;
        }

        if (lowKey == "multiplier" && lowParent.find("resistance") != std::string::npos)
        {
            std::string typeName = parentKey;
            size_t resPos = TextUtils::toLowerStr(typeName).find("resistance");
            if (resPos != std::string::npos && resPos > 0)
                typeName = typeName.substr(0, resPos);
            data.damageMultipliers[typeName] = val;
        }
        else if (lowKey == "minresistance") { 
            data.tempMin = val;
            data.hasTemp = true;
        }
        else if (lowKey == "maxresistance") {
            data.tempMax = val;
            data.hasTemp = true; 
        }
        else if (lowKey == "microscu" && val > 0.0)
            data.microScu += val;
        else if (lowKey == "scu" && val > 0.0)
            data.microScu += val * 1000000.0;
        else if ((lowKey == "health" || lowKey == "damagemax") && val > 1.0 && data.health == 0.0)
            data.health = val;
    }

    static std::string formatSignedPercent(double fraction)
    {
        double percent = fraction * 100.0;
        return std::string(percent > 0.0 ? "+" : "") + JsonExtractionCore::formatNumber(percent) + "%";
    }

    static std::filesystem::path resolveRecordPath(const std::string& reference, const CatalogData& catalog)
    {
        if (reference.rfind("file://", 0) != 0)
            return {};
        std::string recordName = TextUtils::toLowerStr(std::filesystem::path(reference.substr(7)).stem().string());
        auto it = catalog.byInternalName.find(recordName);
        return it == catalog.byInternalName.end() ? std::filesystem::path{} : it->second;
    }

    static void loadDamageResistance(const json& node, const CatalogData& catalog, ArmorPartData& data)
    {
        if (node.is_object())
        {
            for (auto it = node.begin(); it != node.end(); ++it)
            {
                if (TextUtils::toLowerStr(it.key()) == "_type_" && it.value().is_string() &&
                    TextUtils::toLowerStr(it.value().get<std::string>()) == "scitemsuitarmorparams")
                {
                    auto refIt = node.find("damageResistance");
                    if (refIt != node.end() && refIt->is_string())
                    {
                        std::filesystem::path resistancePath = resolveRecordPath(refIt->get<std::string>(), catalog);
                        if (!resistancePath.empty())
                        {
                            std::ifstream resistanceFile(resistancePath, std::ios::binary);
                            if (resistanceFile.is_open())
                            {
                                json resistanceRoot = json::parse(resistanceFile, nullptr, false);
                                if (!resistanceRoot.is_discarded())
                                    scanArmorPieceNode(resistanceRoot, "", "", data);
                            }
                        }
                    }
                    break;
                }
            }
            for (auto it = node.begin(); it != node.end(); ++it)
                loadDamageResistance(it.value(), catalog, data);
        }
        else if (node.is_array())
            for (const auto& el : node)
                loadDamageResistance(el, catalog, data);
    }

    static ArmorPartData parseSingleArmorPiece(const std::filesystem::path& piecePath, const std::string& slotLabel, const CatalogData& catalog)
    {
        ArmorPartData data;
        data.slotLabel = slotLabel;
        data.fileName = piecePath.filename().string();
        std::ifstream f(piecePath, std::ios::binary);
        if (!f.is_open())
            return data;
        json root = json::parse(f, nullptr, false);
        if (!root.is_discarded())
        {
            scanArmorPieceNode(root, "", "", data);
            loadDamageResistance(root, catalog, data);
        }
        return data;
    }
};

#endif
