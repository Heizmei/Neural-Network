#ifndef MEDICAL_ANALYZER_H
#define MEDICAL_ANALYZER_H

#include <iomanip>
#include <sstream>
#include <string>
#include <vector>
#include "ItemCategory.h"

class MedicalAnalyzer
{
    using Json = nlohmann::json;

public:
    static std::string buildReport(const Json& root)
    {
        if (ItemCategoryClassifier::classify(root) != ItemCategory::MedicalEquipment) return {};
        const auto actions = findHealingActions(root);
        std::ostringstream out;
        out << "\n=== EQUIPEMENT MEDICAL ===\n";
        out << "  Type : " << (actions.empty() ? "Consommable ou accessoire medical" : "Dispositif de soin a distance") << "\n";
        for (const Json* action : actions)
        {
            const std::string mode = text(*action, "healingMode");
            const std::string name = text(*action, "name");
            out << "  Mode " << (!mode.empty() ? mode : (!name.empty() ? name : "principal")) << ":\n";
            appendNumber(out, *action, "maxDistance", "Portee max", "m");
            appendNumber(out, *action, "maxSensorDistance", "Portee capteur", "m");
            appendNumber(out, *action, "mSCUPerSec", "Debit de ressource", "mSCU/s");
            appendNumber(out, *action, "ammoPerMSCU", "Munitions par mSCU", "");
            appendNumber(out, *action, "healingBreakTime", "Interruption du soin", "s");
            appendNumber(out, *action, "maxDoseForAutoAdjustment", "Dose max pour ajustement auto", "");
            const std::string ammo = text(*action, "medicalAmmoType");
            if (!ammo.empty())
                out << "    Reserve medicale : " << ammo << "\n";
        }
        if (actions.empty())
            out << "  Les effets detailles sont lus depuis les donnees de consommable lorsque ce record en contient.\n";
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
    static void collectHealingActions(const Json& node, std::vector<const Json*>& found)
    {
        if (node.is_object())
        {
            const std::string type = TextUtils::toLowerStr(text(node, "_Type_"));
            if (type == "sweaponactionfirehealingbeamparams")
                found.push_back(&node);
            for (auto it = node.begin(); it != node.end(); ++it)
                collectHealingActions(it.value(), found);
        }
        else if (node.is_array())
            for (const auto& item : node)
                collectHealingActions(item, found);
    }
    static std::vector<const Json*> findHealingActions(const Json& root)
    {
        std::vector<const Json*> found;
        collectHealingActions(root, found);
        return found;
    }
};

#endif
