#ifndef MINING_ANALYZER_H
#define MINING_ANALYZER_H

#include <algorithm>
#include <iomanip>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>
#include "CatalogTypes.h"
#include "Json/json.hpp"

class MiningAnalyzer
{
    using Json = nlohmann::json;

public:
    static std::string buildReport(const Json& root, bool& suppressStandaloneHealth)
    {
        if (!isMiningItem(root)) return {};
        suppressStandaloneHealth = true;

        std::ostringstream out;
        out << "\n=== EQUIPEMENT DE MINAGE ===\n";
        const auto miningLaserParams = findTypesContaining(root, "mininglaserparams");
        const auto miningModifierParams = findTypesContaining(root, "itemminingmodifierparams");
        const auto miningActions = findTyped(root, "SWeaponActionFireBeamParams");
        if (!miningLaserParams.empty())
            out << "  Famille : tete / outil laser de minage\n";
        else if (!miningModifierParams.empty())
            out << "  Famille : module ou gadget de modification miniere\n";
        else 
            out << "  Famille : equipement minier\n";

        for (const Json* action : miningActions)
        {
            const std::string name = text(*action, "name");
            out << "  Faisceau " << (name.empty() ? "principal" : name) << ":\n";
            appendNumber(out, *action, "laserPower", "Puissance laser", "");
            appendNumber(out, *action, "minLaserPower", "Puissance laser min", "");
            appendNumber(out, *action, "maxLaserPower", "Puissance laser max", "");
            appendNumber(out, *action, "minEnergyDraw", "Consommation energie min", "");
            appendNumber(out, *action, "maxEnergyDraw", "Consommation energie max", "");
            appendNumber(out, *action, "fullDamageRange", "Portee a pleine puissance", "m");
            appendNumber(out, *action, "zeroDamageRange", "Portee de perte de puissance", "m");
            appendNumber(out, *action, "heatPerSecond", "Chaleur produite", "/s");
            appendNumber(out, *action, "wearPerSecond", "Usure", "/s");
            appendNumber(out, *action, "chargeUpTime", "Temps de charge", "s");
            appendNumber(out, *action, "chargeDownTime", "Temps de decharge", "s");
        }

        std::set<std::string> emitted;
        collectMiningStats(root, "", out, emitted);
        if (emitted.empty() && miningActions.empty())
            out << "  Le fichier identifie l'equipement comme minier, mais ne contient pas de valeur de performance exploitable.\n";
        return out.str();
    }

    static bool isMiningItem(const Json& root)
    {
        return containsMiningType(root) || attachDefMentionsMining(root);
    }

private:
    static std::string lower(std::string value) { return TextUtils::toLowerStr(std::move(value)); }

    static std::string text(const Json& node, const std::string& key)
    {
        auto it = node.find(key);
        return it != node.end() && it->is_string() ? it->get<std::string>() : std::string{};
    }

    static double number(const Json& node, const std::string& key, bool& valid)
    {
        auto it = node.find(key);
        valid = it != node.end() && it->is_number();
        return valid ? it->get<double>() : 0.0;
    }

    static std::string format(double value)
    {
        std::ostringstream out;
        out << std::fixed << std::setprecision(2) << value;
        std::string result = out.str();
        while (!result.empty() && result.back() == '0')
            result.pop_back();
        if (!result.empty() && result.back() == '.')
            result.pop_back();
        return result;
    }

    static void appendNumber(std::ostringstream& out, const Json& node, const std::string& key,
        const std::string& label, const std::string& unit)
    {
        bool valid = false;
        const double value = number(node, key, valid);
        if (valid && value != 0.0) 
            out << "    " << label << " : " << format(value) << (unit.empty() ? "" : " " + unit) << "\n";
    }

    static bool containsMiningType(const Json& node)
    {
        if (node.is_object())
        {
            const std::string type = lower(text(node, "_Type_"));
            if (TextUtils::containsAny(type, { "mininglaserparams", "itemminingmodifierparams", "itemmineablerockmodifierparams", "miningfilteritemmodifierparams", "fireminingbeamparams" }))
                return true;
            for (auto it = node.begin(); it != node.end(); ++it) if (containsMiningType(it.value()))
                return true;
        }
        else if (node.is_array())
            for (const auto& item : node)
                if (containsMiningType(item))
                    return true;
        return false;
    }

    static bool attachDefMentionsMining(const Json& node)
    {
        if (node.is_object())
        {
            auto attach = node.find("AttachDef");
            if (attach != node.end() && attach->is_object())
            {
                std::string metadata = lower(text(*attach, "Type") + " " + text(*attach, "SubType") + " " + text(*attach, "Tags"));
                auto loc = attach->find("Localization");
                if (loc != attach->end() && loc->is_object())
                    metadata += " " + lower(text(*loc, "Name") + " " + text(*loc, "Description"));
                if (metadata.find("mining") != std::string::npos || metadata.find("mineable") != std::string::npos)
                    return true;
            }
            for (auto it = node.begin(); it != node.end(); ++it)
                if (attachDefMentionsMining(it.value()))
                    return true;
        }
        else if (node.is_array())
            for (const auto& item : node)
                if (attachDefMentionsMining(item))
                    return true;
        return false;
    }

    static std::vector<const Json*> findTypesContaining(const Json& node, const std::string& token)
    {
        std::vector<const Json*> found;
        collectTypesContaining(node, token, found);
        return found;
    }

    static void collectTypesContaining(const Json& node, const std::string& token, std::vector<const Json*>& found)
    {
        if (node.is_object())
        {
            if (lower(text(node, "_Type_")).find(token) != std::string::npos)
                found.push_back(&node);
            for (auto it = node.begin(); it != node.end(); ++it) 
                collectTypesContaining(it.value(), token, found);
        }
        else if (node.is_array())
            for (const auto& item : node) 
                collectTypesContaining(item, token, found);
    }

    static std::vector<const Json*> findTyped(const Json& node, const std::string& wanted)
    {
        std::vector<const Json*> found;
        collectTyped(node, lower(wanted), found);
        return found;
    }

    static void collectTyped(const Json& node, const std::string& wanted, std::vector<const Json*>& found)
    {
        if (node.is_object())
        {
            if (lower(text(node, "_Type_")) == wanted)
                found.push_back(&node);
            for (auto it = node.begin(); it != node.end(); ++it)
                collectTyped(it.value(), wanted, found);
        }
        else if (node.is_array())
            for (const auto& item : node) 
                collectTyped(item, wanted, found);
    }

    static std::string statLabel(const std::string& key)
    {
        const std::string low = lower(key);
        if (low == "resistancemodifier" || low == "resistance")
            return "Resistance du rocher";
        if (low == "laserinstability" || low == "instability")
            return "Instabilite laser";
        if (low == "optimalwindowratemodifier" || low == "optimalchargerate")
            return "Taux de charge optimal";
        if (low == "optimalchargewindowmodifier" || low == "optimalchargewindowsize")
            return "Taille de la fenetre optimale";
        if (low == "inertmaterialsfilter" || low == "inertmaterials" || low == "allchargerates")
            return "Filtration des matieres inertes";
        if (low == "shatterdamage" || low == "shatterdamagemodifier")
            return "Degats de fracture";
        if (low == "overchargerate" || low == "catastrophicchargewindowrate")
            return "Taux de surcharge";
        if (low == "clusterfactor")
            return "Facteur de regroupement";
        if (low == "damagemultiplier") 
            return "Puissance laser de fracture";
        if (low == "extractionlaserpowerscale" || low == "extractionpower")
            return "Puissance laser d'extraction";
        if (low == "throttlelerpspeed")
            return "Vitesse d'ajustement du laser";
        if (low == "throttleminimum") 
            return "Puissance minimale du laser";
        if (low == "charges")
            return "Charges";
        if (low == "duration") 
            return "Duree";
        return {};
    }

    static bool getNestedValue(const Json& node, double& value)
    {
        if (node.is_number()) { 
            value = node.get<double>(); 
            return true;
        }
        if (!node.is_object())
            return false;
        for (const char* key : { "value", "Value", "modifier", "Modifier" })
        {
            auto it = node.find(key);
            if (it != node.end() && it->is_number()) {
                value = it->get<double>();
                return true; 
            }
            if (it != node.end() && it->is_object() && getNestedValue(*it, value))
                return true;
        }
        return false;
    }

    static bool isMultiplicative(const Json& node)
    {
        if (!node.is_object())
            return false;
        const std::string type = lower(text(node, "_Type_"));
        if (type.find("floatmodifiermultiplicative") != std::string::npos)
            return true;
        for (auto it = node.begin(); it != node.end(); ++it) 
            if (isMultiplicative(it.value()))
                return true;
        return false;
    }

    static std::string modifierText(double value, bool multiplicative)
    {
        if (!multiplicative)
            return format(value);
        const double percent = (value - 1.0) * 100.0;
        return "x" + format(value) + " (" + (percent > 0.0 ? "+" : "") + format(percent) + "%)";
    }

    static void collectMiningStats(const Json& node, const std::string& parentPath,
        std::ostringstream& out, std::set<std::string>& emitted)
    {
        if (node.is_object())
        {
            const std::string type = lower(text(node, "_Type_"));
            const bool miningContext = parentPath.find("mining") != std::string::npos ||
                type.find("mining") != std::string::npos || type.find("mineable") != std::string::npos;
            for (auto it = node.begin(); it != node.end(); ++it)
            {
                if (it.key() == "_Type_")
                    continue;
                const std::string path = parentPath.empty() ? lower(it.key()) : parentPath + "." + lower(it.key());
                const std::string label = statLabel(it.key());
                if (miningContext && !label.empty())
                {
                    double value = 0.0;
                    if (getNestedValue(it.value(), value))
                    {
                        const std::string row = label + "|" + modifierText(value, isMultiplicative(it.value()));
                        if (emitted.insert(row).second)
                            out << "  " << label << " : " << modifierText(value, isMultiplicative(it.value())) << "\n";
                        continue;
                    }
                }
                collectMiningStats(it.value(), path, out, emitted);
            }
        }
        else if (node.is_array())
            for (const auto& item : node)
                collectMiningStats(item, parentPath, out, emitted);
    }
};

#endif
