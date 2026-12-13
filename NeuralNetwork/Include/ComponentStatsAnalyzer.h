#ifndef COMPONENT_STATS_ANALYZER_H
#define COMPONENT_STATS_ANALYZER_H

#include <algorithm>
#include <iomanip>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>
#include "CatalogTypes.h"
#include "Json/json.hpp"

// Small, typed stat sheets for ship systems whose useful fields do not fit the
// generic weapon / vehicle summary. Reads DataCore names and AttachDef type tags;
// it never depends on a ship or component's internal item name.
class ComponentStatsAnalyzer
{
    using Json = nlohmann::json;
    struct Metric { const char* key; const char* label; const char* unit; };

public:
    static std::string buildReport(const Json& root)
    {
        std::string family = detectFamily(root);
        if (family.empty()) 
            return {};
        std::ostringstream out;
        out << "\n=== " << familyHeader(family) << " ===\n";
        std::set<std::string> emitted;
        appendFamilyMetrics(root, family, out, emitted);
        if (family == "shield") 
            appendShieldTypes(root, out, emitted);
        if (family == "radar") 
            appendRadarBands(root, out, emitted);
        if (emitted.empty())
            return {};
        return out.str();
    }

private:
    static std::string lower(std::string value) { return TextUtils::toLowerStr(std::move(value)); }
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
    static std::string detectFamily(const Json& root)
    {
        const std::vector<std::pair<std::string, std::string>> types = {
            { "shieldgenerator", "shield" }, { "cooler", "cooler" },
            { "quantumdrive", "quantum" }, { "radarcomponent", "radar" },
            { "quantuminterdiction", "qed" }, { "scitemempparams", "emp" },
            { "jumpdrive", "jump" }
        };
        for (const auto& match : types)
            if (containsType(root, match.first)) 
                return match.second;

        std::string attachType = findAttachType(root);
        if (attachType.find("shield") != std::string::npos)
            return "shield";
        if (attachType.find("cooler") != std::string::npos)
            return "cooler";
        if (attachType.find("quantumdrive") != std::string::npos)
            return "quantum";
        if (attachType.find("radar") != std::string::npos)
            return "radar";
        if (attachType.find("jumpdrive") != std::string::npos)
            return "jump";
        if (attachType.find("powerplant") != std::string::npos)
            return "power";
        if (attachType.find("fueltank") != std::string::npos)
            return "fuel";
        return {};
    }
    static bool containsType(const Json& node, const std::string& value)
    {
        if (node.is_object())
        {
            if (lower(text(node, "_Type_")).find(value) != std::string::npos)
                return true;
            for (auto it = node.begin(); it != node.end(); ++it) 
                if (containsType(it.value(), value)) 
                    return true;
        }
        else if (node.is_array())
            for (const auto& item : node) 
                if (containsType(item, value))
                    return true;
        return false;
    }
    static std::string findAttachType(const Json& node)
    {
        if (node.is_object())
        {
            auto attach = node.find("AttachDef");
            if (attach != node.end() && attach->is_object())
                return lower(text(*attach, "Type") + " " + text(*attach, "SubType"));
            for (auto it = node.begin(); it != node.end(); ++it)
            {
                std::string found = findAttachType(it.value());
                if (!found.empty()) 
                    return found;
            }
        }
        else if (node.is_array())
            for (const auto& item : node)
            {
                std::string found = findAttachType(item);
                if (!found.empty())
                    return found;
            }
        return {};
    }
    static const char* familyHeader(const std::string& family)
    {
        if (family == "shield")
            return "GENERATEUR DE BOUCLIER";
        if (family == "cooler")
            return "REFROIDISSEMENT";
        if (family == "power")
            return "CENTRALE ELECTRIQUE";
        if (family == "quantum")
            return "PROPULSION QUANTIQUE";
        if (family == "radar")
            return "RADAR / CAPTEUR";
        if (family == "qed")
            return "INTERDICTION QUANTIQUE";
        if (family == "emp") 
            return "GENERATEUR EMP";
        if (family == "jump")
            return "PROPULSION DE SAUT";
        return "COMPOSANT";
    }
    static std::vector<Metric> metricsFor(const std::string& family)
    {
        if (family == "shield") return {
            { "MaxShieldHealth", "Points de bouclier max", "HP" }, { "MaxShieldRegen", "Regeneration max", "HP/s" },
            { "ReservePoolInitialHealthRatio", "Reserve initiale", "%" }, { "ReservePoolMaxHealthRatio", "Reserve max", "%" },
            { "ReservePoolRegenRateRatio", "Regeneration de reserve", "%" }, { "ReservePoolDrainRateRatio", "Vidange de reserve", "%" }
        };
        if (family == "cooler") return {
            { "CoolingRate", "Capacite de refroidissement", "" }, { "MaxCoolingRate", "Refroidissement max", "" },
            { "ThermalEnergyDraw", "Consommation thermique", "" }, { "PowerDraw", "Consommation electrique", "" },
            { "PowerBase", "Charge electrique de base", "" }, { "MaxTemperature", "Temperature max", "C" },
            { "MinTemperature", "Temperature min", "C" }, { "OverheatTemperature", "Temperature de surchauffe", "C" },
            { "RecoveryTemperature", "Temperature de recuperation", "C" }, { "OverclockPerformance", "Gain d'overclock", "%" },
            { "OverpowerPerformance", "Gain de surcharge", "%" }
        };
        if (family == "quantum") return {
            { "driveSpeed", "Vitesse quantum", "m/s" }, { "jumpRange", "Distance de saut", "m" },
            { "disconnectRange", "Distance de deconnexion", "m" }, { "quantumFuelRequirement", "Consommation de carburant", "SCU/s" },
            { "spoolUpTime", "Temps de spool", "s" }, { "cooldownTime", "Temps de recharge", "s" },
            { "stageOneAccelRate", "Acceleration etape 1", "" }, { "stageTwoAccelRate", "Acceleration etape 2", "" },
            { "interdictionEffectTime", "Duree d'effet d'interdiction", "s" }
        };
        if (family == "radar") return {
            { "sensitivityAddition", "Bonus de sensibilite", "" }, { "range", "Portee", "m" }, { "maxRange", "Portee max", "m" }
        };
        if (family == "qed") return {
            { "jammerRange", "Portee de brouillage", "m" }, { "radiusMeters", "Rayon d'interdiction", "m" },
            { "chargeTimeSecs", "Temps de charge", "s" }, { "activationPhaseDuration_seconds", "Duree d'activation", "s" },
            { "disperseChargeTimeSeconds", "Temps de dispersion", "s" }, { "dischargeTimeSecs", "Temps de decharge", "s" },
            { "cooldownTimeSecs", "Temps de recharge", "s" }
        };
        if (family == "emp") return {
            { "chargeTime", "Temps de charge", "s" }, { "unleashTime", "Temps de declenchement", "s" },
            { "distortionDamage", "Degats de distorsion", "" }, { "minEmpRadius", "Rayon EMP min", "m" },
            { "empRadius", "Rayon EMP max", "m" }, { "cooldownTime", "Temps de recharge", "s" }
        };
        if (family == "jump") return {
            { "alignmentRate", "Vitesse d'alignement", "" }, { "alignmentDecayRate", "Decroissance d'alignement", "" },
            { "tuningRate", "Vitesse de calibrage", "" }, { "fuelUsageEfficiencyMultiplier", "Efficacite carburant", "" }
        };
        if (family == "power") return {
            { "powerSegmentGeneration", "Generation electrique", "" }, { "powerOutput", "Sortie electrique", "" },
            { "PowerBase", "Puissance de base", "" }, { "PowerDraw", "Consommation", "" }
        };
        if (family == "fuel") return {
            { "capacity", "Capacite", "" }, { "maxCapacity", "Capacite max", "" },
            { "fuelCapacity", "Reserve de carburant", "" }, { "quantumFuelCapacity", "Reserve de carburant quantum", "" }
        };
        return {};
    }
    static void appendFamilyMetrics(const Json& node, const std::string& family,
        std::ostringstream& out, std::set<std::string>& emitted)
    {
        if (node.is_object())
        {
            const auto metrics = metricsFor(family);
            for (const auto& metric : metrics)
            {
                bool has = false;
                const double value = number(node, metric.key, has);
                if (!has || value == 0.0)
                    continue;
                const std::string label = metric.label;
                const double displayedValue = family == "quantum" && std::string(metric.key) == "quantumFuelRequirement" ? value / 1000000.0 : value;
                const std::string unique = label + "|" + format(displayedValue);
                if (emitted.insert(unique).second)
                {
                    std::string display = format(displayedValue);
                    if (std::string(metric.unit) == "%")
                        display = format(displayedValue * 100.0) + "%";
                    else if (*metric.unit)
                        display += " " + std::string(metric.unit);
                    out << "  " << label << " : " << display << "\n";
                }
            }
            for (auto it = node.begin(); it != node.end(); ++it)
                appendFamilyMetrics(it.value(), family, out, emitted);
        }
        else if (node.is_array())
            for (const auto& item : node)
                appendFamilyMetrics(item, family, out, emitted);
    }
    static void appendShieldTypes(const Json& node, std::ostringstream& out, std::set<std::string>& emitted)
    {
        if (node.is_object())
        {
            for (const char* key : { "ShieldResistance", "ShieldAbsorption" })
            {
                auto entries = node.find(key);
                if (entries == node.end() || !entries->is_array())
                    continue;
                static const char* labels[] = { "Physique", "Energie", "Distorsion", "Thermique", "Biochimique", "Etourdissement" };
                size_t index = 0;
                for (const auto& entry : *entries)
                {
                    if (index >= 6)
                        break;
                    bool hasMin = false, hasMax = false;
                    const double minValue = number(entry, "Min", hasMin), maxValue = number(entry, "Max", hasMax);
                    if (hasMin || hasMax)
                    {
                        const std::string label = std::string(key) == "ShieldResistance" ? "Resistance " + std::string(labels[index]) : "Absorption " + std::string(labels[index]);
                        std::string values = hasMin ? format(minValue) : "N/D";
                        if (hasMax && (!hasMin || std::abs(maxValue - minValue) > 0.0001))
                            values += " a " + format(maxValue);
                        const std::string unique = label + "|" + values;
                        if (emitted.insert(unique).second)
                            out << "  " << label << " : " << values << "\n";
                    }
                    ++index;
                }
            }
            for (auto it = node.begin(); it != node.end(); ++it) 
                appendShieldTypes(it.value(), out, emitted);
        }
        else if (node.is_array())
            for (const auto& item : node)
                appendShieldTypes(item, out, emitted);
    }

    static void appendRadarBands(const Json& node, std::ostringstream& out, std::set<std::string>& emitted)
    {
        static const char* labels[] = { "EM", "IR", "CS", "DB", "RS", "ID", "Scan 1", "Scan 2" };
        if (node.is_object())
        {
            auto detection = node.find("signatureDetection");
            if (detection != node.end() && detection->is_array())
            {
                size_t index = 0;
                for (const auto& band : *detection)
                {
                    if (index >= sizeof(labels) / sizeof(labels[0]))
                        break;
                    const std::string suffix = " " + std::string(labels[index]);
                    for (const auto& metric : std::vector<std::pair<std::string, std::string>>{
                        { "sensitivity", "Sensibilite" }, { "groundSensitivity", "Sensibilite au sol" }, { "piercing", "Penetration du signal" } })
                    {
                        bool has = false;
                        const double value = number(band, metric.first, has);
                        const std::string unique = metric.second + suffix + "|" + format(value);
                        if (has && emitted.insert(unique).second)
                            out << "  " << metric.second << suffix << " : " << format(value) << "\n";
                    }
                    for (const auto& flag : std::vector<std::pair<std::string, std::string>>{
                        { "permitPassiveDetection", "Detection passive" }, { "permitActiveDetection", "Detection active" } })
                    {
                        auto value = band.find(flag.first);
                        if (value == band.end() || !value->is_boolean())
                            continue;
                        const std::string unique = flag.second + suffix + "|" + (value->get<bool>() ? "oui" : "non");
                        if (emitted.insert(unique).second)
                            out << "  " << flag.second << suffix << " : " << (value->get<bool>() ? "oui" : "non") << "\n";
                    }
                    ++index;
                }
            }
            for (auto it = node.begin(); it != node.end(); ++it) 
                appendRadarBands(it.value(), out, emitted);
        }
        else if (node.is_array())
            for (const auto& item : node)
                appendRadarBands(item, out, emitted);
    }
};

#endif
