#ifndef MELEE_ANALYZER_H
#define MELEE_ANALYZER_H

#include <fstream>
#include <iomanip>
#include <sstream>
#include <string>
#include <utility>
#include <vector>
#include "CatalogTypes.h"
#include "Json/json.hpp"

class MeleeAnalyzer
{
    using Json = nlohmann::json;

public:
    static bool isExplicitMeleeItem(const Json& root)
    {
        return attachDefTypeOrSubtypeMentionsMelee(root);
    }

    static std::string buildReport(const Json& root, const CatalogData& catalog)
    {
        const auto components = findTypesContaining(root, "melee");
        const bool explicitlyMelee = attachDefMentionsMelee(root);
        std::vector<Json> linkedRecords;
        bool hasCombatConfigReference = false;
        for (const Json* component : components)
        {

            const std::string type = lower(text(*component, "_Type_"));
            if (type.rfind("sweaponactionfire", 0) == 0)
                continue;

            const std::string reference = text(*component, "meleeCombatConfig");
            if (reference.empty())
                continue;
            hasCombatConfigReference = true;
            const std::string uuid = TextUtils::normalizeUuid(reference);
            const auto found = catalog.byUuid.find(uuid);
            if (found == catalog.byUuid.end())
                continue;
            std::ifstream input(found->second, std::ios::binary);
            if (!input.is_open())
                continue;
            Json linked = Json::parse(input, nullptr, false);
            if (!linked.is_discarded())
                linkedRecords.push_back(std::move(linked));
        }

        if (!explicitlyMelee && !hasCombatConfigReference)
            return {};
        std::ostringstream details;
        bool wroteModes = appendModes(root, details);
        for (const auto& linked : linkedRecords)
            wroteModes = appendModes(linked, details) || wroteModes;
        if (!explicitlyMelee && !wroteModes)
            return {};

        std::ostringstream out;
        out << "\n=== ARME DE CORPS A CORPS ===\n";
        if (explicitlyMelee)
        {
            for (const Json* component : components)
            {
                const std::string type = lower(text(*component, "_Type_"));
                if (type.rfind("sweaponactionfire", 0) == 0)
                    continue;
                appendNumber(out, *component, "attackImpulse", "Impulsion d'attaque", "");
            }
        }
        out << details.str();
        if (!wroteModes)
            out << "  Aucune donnee de combat rapproche exploitable dans les records associes.\n";
        return out.str();
    }

private:
    static std::string lower(std::string value) { return TextUtils::toLowerStr(std::move(value)); }
    static bool hasMeleeMarker(const std::string& value)
    {
        return TextUtils::hasExactWord(value, "melee") || TextUtils::hasExactWord(value, "knife") ||
            TextUtils::hasExactWord(value, "sword") ||
            TextUtils::containsAny(value, { "meleeweapon", "melee_weapon", "melee-weapon", "weaponmelee", "weapon_melee", "weapon-melee" });
    }
    static std::string text(const Json& node, const std::string& key)
    {
        auto it = node.find(key);
        return it != node.end() && it->is_string() ? it->get<std::string>() : std::string{};
    }
    static double number(const Json& node, const std::string& key, bool& has)
    {
        auto it = node.find(key);
        has = it != node.end() && it->is_number();
        return has ? it->get<double>() : 0.0;
    }
    static std::string format(double value)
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
    static void appendNumber(std::ostringstream& out, const Json& node, const std::string& key,
        const std::string& label, const std::string& unit)
    {
        bool has = false;
        const double value = number(node, key, has);
        if (has && value != 0.0)
            out << "  " << label << " : " << format(value) << (unit.empty() ? "" : " " + unit) << "\n";
    }
    static bool attachDefMentionsMelee(const Json& node)
    {
        if (node.is_object())
        {
            auto attach = node.find("AttachDef");
            if (attach != node.end() && attach->is_object())
            {
                const std::string typeAndSubtype = lower(text(*attach, "Type") + " " + text(*attach, "SubType"));
                const std::string tags = lower(text(*attach, "Tags"));
                if (hasMeleeMarker(typeAndSubtype) || hasMeleeMarker(tags))
                    return true;
            }
            for (auto it = node.begin(); it != node.end(); ++it)
                if (attachDefMentionsMelee(it.value()))
                    return true;
        }
        else if (node.is_array())
            for (const auto& item : node)
                if (attachDefMentionsMelee(item)) 
                    return true;
        return false;
    }
    static bool attachDefTypeOrSubtypeMentionsMelee(const Json& node)
    {
        if (node.is_object())
        {
            auto attach = node.find("AttachDef");
            if (attach != node.end() && attach->is_object() &&
                hasMeleeMarker(lower(text(*attach, "Type") + " " + text(*attach, "SubType")))) 
                return true;
            for (auto it = node.begin(); it != node.end(); ++it)
                if (attachDefTypeOrSubtypeMentionsMelee(it.value()))
                    return true;
        }
        else if (node.is_array())
            for (const auto& item : node)
                if (attachDefTypeOrSubtypeMentionsMelee(item))
                    return true;
        return false;
    }
    static std::vector<const Json*> findTypesContaining(const Json& node, const std::string& token)
    {
        std::vector<const Json*> found;
        collectTypesContaining(node, lower(token), found);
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
    static const Json* findArrayContainingKey(const Json& node, const std::string& key)
    {
        if (node.is_object())
        {
            auto value = node.find(key);
            if (value != node.end() && value->is_array()) 
                return &*value;
            for (auto it = node.begin(); it != node.end(); ++it)
                if (const auto* result = findArrayContainingKey(it.value(), key))
                    return result;
        }
        else if (node.is_array())
            for (const auto& item : node)
                if (const auto* result = findArrayContainingKey(item, key))
                    return result;
        return nullptr;
    }
    static double findDamage(const Json& node, const std::string& key, bool& found)
    {
        if (node.is_object())
        {
            auto value = node.find(key);
            if (value != node.end() && value->is_number()) { 
                found = true;
                return value->get<double>(); 
            }
            for (auto it = node.begin(); it != node.end(); ++it)
            {
                bool nested = false;
                const double result = findDamage(it.value(), key, nested);
                if (nested) {
                    found = true;
                    return result;
                }
            }
        }
        else if (node.is_array())
            for (const auto& item : node)
            {
                bool nested = false;
                const double result = findDamage(item, key, nested);
                if (nested) {
                    found = true;
                    return result;
                }
            }
        return 0.0;
    }
    static void appendDamage(std::ostringstream& out, const Json& node)
    {
        static const std::vector<std::pair<std::string, std::string>> types = {
            { "DamagePhysical", "Physique" }, { "DamageEnergy", "Energie" },
            { "DamageDistortion", "Distorsion" }, { "DamageThermal", "Thermique" },
            { "DamageBiochemical", "Biochimique" }, { "DamageStun", "Etourdissement" }
        };
        for (const auto& type : types)
        {
            bool found = false;
            const double value = findDamage(node, type.first, found);
            if (found && value > 0.0) 
                out << "    " << type.second << " : " << format(value) << "\n";
        }
    }
    static bool appendModes(const Json& node, std::ostringstream& out)
    {
        std::vector<const Json*> modes = findTypesContaining(node, "attackmode");
        if (modes.empty())
        {
            const Json* attackModes = findArrayContainingKey(node, "attackModes");
            if (attackModes && attackModes->is_array())
                for (const auto& mode : *attackModes)
                    modes.push_back(&mode);
        }
        for (size_t i = 0; i < modes.size(); ++i)
        {
            const std::string category = text(*modes[i], "category");
            out << "  Attaque " << (category.empty() ? std::to_string(i + 1) : category) << ":\n";
            appendNumber(out, *modes[i], "damage", "Degats", "HP");
            appendNumber(out, *modes[i], "attackImpulse", "Impulsion", "");
            appendNumber(out, *modes[i], "range", "Portee", "m");
            appendDamage(out, *modes[i]);
        }
        return !modes.empty();
    }
};

#endif
