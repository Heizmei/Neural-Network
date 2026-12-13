#ifndef WEAPON_ANALYZER_H
#define WEAPON_ANALYZER_H

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>
#include "CatalogTypes.h"
#include "ItemCategory.h"
#include "Json/json.hpp"

using WeaponJson = nlohmann::json;

class WeaponAnalyzer
{
public:
    struct FireMode
    {
        std::string name;
        std::string type;
        double fireRateRpm = 0.0;
        double beamDps = 0.0;
        double minEnergyDraw = 0.0;
        double maxEnergyDraw = 0.0;
        double fullDamageRange = 0.0;
        double zeroDamageRange = 0.0;
        double heatPerSecond = 0.0;
        double wearPerSecond = 0.0;
        double chargeUpTime = 0.0;
        double chargeDownTime = 0.0;
        double shotsPerTrigger = 1.0;
        double spreadMin = 0.0;
        double spreadMax = 0.0;
        int pelletsPerTrigger = 1;
        double damageMultiplier = 1.0;
        bool hasSpread = false;
        std::map<std::string, double> beamDamageByType;

        bool isBeam() const { return beamDps > 0.0 || !beamDamageByType.empty() || lowerTypeHasBeam(type); }
    private:
        static bool lowerTypeHasBeam(const std::string& value)
        {
            const std::string lowered = TextUtils::toLowerStr(value);
            return lowered.find("beam") != std::string::npos;
        }
    };

    struct Profile
    {
        bool isWeapon = false;
        ItemCategory category = ItemCategory::Unknown;
        std::string sizeLabel;
        bool hasDamage = false;
        std::map<std::string, double> damageByType;
        std::vector<FireMode> modes;
        double projectileSpeed = 0.0;
        double projectileLifetime = 0.0;
        double magazineCapacity = 0.0;
        std::string ammunitionName;
        std::map<std::string, double> detonationDamageByType;
        double explosionRadiusMin = 0.0;
        double explosionRadiusMax = 0.0;
        double penetrationDistance = 0.0;

        double damagePerProjectile() const
        {
            double total = 0.0;
            for (const auto& damage : damageByType) 
                total += damage.second;
            return total;
        }

        const FireMode* bestMode() const
        {
            const FireMode* best = nullptr;
            for (const auto& mode : modes)
            {
                if (!modeHasComparableDamage(mode))
                    continue;
                if (!best || theoreticalDps(mode) > theoreticalDps(*best)) 
                    best = &mode;
            }
            if (best) 
                return best;
            for (const auto& mode : modes)
                if (!best || mode.fireRateRpm > best->fireRateRpm)
                    best = &mode;
            return best;
        }

        double damagePerTrigger(const FireMode& mode) const
        {
            return damagePerProjectile() * mode.damageMultiplier * std::max(1, mode.pelletsPerTrigger) * std::max(1.0, mode.shotsPerTrigger);
        }

        double modeDps(const FireMode& mode) const
        {
            return damagePerTrigger(mode) * mode.fireRateRpm / 60.0;
        }

        double theoreticalDps(const FireMode& mode) const
        {
            return mode.beamDps > 0.0 ? mode.beamDps : modeDps(mode);
        }

        bool modeHasComparableDamage(const FireMode& mode) const
        {
            return mode.beamDps > 0.0 || (hasDamage && mode.fireRateRpm > 0.0);
        }
    };

    static Profile analyze(const WeaponJson& root, const CatalogData& catalog)
    {
        Profile profile;
        profile.category = ItemCategoryClassifier::classify(root);
        std::vector<const WeaponJson*> components;
        findTyped(root, "SCItemWeaponComponentParams", components);
        profile.isWeapon = !components.empty();
        if (!profile.isWeapon)
            return profile;
        if (!ItemCategoryClassifier::isWeapon(profile.category))
            profile.category = ItemCategoryClassifier::isPersonalEquipment(root) ? ItemCategory::PersonalWeapon : ItemCategory::ShipWeapon;
        profile.sizeLabel = findAttachSize(root);

        std::set<std::string> seenModes;
        for (const auto* component : components)
        {
            WeaponJson magazine = loadReferencedJson(text(*component, "ammoContainerRecord"), catalog);
            if (magazine.is_object())
            {
                std::vector<const WeaponJson*> ammoContainers;
                findTyped(magazine, "SAmmoContainerComponentParams", ammoContainers);
                for (const auto* ammo : ammoContainers)
                {
                    WeaponJson ammoRecord = loadReferencedJson(text(*ammo, "ammoParamsRecord"), catalog);
                    if (ammoRecord.is_object()) 
                        readAmmo(ammoRecord, profile);
                    profile.magazineCapacity = std::max(profile.magazineCapacity,
                        number(*ammo, "maxAmmoCount", number(*ammo, "initialAmmoCount")));
                    if (profile.ammunitionName.empty())
                    {
                        const std::string ammoReference = text(*ammo, "ammoParamsRecord");
                        if (ammoReference.rfind("file://", 0) == 0)
                            profile.ammunitionName = std::filesystem::path(ammoReference.substr(7)).stem().string();
                    }
                }
            }

            std::vector<const WeaponJson*> actions;
            findFireActions(*component, actions);
            for (const auto* action : actions)
            {
                FireMode mode;
                mode.name = text(*action, "name");
                mode.type = text(*action, "_Type_");
                mode.fireRateRpm = number(*action, "fireRate");
                mode.minEnergyDraw = number(*action, "minEnergyDraw");
                mode.maxEnergyDraw = number(*action, "maxEnergyDraw");
                mode.fullDamageRange = number(*action, "fullDamageRange");
                mode.zeroDamageRange = number(*action, "zeroDamageRange");
                mode.heatPerSecond = number(*action, "heatPerSecond");
                mode.wearPerSecond = number(*action, "wearPerSecond");
                mode.chargeUpTime = number(*action, "chargeUpTime");
                mode.chargeDownTime = number(*action, "chargeDownTime");
                mode.shotsPerTrigger = std::max(1.0, number(*action, "shotCount", 1.0));
                readBeamDamage(*action, mode);
                mode.beamDps = sumDamage(mode.beamDamageByType);
                const WeaponJson* launch = object(*action, "launchParams");
                if (launch)
                {
                    mode.pelletsPerTrigger = static_cast<int>(std::max(1.0, number(*launch, "pelletCount", 1.0)));
                    mode.damageMultiplier = number(*launch, "damageMultiplier", 1.0);
                    const WeaponJson* spread = object(*launch, "spreadParams");
                    if (spread)
                    {
                        mode.spreadMin = number(*spread, "min");
                        mode.spreadMax = number(*spread, "max");
                        mode.hasSpread = true;
                    }
                }
                if (!((mode.fireRateRpm > 0.0 && launch) || mode.beamDps > 0.0 || mode.maxEnergyDraw > 0.0)) 
                    continue;
                const std::string identity = lower(mode.name + mode.type + format(mode.fireRateRpm));
                if (seenModes.insert(identity).second)
                    profile.modes.push_back(std::move(mode));
            }

        }
        std::sort(profile.modes.begin(), profile.modes.end(), [](const FireMode& a, const FireMode& b) {
            if (a.name != b.name) 
                return a.name < b.name;
            return a.fireRateRpm > b.fireRateRpm;
        });
        return profile;
    }

    static std::string buildReport(const Profile& profile)
    {
        if (!profile.isWeapon) 
            return {};
        std::ostringstream out;
        out << (profile.category == ItemCategory::PersonalWeapon ? "\n=== ARME PERSONNELLE ===\n" : "\n=== ARME DE VAISSEAU ===\n");
        if (profile.category == ItemCategory::ShipWeapon && !profile.sizeLabel.empty())
            out << "  Taille : " << profile.sizeLabel << "\n";
        if (!profile.ammunitionName.empty())
            out << "  Munition : " << profile.ammunitionName << "\n";
        if (profile.hasDamage)
        {
            out << "  Degats par projectile : " << format(profile.damagePerProjectile()) << "\n";
            for (const auto& damage : profile.damageByType)
                if (damage.second > 0.0) 
                    out << "    " << damage.first << " : " << format(damage.second) << "\n";
        }
        if (!profile.detonationDamageByType.empty())
        {
            out << "  Degats d'explosion :\n";
            for (const auto& damage : profile.detonationDamageByType)
                if (damage.second > 0.0) 
                    out << "    " << damage.first << " : " << format(damage.second) << "\n";
        }
        if (profile.explosionRadiusMin > 0.0 || profile.explosionRadiusMax > 0.0)
            out << "  Rayon d'explosion : " << format(profile.explosionRadiusMin) << " a " << format(profile.explosionRadiusMax) << " m\n";
        if (profile.penetrationDistance > 0.0)
            out << "  Penetration de base : " << format(profile.penetrationDistance) << " m\n";
        if (profile.magazineCapacity > 0.0)
            out << "  Chargeur : " << format(profile.magazineCapacity) << " coups\n";
        if (profile.projectileSpeed > 0.0) 
            out << "  Vitesse projectile : " << format(profile.projectileSpeed) << " m/s\n";
        if (profile.projectileSpeed > 0.0 && profile.projectileLifetime > 0.0)
            out << "  Portee theorique : " << format(profile.projectileSpeed * profile.projectileLifetime) << " m\n";
        for (const auto& mode : profile.modes)
        {
            out << "  Mode " << (mode.name.empty() ? mode.type : mode.name) << " :\n";
            if (mode.fireRateRpm > 0.0)
                out << "    Cadence : " << format(mode.fireRateRpm) << " RPM\n";
            if (mode.beamDps > 0.0)
            {
                out << "    DPS faisceau : " << format(mode.beamDps) << "\n";
                for (const auto& damage : mode.beamDamageByType)
                    out << "      " << damage.first << " : " << format(damage.second) << " /s\n";
            }
            else if (profile.hasDamage && mode.fireRateRpm > 0.0)
            {
                out << "    Degats par declenchement : " << format(profile.damagePerTrigger(mode));
                if (mode.pelletsPerTrigger > 1) 
                    out << " (" << mode.pelletsPerTrigger << " projectiles)";
                out << "\n    DPS theorique : " << format(profile.modeDps(mode)) << "\n";
            }
            if (mode.minEnergyDraw > 0.0 || mode.maxEnergyDraw > 0.0)
                out << "    Consommation d'energie : " << format(mode.minEnergyDraw) << " a " << format(mode.maxEnergyDraw) << "\n";
            if (mode.fullDamageRange > 0.0) 
                out << "    Portee a plein degat : " << format(mode.fullDamageRange) << " m\n";
            if (mode.zeroDamageRange > 0.0) 
                out << "    Portee de degat nul : " << format(mode.zeroDamageRange) << " m\n";
            if (mode.heatPerSecond > 0.0)
                out << "    Chaleur : " << format(mode.heatPerSecond) << " /s\n";
            if (mode.wearPerSecond > 0.0)
                out << "    Usure : " << format(mode.wearPerSecond) << " /s\n";
            if (mode.chargeUpTime > 0.0 || mode.chargeDownTime > 0.0)
                out << "    Charge / decharge : " << format(mode.chargeUpTime) << " / " << format(mode.chargeDownTime) << " s\n";
            if (mode.hasSpread)
                out << "    Dispersion : " << format(mode.spreadMin) << " a " << format(mode.spreadMax) << "\n";
        }
        const bool hasBeamDamage = std::any_of(profile.modes.begin(), profile.modes.end(),
            [](const FireMode& mode) { return mode.beamDps > 0.0; });
        if (!profile.hasDamage && !hasBeamDamage)
            out << "  Aucun degat de projectile ou parametre de faisceau exploitable trouve dans les donnees liees.\n";
        return out.str();
    }

    static std::string buildComparison(const Profile& a, const Profile& b)
    {
        const bool shipWeapons = a.category == ItemCategory::ShipWeapon;
        std::string out = shipWeapons ? "\n=== COMPARAISON DES ARMES DE VAISSEAU ===\n" : "\n=== COMPARAISON DES ARMES PERSONNELLES ===\n";
        out += compareTextRow("Taille", !a.sizeLabel.empty(), a.sizeLabel, !b.sizeLabel.empty(), b.sizeLabel, "Caracteristique d'armement");
        const FireMode* modeA = a.bestMode();
        const FireMode* modeB = b.bestMode();
        out += compareTextRow("Modes disponibles", !a.modes.empty(), modesSummary(a), !b.modes.empty(), modesSummary(b));
        out += compareTextRow("Mode de tir retenu", modeA != nullptr, modeA ? (modeA->name.empty() ? modeA->type : modeA->name) : "N/D",
            modeB != nullptr, modeB ? (modeB->name.empty() ? modeB->type : modeB->name) : "N/D");
        out += compareTextRow("Type de munition", !a.ammunitionName.empty(), a.ammunitionName,
            !b.ammunitionName.empty(), b.ammunitionName, "Information descriptive");
        out += compareRow("Degats par projectile", a.hasDamage, a.damagePerProjectile(), b.hasDamage, b.damagePerProjectile(), "");
        out += compareRow("Degats par declenchement", modeA && a.hasDamage && modeA->fireRateRpm > 0.0, modeA ? a.damagePerTrigger(*modeA) : 0.0,
            modeB && b.hasDamage && modeB->fireRateRpm > 0.0, modeB ? b.damagePerTrigger(*modeB) : 0.0, "");
        out += compareRow("DPS theorique du meilleur mode", modeA && a.modeHasComparableDamage(*modeA), modeA ? a.theoreticalDps(*modeA) : 0.0,
            modeB && b.modeHasComparableDamage(*modeB), modeB ? b.theoreticalDps(*modeB) : 0.0, "");
        out += compareRow("Cadence du meilleur mode", modeA && modeA->fireRateRpm > 0.0, modeA ? modeA->fireRateRpm : 0.0,
            modeB && modeB->fireRateRpm > 0.0, modeB ? modeB->fireRateRpm : 0.0, "RPM");
        out += compareRow("Capacite du chargeur", a.magazineCapacity > 0.0, a.magazineCapacity,
            b.magazineCapacity > 0.0, b.magazineCapacity, "coups");
        out += compareRow("Rayon d'explosion max", a.explosionRadiusMax > 0.0, a.explosionRadiusMax,
            b.explosionRadiusMax > 0.0, b.explosionRadiusMax, "m");
        out += compareRow("Penetration de base", a.penetrationDistance > 0.0, a.penetrationDistance,
            b.penetrationDistance > 0.0, b.penetrationDistance, "m");
        out += compareRow("Vitesse du projectile", a.projectileSpeed > 0.0, a.projectileSpeed,
            b.projectileSpeed > 0.0, b.projectileSpeed, "m/s");
        const double rangeA = a.projectileSpeed * a.projectileLifetime;
        const double rangeB = b.projectileSpeed * b.projectileLifetime;
        out += compareRow("Portee theorique", rangeA > 0.0, rangeA, rangeB > 0.0, rangeB, "m");

        if (modeA || modeB)
        {
            out += compareRow("Portee a plein degat", modeA && modeA->fullDamageRange > 0.0, modeA ? modeA->fullDamageRange : 0.0,
                modeB && modeB->fullDamageRange > 0.0, modeB ? modeB->fullDamageRange : 0.0, "m");
            out += compareRow("Portee de degat nul", modeA && modeA->zeroDamageRange > 0.0, modeA ? modeA->zeroDamageRange : 0.0,
                modeB && modeB->zeroDamageRange > 0.0, modeB ? modeB->zeroDamageRange : 0.0, "m");
            out += compareRow("Consommation energie min", modeA && modeA->minEnergyDraw > 0.0, modeA ? modeA->minEnergyDraw : 0.0,
                modeB && modeB->minEnergyDraw > 0.0, modeB ? modeB->minEnergyDraw : 0.0, "");
            out += compareRow("Consommation energie max", modeA && modeA->maxEnergyDraw > 0.0, modeA ? modeA->maxEnergyDraw : 0.0,
                modeB && modeB->maxEnergyDraw > 0.0, modeB ? modeB->maxEnergyDraw : 0.0, "");
            out += compareRow("Chaleur faisceau", modeA && modeA->heatPerSecond > 0.0, modeA ? modeA->heatPerSecond : 0.0,
                modeB && modeB->heatPerSecond > 0.0, modeB ? modeB->heatPerSecond : 0.0, "/s", false);
            out += compareRow("Usure", modeA && modeA->wearPerSecond > 0.0, modeA ? modeA->wearPerSecond : 0.0,
                modeB && modeB->wearPerSecond > 0.0, modeB ? modeB->wearPerSecond : 0.0, "/s", false);
            out += compareRow("Temps de charge", modeA && modeA->chargeUpTime > 0.0, modeA ? modeA->chargeUpTime : 0.0,
                modeB && modeB->chargeUpTime > 0.0, modeB ? modeB->chargeUpTime : 0.0, "s", false);
            out += compareRow("Temps de decharge", modeA && modeA->chargeDownTime > 0.0, modeA ? modeA->chargeDownTime : 0.0,
                modeB && modeB->chargeDownTime > 0.0, modeB ? modeB->chargeDownTime : 0.0, "s", false);
            out += compareRow("Dispersion min", modeA && modeA->hasSpread, modeA ? modeA->spreadMin : 0.0,
                modeB && modeB->hasSpread, modeB ? modeB->spreadMin : 0.0, "", false);
            out += compareRow("Dispersion max", modeA && modeA->hasSpread, modeA ? modeA->spreadMax : 0.0,
                modeB && modeB->hasSpread, modeB ? modeB->spreadMax : 0.0, "", false);
        }
        std::set<std::string> damageTypes;
        for (const auto& item : a.damageByType) 
            damageTypes.insert(item.first);
        for (const auto& item : b.damageByType) 
            damageTypes.insert(item.first);
        if (modeA)
            for (const auto& item : modeA->beamDamageByType) 
            damageTypes.insert(item.first);
        if (modeB)
            for (const auto& item : modeB->beamDamageByType) 
            damageTypes.insert(item.first);
        for (const auto& type : damageTypes)
        {
            auto aShot = a.damageByType.find(type), bShot = b.damageByType.find(type);
            bool hasA = aShot != a.damageByType.end(), hasB = bShot != b.damageByType.end();
            double valueA = hasA ? aShot->second : 0.0, valueB = hasB ? bShot->second : 0.0;
            if (modeA) { 
                auto i = modeA->beamDamageByType.find(type);
                if (i != modeA->beamDamageByType.end()) { 
                    valueA = i->second;
                    hasA = true;
                }
            }
            if (modeB) { 
                auto i = modeB->beamDamageByType.find(type);
                if (i != modeB->beamDamageByType.end()) {
                    valueB = i->second;
                    hasB = true;
                } 
            }
            const bool beamA = modeA && modeA->beamDamageByType.find(type) != modeA->beamDamageByType.end();
            const bool beamB = modeB && modeB->beamDamageByType.find(type) != modeB->beamDamageByType.end();
            if (beamA == beamB)
                out += compareRow("Degats " + type + (beamA ? " par seconde" : " par projectile"), hasA, valueA, hasB, valueB, "");
            else
                out += compareTextRow("Degats " + type, hasA, format(valueA) + (beamA ? " /s" : " / projectile"),
                    hasB, format(valueB) + (beamB ? " /s" : " / projectile"), "Unites differentes : pas de difference numerique calculee");
        }
        std::set<std::string> blastTypes;
        for (const auto& item : a.detonationDamageByType)
            blastTypes.insert(item.first);
        for (const auto& item : b.detonationDamageByType)
            blastTypes.insert(item.first);
        for (const auto& type : blastTypes)
        {
            const auto va = a.detonationDamageByType.find(type), vb = b.detonationDamageByType.find(type);
            out += compareRow("Degats d'explosion " + type, va != a.detonationDamageByType.end(), va == a.detonationDamageByType.end() ? 0.0 : va->second,
                vb != b.detonationDamageByType.end(), vb == b.detonationDamageByType.end() ? 0.0 : vb->second, "");
        }
        return out;
    }

private:
    static std::string lower(std::string value) { 
        return TextUtils::toLowerStr(std::move(value)); 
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

    static std::string compareRow(const std::string& label, bool hasA, double a, bool hasB, double b,
        const std::string& unit, bool higherIsBetter = true)
    {
        if (!hasA && !hasB)
            return {};
        const std::string suffix = unit.empty() ? "" : " " + unit;
        std::ostringstream out;
        std::string difference = "—";
        if (hasA && hasB)
        {
            const double diff = b - a;
            if (std::abs(diff) < 0.005)
                difference = "Egalite";
            else 
                difference = (diff > 0.0 ? "+" : "") + format(diff) + suffix + (higherIsBetter ? (diff > 0.0 ? " | #2 meilleur" : " | #1 meilleur") : (diff < 0.0 ? " | #2 meilleur" : " | #1 meilleur"));
        }
        out << "  @VSROW|" << safeField(label) << "|" << safeField(hasA ? format(a) + suffix : "N/D")
            << "|" << safeField(hasB ? format(b) + suffix : "N/D") << "|" << safeField(difference) << "\n";
        return out.str();
    }

    static std::string compareTextRow(const std::string& label, bool hasA, const std::string& a, bool hasB, const std::string& b, const std::string& difference = "Modes de tir")
    {
        if (!hasA && !hasB)
            return {};
        return "  @VSROW|" + safeField(label) + "|" + safeField(hasA ? a : "N/D") + "|" +
            safeField(hasB ? b : "N/D") + "|" + safeField(difference) + "\n";
    }

    static std::string modesSummary(const Profile& profile)
    {
        std::string result;
        for (const auto& mode : profile.modes)
        {
            if (!result.empty())
                result += " ; ";
            result += mode.name.empty() ? mode.type : mode.name;
            result += ": ";
            if (mode.beamDps > 0.0)
                result += format(mode.beamDps) + " DPS";
            else if (profile.hasDamage)
                result += format(profile.damagePerTrigger(mode)) + " / tir";
            if (mode.fireRateRpm > 0.0)
                result += (mode.beamDps > 0.0 || profile.hasDamage ? ", " : "") + format(mode.fireRateRpm) + " RPM";
        }
        return result;
    }

    static std::string safeField(std::string value)
    {
        std::replace(value.begin(), value.end(), '|', '/');
        return value;
    }

    static std::string text(const WeaponJson& node, const std::string& key)
    {
        auto it = node.find(key);
        return it != node.end() && it->is_string() ? it->get<std::string>() : std::string{};
    }

    static double number(const WeaponJson& node, const std::string& key, double fallback = 0.0)
    {
        auto it = node.find(key);
        return it != node.end() && it->is_number() ? it->get<double>() : fallback;
    }

    static const WeaponJson* object(const WeaponJson& node, const std::string& key)
    {
        auto it = node.find(key);
        return it != node.end() && it->is_object() ? &*it : nullptr;
    }

    static const WeaponJson* findObjectContainingKey(const WeaponJson& node, const std::string& key)
    {
        if (node.is_object())
        {
            auto it = node.find(key);
            if (it != node.end() && it->is_object())
                return &*it;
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

    static std::string findAttachSize(const WeaponJson& node)
    {
        if (node.is_object())
        {
            auto attach = node.find("AttachDef");
            if (attach != node.end() && attach->is_object())
            {
                auto size = attach->find("Size");
                if (size != attach->end())
                {
                    if (size->is_number_integer()) 
                        return "S" + std::to_string(size->get<int>());
                    if (size->is_string())
                    {
                        std::string value = TextUtils::trimStr(size->get<std::string>());
                        if (!value.empty() && (value.front() == 'S' || value.front() == 's'))
                            return value;
                        return value;
                    }
                }
            }
            for (auto it = node.begin(); it != node.end(); ++it)
                if (const std::string value = findAttachSize(it.value()); !value.empty())
                    return value;
        }
        else if (node.is_array())
            for (const auto& value : node)
                if (const std::string size = findAttachSize(value); !size.empty())
                    return size;
        return {};
    }

    static std::filesystem::path resolveFileReference(const std::string& reference, const CatalogData& catalog)
    {
        std::string value = TextUtils::trimStr(reference);
        if (value.empty())
            return {};

        constexpr const char* filePrefix = "file://";
        if (lower(value).rfind(filePrefix, 0) == 0)
        {
            value.erase(0, std::char_traits<char>::length(filePrefix));
            std::replace(value.begin(), value.end(), '\\', '/');
            const std::string name = lower(std::filesystem::path(value).stem().string());
            const auto byName = catalog.byInternalName.find(name);
            if (byName != catalog.byInternalName.end())
                return byName->second;
        }

        const std::string uuid = TextUtils::normalizeUuid(value);
        if (!uuid.empty())
        {
            const auto byId = catalog.byUuid.find(uuid);
            if (byId != catalog.byUuid.end())
                return byId->second;
        }

        const std::string name = lower(std::filesystem::path(value).stem().string());
        const auto byName = catalog.byInternalName.find(name);
        return byName == catalog.byInternalName.end() ? std::filesystem::path{} : byName->second;
    }

    static WeaponJson readJson(const std::filesystem::path& path)
    {
        if (path.empty())
            return {};
        std::ifstream input(path, std::ios::binary);
        if (!input.is_open())
            return {};
        WeaponJson value = WeaponJson::parse(input, nullptr, false);
        return value.is_discarded() ? WeaponJson{} : value;
    }

    static const WeaponJson* recordValue(const WeaponJson& root)
    {
        auto it = root.find("_RecordValue_");
        return it != root.end() && it->is_object() ? &*it : &root;
    }

    static void findTyped(const WeaponJson& node, const std::string& type, std::vector<const WeaponJson*>& found)
    {
        if (node.is_object())
        {
            auto typeIt = node.find("_Type_");
            if (typeIt != node.end() && typeIt->is_string() && lower(typeIt->get<std::string>()) == lower(type))
                found.push_back(&node);
            for (auto it = node.begin(); it != node.end(); ++it)
                findTyped(it.value(), type, found);
        }
        else if (node.is_array())
            for (const auto& item : node)
                findTyped(item, type, found);
    }

    static void findTypesContaining(const WeaponJson& node, const std::string& token,
        std::vector<const WeaponJson*>& found)
    {
        if (node.is_object())
        {
            if (lower(text(node, "_Type_")).find(token) != std::string::npos)
                found.push_back(&node);
            for (auto it = node.begin(); it != node.end(); ++it)
                findTypesContaining(it.value(), token, found);
        }
        else if (node.is_array())
            for (const auto& item : node)
                findTypesContaining(item, token, found);
    }

    static void findFireActions(const WeaponJson& node, std::vector<const WeaponJson*>& found)
    {
        if (node.is_object())
        {
            auto typeIt = node.find("_Type_");
            if (typeIt != node.end() && typeIt->is_string())
            {
                const std::string type = lower(typeIt->get<std::string>());
                if (type.rfind("sweaponactionfire", 0) == 0)
                    found.push_back(&node);
            }
            for (auto it = node.begin(); it != node.end(); ++it)
                findFireActions(it.value(), found);
        }
        else if (node.is_array())
            for (const auto& item : node)
                findFireActions(item, found);
    }

    static WeaponJson loadReferencedJson(const std::string& reference, const CatalogData& catalog)
    {
        const std::filesystem::path path = resolveFileReference(reference, catalog);
        return path.empty() ? WeaponJson{} : readJson(path);
    }

    static double sumDamage(const std::map<std::string, double>& values)
    {
        double sum = 0.0;
        for (const auto& value : values) 
            sum += value.second;
        return sum;
    }

    static void readBeamDamage(const WeaponJson& action, FireMode& mode)
    {
        const WeaponJson* block = object(action, "damagePerSecond");
        if (!block) 
            return;
        const WeaponJson* info = object(*block, "DamageInfo");
        if (!info)
            info = block;
        static const std::vector<std::pair<std::string, std::string>> types = {
            { "DamagePhysical", "Physique" }, { "DamageEnergy", "Energie" },
            { "DamageDistortion", "Distorsion" }, { "DamageThermal", "Thermique" },
            { "DamageBiochemical", "Biochimique" }, { "DamageStun", "Etourdissement" }
        };
        for (const auto& type : types)
        {
            const double amount = number(*info, type.first);
            if (amount > 0.0)
                mode.beamDamageByType[type.second] = amount;
        }
    }

    static void readAmmo(const WeaponJson& root, Profile& profile)
    {
        const WeaponJson* value = recordValue(root);
        profile.projectileSpeed = number(*value, "speed", profile.projectileSpeed);
        profile.projectileLifetime = number(*value, "lifetime", profile.projectileLifetime);
        const WeaponJson* projectile = object(*value, "projectileParams");
        if (!projectile)
            projectile = findObjectContainingKey(*value, "projectileParams");
        std::vector<const WeaponJson*> projectileBlocks;
        if (projectile)
            projectileBlocks.push_back(projectile);
        else
            findTypesContaining(*value, "bulletprojectileparams", projectileBlocks);

        for (const WeaponJson* projectileBlock : projectileBlocks)
        {
            const WeaponJson* damage = object(*projectileBlock, "damage");
            if (!damage)
                damage = findObjectContainingKey(*projectileBlock, "damage");
            if (damage)
                readDamageValues(*damage, profile.damageByType);

            const WeaponJson* detonation = object(*projectileBlock, "detonationParams");
            if (!detonation)
                detonation = findObjectContainingKey(*projectileBlock, "detonationParams");
            if (detonation)
            {
                const WeaponJson* blastDamage = object(*detonation, "damage");
                if (!blastDamage) 
                    blastDamage = findObjectContainingKey(*detonation, "damage");
                if (blastDamage)
                    readDamageValues(*blastDamage, profile.detonationDamageByType);
                else 
                    readDamageValues(*detonation, profile.detonationDamageByType);
                const WeaponJson* radius = object(*detonation, "explosionParams");
                if (!radius)
                    radius = findObjectContainingKey(*detonation, "explosionParams");
                if (radius)
                {
                    profile.explosionRadiusMin = std::max(profile.explosionRadiusMin, number(*radius, "minRadius"));
                    profile.explosionRadiusMax = std::max(profile.explosionRadiusMax, number(*radius, "maxRadius"));
                }
            }
            const WeaponJson* penetration = object(*projectileBlock, "penetrationParams");
            if (!penetration) 
                penetration = findObjectContainingKey(*projectileBlock, "penetrationParams");
            if (penetration)
                profile.penetrationDistance = std::max(profile.penetrationDistance, number(*penetration, "basePenetrationDistance"));
        }
        profile.hasDamage = !profile.damageByType.empty();
    }

    static void readDamageValues(const WeaponJson& damage, std::map<std::string, double>& values)
    {
        static const std::vector<std::pair<std::string, std::string>> types = {
            { "DamagePhysical", "Physique" }, { "DamageEnergy", "Energie" },
            { "DamageDistortion", "Distorsion" }, { "DamageThermal", "Thermique" },
            { "DamageBiochemical", "Biochimique" }, { "DamageStun", "Etourdissement" }
        };
        for (const auto& type : types)
        {
            bool found = false;
            const double amount = findNumberRecursive(damage, type.first, found);
            if (found && amount > 0.0) 
                values[type.second] = amount;
        }
    }

    static double findNumberRecursive(const WeaponJson& node, const std::string& key, bool& found)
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
                const double result = findNumberRecursive(it.value(), key, nested);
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
                const double result = findNumberRecursive(item, key, nested);
                if (nested) {
                    found = true;
                    return result;
                }
            }
        return 0.0;
    }
};

#endif
