#ifndef EXPLOSIVE_ANALYZER_H
#define EXPLOSIVE_ANALYZER_H

#include <iomanip>
#include <sstream>
#include <string>
#include <utility>
#include <vector>
#include "CatalogTypes.h"
#include "Json/json.hpp"

class ExplosiveAnalyzer
{
    using Json = nlohmann::json;

public:
    static std::string buildReport(const Json& root)
    {
        const auto missiles = findTypesContaining(root, "scitemmissileparams");
        const auto bombs = findTypesContaining(root, "scitembombparams");
        const auto explosions = findTypesContaining(root, "striggerabledevicesbehaviorexplosionparams");
        if (missiles.empty() && bombs.empty() && explosions.empty())
            return {};

        std::ostringstream out;
        out << "\n=== EXPLOSIFS / MISSILES ===\n";
        appendMissiles(out, missiles);
        appendBombs(out, bombs);
        appendTriggeredExplosions(out, explosions);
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
            out << "    " << label << " : " << format(value) << (unit.empty() ? "" : " " + unit) << "\n";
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
    static const Json* findObjectContainingKey(const Json& node, const std::string& key)
    {
        if (node.is_object())
        {
            auto value = node.find(key);
            if (value != node.end() && value->is_object())
                return &*value;
            for (auto it = node.begin(); it != node.end(); ++it)
                if (const auto* found = findObjectContainingKey(it.value(), key))
                    return found;
        }
        else if (node.is_array())
            for (const auto& item : node)
                if (const auto* found = findObjectContainingKey(item, key))
                    return found;
        return nullptr;
    }
    static double findNumber(const Json& node, const std::string& key, bool& found)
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
                const double result = findNumber(it.value(), key, nested);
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
                const double result = findNumber(item, key, nested);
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
        bool header = false;
        for (const auto& type : types)
        {
            bool found = false;
            const double value = findNumber(node, type.first, found);
            if (!found || value <= 0.0)
                continue;
            if (!header) { 
                out << "    Degats par type :\n";
                header = true;
            }
            out << "      " << type.second << " : " << format(value) << "\n";
        }
    }
    static void appendMissiles(std::ostringstream& out, const std::vector<const Json*>& missiles)
    {
        for (size_t i = 0; i < missiles.size(); ++i)
        {
            const Json& missile = *missiles[i];
            out << "  Missile" << (missiles.size() > 1 ? " " + std::to_string(i + 1) : "") << ":\n";
            appendNumber(out, missile, "maxLifetime", "Duree de vie max", "s");
            appendNumber(out, missile, "armTime", "Temps d'armement", "s");
            appendNumber(out, missile, "igniteTime", "Delai d'allumage", "s");
            appendNumber(out, missile, "explosionSafetyDistance", "Distance de securite", "m");
            const Json* targeting = findObjectContainingKey(missile, "targetingParams");
            if (targeting)
            {
                const std::string signal = text(*targeting, "trackingSignalType");
                if (!signal.empty()) 
                    out << "    Type de guidage : " << signal << "\n";
                appendNumber(out, *targeting, "trackingSignalMin", "Signal min pour verrouillage", "");
                appendNumber(out, *targeting, "minRatioForLock", "Ratio min de verrouillage", "");
                appendNumber(out, *targeting, "lockIncreaseRate", "Vitesse de verrouillage", "");
                appendNumber(out, *targeting, "lockTime", "Temps de verrouillage", "s");
                appendNumber(out, *targeting, "lockingAngle", "Angle de verrouillage", "deg");
                appendNumber(out, *targeting, "lockRangeMin", "Portee min de verrouillage", "m");
                appendNumber(out, *targeting, "lockRangeMax", "Portee max de verrouillage", "m");
            }
            const Json* propulsion = findObjectContainingKey(missile, "GCSParams");
            if (propulsion)
            {
                appendNumber(out, *propulsion, "linearSpeed", "Vitesse", "m/s");
                appendNumber(out, *propulsion, "fuelTankSize", "Reserve de carburant", "");
                appendNumber(out, *propulsion, "boostPhaseDuration", "Duree de propulsion", "s");
            }
            const Json* blast = findObjectContainingKey(missile, "explosionParams");
            if (blast)
            {
                appendNumber(out, *blast, "minRadius", "Rayon d'explosion min", "m");
                appendNumber(out, *blast, "maxRadius", "Rayon d'explosion max", "m");
                appendDamage(out, *blast);
            }
        }
    }
    static void appendBombs(std::ostringstream& out, const std::vector<const Json*>& bombs)
    {
        for (size_t i = 0; i < bombs.size(); ++i)
        {
            const Json& bomb = *bombs[i];
            out << "  Bombe" << (bombs.size() > 1 ? " " + std::to_string(i + 1) : "") << ":\n";
            appendNumber(out, bomb, "armTime", "Temps d'armement", "s");
            appendNumber(out, bomb, "igniteTime", "Delai d'allumage", "s");
            appendNumber(out, bomb, "projectileProximity", "Distance de declenchement", "m");
            const Json* blast = findObjectContainingKey(bomb, "explosionParams");
            if (blast)
            {
                appendNumber(out, *blast, "minRadius", "Rayon d'explosion min", "m");
                appendNumber(out, *blast, "maxRadius", "Rayon d'explosion max", "m");
                appendDamage(out, *blast);
            }
        }
    }
    static void appendTriggeredExplosions(std::ostringstream& out, const std::vector<const Json*>& explosions)
    {
        for (size_t i = 0; i < explosions.size(); ++i)
        {
            const Json& explosion = *explosions[i];
            const Json* blast = findObjectContainingKey(explosion, "explosionParams");
            if (!blast) 
                continue;
            out << "  Explosif" << (explosions.size() > 1 ? " " + std::to_string(i + 1) : "") << ":\n";
            appendNumber(out, explosion, "detonationDelay", "Delai de detonation", "s");
            appendNumber(out, explosion, "countdown", "Compte a rebours", "s");
            appendNumber(out, *blast, "minRadius", "Rayon min", "m");
            appendNumber(out, *blast, "maxRadius", "Rayon max", "m");
            appendNumber(out, *blast, "pressure", "Pression", "");
            appendDamage(out, *blast);
        }
    }
};

#endif
