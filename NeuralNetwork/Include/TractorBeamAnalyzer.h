#ifndef TRACTOR_BEAM_ANALYZER_H
#define TRACTOR_BEAM_ANALYZER_H

#include <iomanip>
#include <sstream>
#include <string>
#include <vector>
#include "ItemCategory.h"

class TractorBeamAnalyzer
{
    using Json = nlohmann::json;

public:
    static std::string buildReport(const Json& root)
    {
        if (ItemCategoryClassifier::classify(root) != ItemCategory::TractorTool)
            return {};
        const auto actions = findActions(root, "sweaponactionfiretractorbeamparams");
        const bool personal = ItemCategoryClassifier::isPersonalEquipment(root);
        std::ostringstream out;
        out << "\n=== FAISCEAU TRACTEUR ===\n";
        for (const Json* action : actions)
        {
            const std::string mode = text(*action, "name");
            out << "  Mode " << (mode.empty() ? "standard" : mode) << ":\n";
            appendNumber(out, *action, "minForce", "Force min", "N");
            appendNumber(out, *action, "maxForce", "Force max", "N");
            appendNumber(out, *action, "minDistance", "Portee min", "m");
            appendNumber(out, *action, "maxDistance", "Portee max", "m");
            appendNumber(out, *action, "fullStrengthDistance", "Distance de force max", "m");
            appendNumber(out, *action, "maxAngle", "Angle max", "deg");
            appendNumber(out, *action, "maxVolume", "Volume de cible max (valeur du jeu)", "");
            appendNumber(out, *action, "tetherBreakTime", "Temps avant rupture du lien", "s");

            const Json* cargo = findObjectContainingKey(*action, "cargoModeOverrideParams");
            if (cargo)
            {
                // Personal tools share a cargo-mode sentinel; it is not their
                // usable lift rating, so do not present it as a real capacity.
                if (!personal)
                    appendNumber(out, *cargo, "maxForceOverride", "Force max en mode cargo", "N");
                appendNumber(out, *cargo, "maxDistanceOverride", "Portee max en mode cargo", "m");
            }
            const Json* towing = findObjectContainingKey(*action, "towingBeamParams");
            if (towing)
            {
                appendNumber(out, *towing, "towingForce", "Force de remorquage", "N");
                appendNumber(out, *towing, "towingMaxAcceleration", "Acceleration max de remorquage", "m/s2");
                appendNumber(out, *towing, "towingMaxDistance", "Portee de remorquage", "m");
                appendNumber(out, *towing, "quantumTowMassLimit", "Masse max remorquable en quantum", "kg");
            }
        }

        if (actions.empty())
            out << "  Objet classe comme tracteur, mais aucun mode de faisceau n'est present dans ce record.\n";
        else if (findActions(root, "sweaponactionfiretractorbeamtowingparams").empty())
            out << "  Le record ne fournit pas de masse max levable directe; le volume cible max reste affiche lorsqu'il existe.\n";
        return out.str();
    }

private:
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
        bool has = false;
        const double value = number(node, key, has);
        if (has && value != 0.0) 
            out << "    " << label << " : " << format(value) << (unit.empty() ? "" : " " + unit) << "\n";
    }
    static std::vector<const Json*> findActions(const Json& node, const std::string& token)
    {
        std::vector<const Json*> found;
        collectActions(node, token, found);
        return found;
    }
    static void collectActions(const Json& node, const std::string& token, std::vector<const Json*>& found)
    {
        if (node.is_object())
        {
            const std::string type = TextUtils::toLowerStr(text(node, "_Type_"));
            if (type.find(token) != std::string::npos)
                found.push_back(&node);
            for (auto it = node.begin(); it != node.end(); ++it)
                collectActions(it.value(), token, found);
        }
        else if (node.is_array())
            for (const auto& item : node)
                collectActions(item, token, found);
    }
    static const Json* findObjectContainingKey(const Json& node, const std::string& key)
    {
        if (node.is_object())
        {
            auto it = node.find(key);
            if (it != node.end() && it->is_object()) return &*it;
            for (auto child = node.begin(); child != node.end(); ++child)
                if (const auto* found = findObjectContainingKey(child.value(), key))
                    return found;
        }
        else if (node.is_array())
            for (const auto& item : node)
                if (const auto* found = findObjectContainingKey(item, key))
                    return found;
        return nullptr;
    }
};

#endif
