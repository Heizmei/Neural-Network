#ifndef EXTRACTINFOSFROMJSON
#define EXTRACTINFOSFROMJSON

#include <set>
#include <string>
#include <vector>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <cmath>
#include "JsonExtractionCore.h"
#include "ShopFormatter.h"
#include "ArmorAnalyzer.h"

class ExtractInfos
{
public:
    static std::string extractStatsByIntent(const std::filesystem::path& jsonPath, const std::vector<double>& scores_mlp2, const std::unordered_map<std::string, std::string>&, const CatalogData& catalog, bool isShopFocused = false)
    {
        std::ifstream f(jsonPath, std::ios::binary);
        if (!f.is_open())
            return "";
        json root = json::parse(f, nullptr, false);
        if (root.is_discarded())
            return "";

        std::string shopSection = ShopFormatter::formatShopSection(jsonPath, catalog);
        std::string armorReport = ArmorAnalyzer::buildArmorSetReport(jsonPath, catalog);
        if (!armorReport.empty())
            return isShopFocused ? (shopSection + armorReport) : (armorReport + shopSection);

        IntentFlags intent = JsonExtractionCore::resolveIntentFlags(scores_mlp2);
        ExtractionContext ctx;
        ctx.visitedFiles.insert(jsonPath.generic_string());
        JsonExtractionCore::exploreJsonNode(root, "", "", 0, false, false, jsonPath, intent, catalog, ctx);

        std::string report = formatFullReport(ctx, intent);
        return isShopFocused ? (shopSection + report) : (report + shopSection);
    }

    static std::string compareEntities(const std::filesystem::path& jsonPathA, const std::string& nameA, const std::filesystem::path& jsonPathB, const std::string& nameB, const std::vector<double>& scores_mlp2, const std::unordered_map<std::string, std::string>&, const CatalogData& catalog, bool isShopFocused = false)
    {
        IntentFlags intent = JsonExtractionCore::resolveIntentFlags(scores_mlp2);
        ComparableProfile profA = buildComparableProfile(jsonPathA, nameA, intent, catalog);
        ComparableProfile profB = buildComparableProfile(jsonPathB, nameB, intent, catalog);

        std::string result = "=== COMPARAISON : " + profA.displayName + "  VS  " + profB.displayName + " ===\n";
        std::string shopComp = buildShopComparisonBlock(jsonPathA, jsonPathB, catalog);
        if (isShopFocused)
            result += shopComp;

        if (profA.isArmor && profB.isArmor)
        {
            result += formatArmorComparison(profA, profB);
            return isShopFocused ? result : (result + shopComp);
        }

        if (intent.wantCombat)
            result += formatCombatComparison(profA.ctx, profB.ctx);
        result += formatToolsComparison(profA.ctx, profB.ctx);
        if (intent.wantSurvival)
            result += formatSurvivalComparison(profA.ctx, profB.ctx);
        result += formatMobilityUtilityComparison(profA.ctx, profB.ctx, intent);

        if (!isShopFocused)
            result += shopComp;
        return result;
    }

private:
    static ComparableProfile buildComparableProfile(const std::filesystem::path& jsonPath, const std::string& displayName, const IntentFlags& intent, const CatalogData& catalog)
    {
        ComparableProfile prof;
        prof.displayName = displayName;
        prof.armorParts = ArmorAnalyzer::collectArmorParts(jsonPath, catalog);
        prof.isArmor = !prof.armorParts.empty();

        std::ifstream f(jsonPath, std::ios::binary);
        if (!f.is_open())
            return prof;
        json root = json::parse(f, nullptr, false);
        if (!root.is_discarded())
        {
            prof.ctx.visitedFiles.insert(jsonPath.generic_string());
            JsonExtractionCore::exploreJsonNode(root, "", "", 0, false, false, jsonPath, intent, catalog, prof.ctx);
        }
        return prof;
    }

    static std::string buildShopComparisonBlock(const std::filesystem::path& jsonPathA, const std::filesystem::path& jsonPathB, const CatalogData& catalog)
    {
        auto listA = ShopFormatter::getSortedShopListings(jsonPathA, catalog);
        auto listB = ShopFormatter::getSortedShopListings(jsonPathB, catalog);
        double minBuyA = 0.0, minRentA = 0.0, minBuyB = 0.0, minRentB = 0.0;
        for (const auto& sl : listA) { if (sl.buyPrice > 0.0 && (minBuyA == 0.0 || sl.buyPrice < minBuyA)) minBuyA = sl.buyPrice; if (sl.rentPrice > 0.0 && (minRentA == 0.0 || sl.rentPrice < minRentA)) minRentA = sl.rentPrice; }
        for (const auto& sl : listB) { if (sl.buyPrice > 0.0 && (minBuyB == 0.0 || sl.buyPrice < minBuyB)) minBuyB = sl.buyPrice; if (sl.rentPrice > 0.0 && (minRentB == 0.0 || sl.rentPrice < minRentB)) minRentB = sl.rentPrice; }

        return ShopFormatter::formatShopComparison(jsonPathA, jsonPathB, catalog,
            formatComparisonRow("[Boutiques] Prix min achat", minBuyA, minBuyB, "aUEC", false),
            formatComparisonRow("[Boutiques] Prix min location", minRentA, minRentB, "aUEC", false));
    }

    static std::string formatComparisonRow(const std::string& label, double valA, double valB, const std::string& unit, bool higherIsBetter = true)
    {
        if (std::abs(valA) < 0.0001 && std::abs(valB) < 0.0001)
            return "";
        std::string u = unit.empty() ? "" : (" " + unit);
        double diff = valB - valA;
        std::string diffText = "Egalite";
        if (std::abs(diff) >= 0.005)
        {
            std::string sign = diff > 0.0 ? "+" : "";
            diffText = sign + JsonExtractionCore::formatNumber(diff) + u;
            if (std::abs(valA) > 0.0001)
                diffText += " | " + sign + JsonExtractionCore::formatNumber((diff / valA) * 100.0) + "%";
            diffText += (higherIsBetter ? (diff > 0.0) : (diff < 0.0)) ? " -> #2" : " -> #1";
        }
        return "  " + label + " : " + JsonExtractionCore::formatNumber(valA) + u + "  vs  " + JsonExtractionCore::formatNumber(valB) + u + "  (" + diffText + ")\n";
    }

    static std::string formatFullReport(const ExtractionContext& ctx, const IntentFlags& intent)
    {
        std::string r;
        if (intent.wantCombat && (ctx.pelletDamage > 0.0 || ctx.fireRate > 0.0 || ctx.projectileSpeed > 0.0))
        {
            double shot = ctx.pelletDamage * static_cast<double>(ctx.pelletCount);
            if (ctx.pelletDamage > 0.0)
            {
                r += "  [Arme] Degats par tir : " + JsonExtractionCore::formatNumber(shot) + (ctx.pelletCount > 1 ? (" (x" + std::to_string(ctx.pelletCount) + ")") : "") + "\n";
                if (ctx.fireRate > 0.0)
                    r += "  [Arme] DPS theorique : " + JsonExtractionCore::formatNumber(shot * (ctx.fireRate / 60.0)) + "\n";
            }
            if (ctx.fireRate > 0.0) r += "  [Arme] Cadence de tir : " + JsonExtractionCore::formatNumber(ctx.fireRate) + " RPM\n";
            if (ctx.magazineCapacity > 0.0) r += "  [Arme] Chargeur : " + JsonExtractionCore::formatNumber(ctx.magazineCapacity) + " munitions\n";
            if (ctx.projectileSpeed > 0.0) r += "  [Arme] Velocite : " + JsonExtractionCore::formatNumber(ctx.projectileSpeed) + " m/s\n";
            if (ctx.projectileSpeed > 0.0 && ctx.projectileLifetime > 0.0) r += "  [Arme] Portee maximale : " + JsonExtractionCore::formatNumber(ctx.projectileSpeed * ctx.projectileLifetime) + " m\n";
            if (ctx.spreadMin > 0.0 || ctx.spreadMax > 0.0) r += "  [Arme] Dispersion : " + JsonExtractionCore::formatNumber(ctx.spreadMin) + " a " + JsonExtractionCore::formatNumber(ctx.spreadMax) + " deg\n";
        }
        if (ctx.tractorMaxMass > 0.0) r += "  [Tracteur] Poids max : " + JsonExtractionCore::formatNumber(ctx.tractorMaxMass) + " kg\n";
        if (ctx.tractorForce > 0.0) r += "  [Tracteur] Force max : " + JsonExtractionCore::formatNumber(ctx.tractorForce) + " N\n";
        if (ctx.tractorMaxDist > 0.0) r += "  [Tracteur] Portee : " + JsonExtractionCore::formatNumber(ctx.tractorMinDist) + " a " + JsonExtractionCore::formatNumber(ctx.tractorMaxDist) + " m\n";
        if (ctx.miningMaxPower > 0.0) r += "  [Minage] Puissance laser : " + JsonExtractionCore::formatNumber(ctx.miningMinPower) + " a " + JsonExtractionCore::formatNumber(ctx.miningMaxPower) + "\n";
        if (ctx.miningMaxRange > 0.0) r += "  [Minage] Portee : opt. " + JsonExtractionCore::formatNumber(ctx.miningOptRange) + " m / max " + JsonExtractionCore::formatNumber(ctx.miningMaxRange) + " m\n";
        for (const auto& mod : ctx.toolModifierLines) r += mod + "\n";

        if (intent.wantSurvival)
        {
            if (!ctx.hullParts.empty())
            {
                std::vector<PartHp> sorted = ctx.hullParts;
                std::sort(sorted.begin(), sorted.end(), [](const PartHp& a, const PartHp& b) { return a.hp > b.hp; });
                r += "  [Coque] PV Totaux : " + JsonExtractionCore::formatNumber(ctx.totalHullHp) + " HP\n";
                for (size_t i = 0; i < std::min<size_t>(10, sorted.size()); ++i)
                    r += "    - " + sorted[i].name + " : " + JsonExtractionCore::formatNumber(sorted[i].hp) + " HP\n";
            }
            if (ctx.maxShieldHp > 0.0) r += "  [Survie] Boucliers : " + JsonExtractionCore::formatNumber(ctx.maxShieldHp) + " HP (Regen : " + JsonExtractionCore::formatNumber(ctx.maxShieldRegen) + " HP/s)\n";
            if (ctx.hullParts.empty() && ctx.itemHealth > 0.0) r += "  [Survie] PV : " + JsonExtractionCore::formatNumber(ctx.itemHealth) + " HP\n";
        }
        if (intent.wantMobility)
        {
            if (ctx.scmSpeed > 0.0 || ctx.maxBoostSpeed > 15.0) r += "  [Mobilite] Vitesse : SCM " + JsonExtractionCore::formatNumber(ctx.scmSpeed) + " m/s / Max " + JsonExtractionCore::formatNumber(ctx.maxBoostSpeed) + " m/s\n";
            if (ctx.quantumSpeed > 0.0) r += "  [Mobilite] Vitesse Quantum : " + JsonExtractionCore::formatNumber(ctx.quantumSpeed) + " m/s\n";
        }
        if (intent.wantUtility && ctx.cargoScu > 0.0) r += "  [Utilitaire] Cargo : " + JsonExtractionCore::formatNumber(ctx.cargoScu) + " SCU\n";
        if (intent.isGlobal)
        {
            std::string specs;
            if (ctx.itemSize > 0) specs += "Taille S" + std::to_string(ctx.itemSize);
            if (ctx.itemGrade > 0) specs += (specs.empty() ? "" : " | ") + std::string("Grade ") + std::to_string(ctx.itemGrade);
            if (ctx.crewSize > 0) specs += (specs.empty() ? "" : " | ") + std::string("Equipage ") + std::to_string(ctx.crewSize);
            if (ctx.entityMass > 0.0) specs += (specs.empty() ? "" : " | ") + std::string("Masse ") + JsonExtractionCore::formatNumber(ctx.entityMass) + " kg";
            if (!specs.empty()) r += "  [Specs] " + specs + "\n";
        }
        return r;
    }

    static std::string formatCombatComparison(const ExtractionContext& a, const ExtractionContext& b)
    {
        double shotA = a.pelletDamage * a.pelletCount, shotB = b.pelletDamage * b.pelletCount;
        return formatComparisonRow("[Arme] DPS theorique", (shotA > 0 && a.fireRate > 0) ? shotA * a.fireRate / 60.0 : 0.0, (shotB > 0 && b.fireRate > 0) ? shotB * b.fireRate / 60.0 : 0.0, "", true)
            + formatComparisonRow("[Arme] Degats par tir", shotA, shotB, "", true)
            + formatComparisonRow("[Arme] Cadence de tir", a.fireRate, b.fireRate, "RPM", true)
            + formatComparisonRow("[Arme] Chargeur", a.magazineCapacity, b.magazineCapacity, "", true)
            + formatComparisonRow("[Arme] Velocite", a.projectileSpeed, b.projectileSpeed, "m/s", true)
            + formatComparisonRow("[Arme] Portee max", a.projectileSpeed * a.projectileLifetime, b.projectileSpeed * b.projectileLifetime, "m", true);
    }

    static std::string formatToolsComparison(const ExtractionContext& a, const ExtractionContext& b)
    {
        return formatComparisonRow("[Tracteur] Poids max", a.tractorMaxMass, b.tractorMaxMass, "kg", true)
            + formatComparisonRow("[Tracteur] Force max", a.tractorForce, b.tractorForce, "N", true)
            + formatComparisonRow("[Tracteur] Portee max", a.tractorMaxDist, b.tractorMaxDist, "m", true)
            + formatComparisonRow("[Minage] Puissance max", a.miningMaxPower, b.miningMaxPower, "", true)
            + formatComparisonRow("[Minage] Portee max", a.miningMaxRange, b.miningMaxRange, "m", true);
    }

    static std::string formatSurvivalComparison(const ExtractionContext& a, const ExtractionContext& b)
    {
        std::string r = formatComparisonRow("[Coque] PV Totaux", a.totalHullHp, b.totalHullHp, "HP", true)
            + formatComparisonRow("[Survie] Boucliers", a.maxShieldHp, b.maxShieldHp, "HP", true)
            + formatComparisonRow("[Survie] Regen boucliers", a.maxShieldRegen, b.maxShieldRegen, "HP/s", true);
        if (a.hullParts.empty() && b.hullParts.empty())
            r += formatComparisonRow("[Survie] PV Objet", a.itemHealth, b.itemHealth, "HP", true);
        return r;
    }

    static std::string formatMobilityUtilityComparison(const ExtractionContext& a, const ExtractionContext& b, const IntentFlags& intent)
    {
        std::string r;
        if (intent.wantMobility)
        {
            if (a.scmSpeed > 0.0 || a.maxBoostSpeed > 15.0 || b.scmSpeed > 0.0 || b.maxBoostSpeed > 15.0)
                r += formatComparisonRow("[Mobilite] Vitesse SCM", a.scmSpeed, b.scmSpeed, "m/s", true) + formatComparisonRow("[Mobilite] Vitesse Max", a.maxBoostSpeed, b.maxBoostSpeed, "m/s", true);
            r += formatComparisonRow("[Mobilite] Vitesse Quantum", a.quantumSpeed, b.quantumSpeed, "m/s", true) + formatComparisonRow("[Info] Masse", a.entityMass, b.entityMass, "kg", false);
        }
        if (intent.wantUtility)
            r += formatComparisonRow("[Utilitaire] Cargo", a.cargoScu, b.cargoScu, "SCU", true);
        return r;
    }

    static std::string formatArmorComparison(const ComparableProfile& profA, const ComparableProfile& profB)
    {
        std::map<std::string, double> redA, redB;
        double minTA, maxTA, scuA, hpA, minTB, maxTB, scuB, hpB;
        bool hasTA, hasTB;
        ArmorAnalyzer::summarizeArmor(profA.armorParts, redA, minTA, maxTA, hasTA, scuA, hpA);
        ArmorAnalyzer::summarizeArmor(profB.armorParts, redB, minTB, maxTB, hasTB, scuB, hpB);

        std::string out = formatComparisonRow("[Armure] Pieces", static_cast<double>(profA.armorParts.size()), static_cast<double>(profB.armorParts.size()), "/4", true)
            + formatComparisonRow("[Armure] PV cumules", hpA, hpB, "HP", true);
        std::set<std::string> types;
        for (const auto& kv : redA) types.insert(kv.first);
        for (const auto& kv : redB) types.insert(kv.first);
        for (const auto& dt : types) out += formatComparisonRow("[Armure] Resistance " + dt, redA[dt], redB[dt], "%", true);
        if (hasTA || hasTB) out += formatComparisonRow("[Armure] Temp Min", minTA, minTB, "C", false) + formatComparisonRow("[Armure] Temp Max", maxTA, maxTB, "C", true);
        return out + formatComparisonRow("[Armure] Stockage total", scuA / 1000.0, scuB / 1000.0, "mSCU", true);
    }
};

#endif