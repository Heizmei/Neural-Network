#ifndef SPECIAL_ITEM_ANALYZER_H
#define SPECIAL_ITEM_ANALYZER_H

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>
#include "CatalogTypes.h"
#include "Json/json.hpp"

using SpecialItemJson = nlohmann::json;

// Reads gameplay-specific blocks by their DataCore type instead of by item name.
// This keeps the report working for new variants and localized game installs.
class SpecialItemAnalyzer
{
public:
    static std::string buildReport(const SpecialItemJson& root, const std::filesystem::path& itemPath, const CatalogData& catalog, const std::unordered_map<std::string, std::string>& localization, bool& suppressStandaloneHealth)
    {
        ItemKinds kinds;
        inspectKinds(root, kinds);
        suppressStandaloneHealth = kinds.weapon || kinds.consumable;

        const std::vector<const SpecialItemJson*> salvageActions = findTyped(root, "SWeaponActionFireSalvageRepairParams");
        const std::vector<const SpecialItemJson*> extinguisherActions = findTyped(root, "SWeaponActionFireExtinguisherParams");
        const std::vector<const SpecialItemJson*> consumableComponents = findTyped(root, "SCItemConsumableParams");
        const std::vector<const SpecialItemJson*> weaponModifiers = findTypesContaining(root, "itemweaponmodifiersparams");
        const bool supportTool = !salvageActions.empty() || !extinguisherActions.empty();
        const bool consumable = kinds.consumable || !consumableComponents.empty();
        const bool attachmentModifier = !weaponModifiers.empty();

        if (!supportTool && !consumable && !attachmentModifier)
            return {};

        std::ostringstream out;
        if (consumable)
        {
            out << "\n=== CONSOMMABLE ===\n";
            for (const auto* component : consumableComponents)
                appendConsumablePayload(out, *component, itemPath, catalog, localization);
            if (consumableComponents.empty())
                out << "  Type de consommable detecte; ses effets detailles ne sont pas exposes dans ce record.\n";
        }

        if (!salvageActions.empty())
        {
            out << "\n=== OUTIL DE SALVAGE / REPARATION ===\n";
            for (const auto* action : salvageActions)
            {
                const std::string mode = stringValue(*action, "name");
                if (!mode.empty())
                    out << "  Mode : " << mode << "\n";
                appendNumber(out, *action, "maxHealthRepairRate", "Reparation de coque max", "HP/s");
                appendNumber(out, *action, "maxDamageMapRepairRate", "Reparation des dommages locaux max", "");
                appendNumber(out, *action, "healthToAmmoRatio", "Ratio HP par munition", "");
                appendNumber(out, *action, "materialEfficiency", "Efficacite materielle", "");
                const SpecialItemJson* range = childObject(*action, "rangeParams");
                if (range)
                    appendNumber(out, *range, "maxBeamDistance", "Portee max", "m");
                if (range)
                    appendNumber(out, *range, "maxSensorDistance", "Portee capteur", "m");
            }
        }

        if (!extinguisherActions.empty())
        {
            out << "\n=== EXTINCTEUR ===\n";
            for (const auto* action : extinguisherActions)
            {
                appendNumber(out, *action, "extinguishingRange", "Portee d'extinction", "m");
                appendNumber(out, *action, "sensorRange", "Portee du capteur", "m");
                appendNumber(out, *action, "fireDetectionRange", "Portee de detection du feu", "m");
                appendNumber(out, *action, "fireDetectionIntervalTime", "Intervalle de detection", "s");
                appendNumber(out, *action, "extinguishStrengthFalloffDistance", "Distance de perte d'efficacite", "m");
                appendNumber(out, *action, "coneAngle", "Angle du cone", "deg");
                appendNumber(out, *action, "minRadius", "Rayon min", "m");
                appendNumber(out, *action, "maxRadius", "Rayon max", "m");
                appendNumber(out, *action, "extinguishStrength", "Puissance d'extinction", "");
                appendNumber(out, *action, "maxRangeExtinguishStrength", "Puissance a portee max", "");
                appendNumber(out, *action, "ammoPerSecond", "Consommation", "munitions/s");
            }
        }

        if (attachmentModifier)
            appendWeaponModifierReport(out, weaponModifiers);

        return out.str();
    }

private:
    struct ItemKinds
    {
        bool weapon = false;
        bool consumable = false;
    };

    static std::string lower(std::string value) { return TextUtils::toLowerStr(std::move(value)); }

    static void inspectKinds(const SpecialItemJson& node, ItemKinds& kinds)
    {
        if (node.is_object())
        {
            auto typeIt = node.find("_Type_");
            if (typeIt != node.end() && typeIt->is_string())
            {
                const std::string type = lower(typeIt->get<std::string>());
                kinds.weapon = kinds.weapon || type.find("scitemweaponcomponentparams") != std::string::npos;
                kinds.consumable = kinds.consumable || type.find("scitemconsumableparams") != std::string::npos;
            }
            for (auto it = node.begin(); it != node.end(); ++it)
                inspectKinds(it.value(), kinds);
        }
        else if (node.is_array())
            for (const auto& element : node) 
                inspectKinds(element, kinds);
    }

    static std::vector<const SpecialItemJson*> findTyped(const SpecialItemJson& node, const std::string& type)
    {
        std::vector<const SpecialItemJson*> found;
        collectTyped(node, lower(type), found);
        return found;
    }

    static void collectTyped(const SpecialItemJson& node, const std::string& type, std::vector<const SpecialItemJson*>& found)
    {
        if (node.is_object())
        {
            auto it = node.find("_Type_");
            if (it != node.end() && it->is_string() && lower(it->get<std::string>()) == type)
                found.push_back(&node);
            for (auto child = node.begin(); child != node.end(); ++child)
                collectTyped(child.value(), type, found);
        }
        else if (node.is_array())
            for (const auto& element : node)
                collectTyped(element, type, found);
    }

    static std::vector<const SpecialItemJson*> findTypesContaining(const SpecialItemJson& node, const std::string& token)
    {
        std::vector<const SpecialItemJson*> found;
        collectTypesContaining(node, lower(token), found);
        return found;
    }

    static void collectTypesContaining(const SpecialItemJson& node, const std::string& token,
        std::vector<const SpecialItemJson*>& found)
    {
        if (node.is_object())
        {
            if (lower(stringValue(node, "_Type_")).find(token) != std::string::npos)
                found.push_back(&node);
            for (auto child = node.begin(); child != node.end(); ++child)
                collectTypesContaining(child.value(), token, found);
        }
        else if (node.is_array())
            for (const auto& element : node)
                collectTypesContaining(element, token, found);
    }

    static double findNumberRecursive(const SpecialItemJson& node, const std::string& key, bool& found)
    {
        if (node.is_object())
        {
            auto value = node.find(key);
            if (value != node.end() && value->is_number()) {
                found = true;
                return value->get<double>();
            }
            for (auto child = node.begin(); child != node.end(); ++child)
            {
                bool nested = false;
                const double result = findNumberRecursive(child.value(), key, nested);
                if (nested) { 
                    found = true;
                    return result;
                }
            }
        }
        else if (node.is_array())
            for (const auto& element : node)
            {
                bool nested = false;
                const double result = findNumberRecursive(element, key, nested);
                if (nested) {
                    found = true;
                    return result;
                }
            }
        return 0.0;
    }

    static void appendWeaponModifierReport(std::ostringstream& out, const std::vector<const SpecialItemJson*>& modifiers)
    {
        static const std::vector<std::pair<std::string, std::string>> stats = {
            { "damageMultiplier", "Degats" }, { "fireRateMultiplier", "Cadence" },
            { "projectileSpeedMultiplier", "Vitesse projectile" }, { "spreadMultiplier", "Dispersion" },
            { "recoilMultiplier", "Recul" }, { "reloadTimeMultiplier", "Temps de rechargement" },
            { "magazineSizeMultiplier", "Capacite du chargeur" }
        };
        out << "\n=== MODIFICATEURS D'ARME ===\n";
        for (const auto* component : modifiers)
        {
            for (const auto& stat : stats)
            {
                bool has = false;
                const double value = findNumberRecursive(*component, stat.first, has);
                if (!has || std::abs(value - 1.0) < 0.0001)
                    continue;
                const double pct = (value - 1.0) * 100.0;
                out << "  " << stat.second << " : x" << numberText(value) << " ("
                    << (pct > 0.0 ? "+" : "") << numberText(pct) << "%)\n";
            }
        }
    }

    static const SpecialItemJson* childObject(const SpecialItemJson& node, const std::string& key)
    {
        auto it = node.find(key);
        return it != node.end() && it->is_object() ? &*it : nullptr;
    }

    static std::string stringValue(const SpecialItemJson& node, const std::string& key)
    {
        auto it = node.find(key);
        return it != node.end() && it->is_string() ? it->get<std::string>() : std::string{};
    }

    static double numberValue(const SpecialItemJson& node, const std::string& key, bool& hasValue)
    {
        auto it = node.find(key);
        hasValue = it != node.end() && it->is_number();
        return hasValue ? it->get<double>() : 0.0;
    }

    static std::string numberText(double value)
    {
        std::ostringstream out;
        out << std::fixed << std::setprecision(2) << value;
        std::string s = out.str();
        while (!s.empty() && s.back() == '0')
            s.pop_back();
        if (!s.empty() && s.back() == '.') 
            s.pop_back();
        return s;
    }

    static void appendNumber(std::ostringstream& out, const SpecialItemJson& node, const std::string& key, const std::string& label, const std::string& unit)
    {
        bool hasValue = false;
        double value = numberValue(node, key, hasValue);
        if (hasValue)
            out << "    " << label << " : " << numberText(value) << (unit.empty() ? "" : " " + unit) << "\n";
    }

    static std::filesystem::path findConsumableDatabase(const std::filesystem::path& itemPath, const CatalogData& catalog)
    {
        for (const auto& entry : catalog.entries)
            if (lower(entry.filePath.filename().string()) == "consumabletypes.json")
                return entry.filePath;

        std::filesystem::path dir = itemPath.parent_path();
        for (int i = 0; i < 12 && !dir.empty(); ++i, dir = dir.parent_path())
        {
            const auto candidate = dir / "libs" / "foundry" / "records" / "consumabletypesdatabase" / "consumabletypes.json";
            std::error_code ec;
            if (std::filesystem::is_regular_file(candidate, ec))
                return candidate;
        }
        return {};
    }

    static const SpecialItemJson* findRecordById(const SpecialItemJson& node, const std::string& id)
    {
        if (node.is_object())
        {
            auto it = node.find("_RecordId_");
            if (it != node.end() && it->is_string() && lower(it->get<std::string>()) == lower(id))
                return &node;
            for (auto child = node.begin(); child != node.end(); ++child)
                if (const auto* found = findRecordById(child.value(), id))
                    return found;
        }
        else if (node.is_array())
            for (const auto& element : node)
                if (const auto* found = findRecordById(element, id))
                    return found;
        return nullptr;
    }

    static std::string localized(const std::string& value, const std::unordered_map<std::string, std::string>& localization)
    {
        if (value.empty() || value[0] != '@')
            return value;
        auto it = localization.find(lower(value.substr(1)));
        return it == localization.end() ? value.substr(1) : it->second;
    }

    static void appendSubtype(std::ostringstream& out, const std::string& id,
        const SpecialItemJson& database,
        const std::unordered_map<std::string, std::string>& localization,
        std::set<std::string>& emitted,
        double consumedMicroScu = 0.0)
    {
        if (id.empty() || !emitted.insert(lower(id)).second || database.is_discarded())
            return;
        const SpecialItemJson* record = findRecordById(database, id);
        if (!record)
            return;

        const std::string typeName = stringValue(*record, "typeName");
        const std::string name = localized(stringValue(*record, "consumableName"), localization);
        out << "    Substance : " << (typeName.empty() ? name : typeName);
        if (!name.empty() && !typeName.empty() && name != typeName)
            out << " (" << name << ")";
        out << "\n";

        auto effects = record->find("effectsPerMicroSCU");
        if (effects != record->end() && effects->is_array())
        {
            for (const auto& effect : *effects)
            {
                const std::string effectType = lower(stringValue(effect, "_Type_"));
                if (effectType == "consumableeffecthealth")
                {
                    appendNumber(out, effect, "healthChange", "Sante restauree par microSCU", "HP");
                    if (consumedMicroScu > 0.0)
                    {
                        bool hasHealth = false;
                        const double perUnit = numberValue(effect, "healthChange", hasHealth);
                        if (hasHealth)
                            out << "    Sante max. theorique pour la dose complete : " << numberText(perUnit * consumedMicroScu) << " HP\n";
                    }
                }
                else if (effectType == "consumableeffectmodifyactorstatus")
                {
                    const std::string stat = stringValue(effect, "statType");
                    bool has = false;
                    const double amount = numberValue(effect, "statPointChange", has);
                    if (has && !stat.empty())
                        out << "    Effet " << stat << " : " << numberText(amount) << " par microSCU\n";
                }
                else if (effectType == "consumableeffectaddbuffeffect")
                {
                    const std::string buff = stringValue(effect, "buffType");
                    if (!buff.empty())
                        out << "    Effet : " << buff << "\n";
                }
            }
        }
    }

    static void appendConsumablePayload(std::ostringstream& out, const SpecialItemJson& component,
        const std::filesystem::path& itemPath, const CatalogData& catalog,
        const std::unordered_map<std::string, std::string>& localization)
    {
        std::vector<std::pair<std::string, double>> contents;
        collectConsumableContents(component, contents);
        if (contents.empty())
            return;
        out << "  Effets du consommable :\n";
        const SpecialItemJson* volumeNode = childObject(component, "consumableVolume");
        bool hasVolume = false;
        const double volume = volumeNode ? numberValue(*volumeNode, "microSCU", hasVolume) : 0.0;
        if (volumeNode) 
            appendNumber(out, *volumeNode, "microSCU", "Volume de la dose", "microSCU");
        std::set<std::string> emitted;
        SpecialItemJson database = loadConsumableDatabase(itemPath, catalog);
        for (const auto& content : contents)
            appendSubtype(out, content.first, database, localization, emitted, hasVolume ? volume * content.second : 0.0);
    }

    static void collectConsumableContents(const SpecialItemJson& node, std::vector<std::pair<std::string, double>>& contents)
    {
        if (node.is_object())
        {
            auto type = node.find("_Type_");
            if (type != node.end() && type->is_string() && lower(type->get<std::string>()) == "consumablecontent")
            {
                const SpecialItemJson* subtype = childObject(node, "consumableSubtype");
                if (subtype)
                {
                    const std::string id = stringValue(*subtype, "_RecordId_");
                    bool hasRatio = false;
                    const double ratio = numberValue(node, "ratio", hasRatio);
                    if (!id.empty()) contents.emplace_back(id, hasRatio ? ratio : 1.0);
                }
            }
            for (auto it = node.begin(); it != node.end(); ++it)
                collectConsumableContents(it.value(), contents);
        }
        else if (node.is_array())
            for (const auto& element : node)
                collectConsumableContents(element, contents);
    }

    static SpecialItemJson loadConsumableDatabase(const std::filesystem::path& itemPath, const CatalogData& catalog)
    {
        const auto databasePath = findConsumableDatabase(itemPath, catalog);
        if (databasePath.empty())
            return SpecialItemJson{};
        std::ifstream file(databasePath, std::ios::binary);
        if (!file.is_open())
            return SpecialItemJson{};
        SpecialItemJson database = SpecialItemJson::parse(file, nullptr, false);
        return database.is_discarded() ? SpecialItemJson{} : database;
    }
};

#endif
