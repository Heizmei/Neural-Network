#ifndef EXTRACTINFOSFROMJSON
#define EXTRACTINFOSFROMJSON

#include <set>
#include <map>
#include <cctype>
#include <string>
#include <vector>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <cmath>
#include "JsonExtractionCore.h"
#include "ArmorAnalyzer.h"
#include "ComponentStatsAnalyzer.h"
#include "ExplosiveAnalyzer.h"
#include "MeleeAnalyzer.h"
#include "MedicalAnalyzer.h"
#include "MiningAnalyzer.h"
#include "SpecialItemAnalyzer.h"
#include "TractorBeamAnalyzer.h"
#include "ItemCategory.h"
#include "WeaponAnalyzer.h"

class ExtractInfos
{
public:
    static std::string extractStatsByIntent(const std::filesystem::path& jsonPath, const std::vector<double>& scores_mlp2, const std::unordered_map<std::string, std::string>& localization, const CatalogData& catalog)
    {
        std::ifstream f(jsonPath, std::ios::binary);
        if (!f.is_open())
            return "";
        json root = json::parse(f, nullptr, false);
        if (root.is_discarded())
            return "";

        std::string armorReport = ArmorAnalyzer::buildArmorSetReport(jsonPath, catalog);
        if (!armorReport.empty())
            return armorReport;

        bool suppressStandaloneHealth = false;
        const ItemCategory category = ItemCategoryClassifier::classify(root);
        switch (category)
        {
        case ItemCategory::MiningTool:
        {
            std::string report = MiningAnalyzer::buildReport(root, suppressStandaloneHealth);
            if (!report.empty()) return report;
            break;
        }
        case ItemCategory::MedicalEquipment:
        {
            std::string report = MedicalAnalyzer::buildReport(root);
            const std::string effects = SpecialItemAnalyzer::buildReport(root, jsonPath, catalog, localization, suppressStandaloneHealth);
            report += effects;
            return report;
        }
        case ItemCategory::TractorTool:
            return TractorBeamAnalyzer::buildReport(root);
        case ItemCategory::SupportTool:
        case ItemCategory::Consumable:
        case ItemCategory::WeaponAttachment:
        {
            std::string report = SpecialItemAnalyzer::buildReport(root, jsonPath, catalog, localization, suppressStandaloneHealth);
            if (!report.empty()) return report;
            break;
        }
        case ItemCategory::PersonalWeapon:
        case ItemCategory::ShipWeapon:
        {
            const WeaponAnalyzer::Profile weapon = WeaponAnalyzer::analyze(root, catalog);
            std::string report = WeaponAnalyzer::buildReport(weapon);
            report += SpecialItemAnalyzer::buildReport(root, jsonPath, catalog, localization, suppressStandaloneHealth);
            return report;
        }
        case ItemCategory::Explosive:
        {
            std::string report = ExplosiveAnalyzer::buildReport(root);
            if (!report.empty()) return report;
            break;
        }
        case ItemCategory::MeleeWeapon:
        {
            std::string report = MeleeAnalyzer::buildReport(root, catalog);
            if (!report.empty()) return report;
            break;
        }
        default:
            break;
        }

        std::string componentReport = ComponentStatsAnalyzer::buildReport(root);
        if (!componentReport.empty())
            return componentReport;

        IntentFlags intent = JsonExtractionCore::resolveIntentFlags(scores_mlp2);
        ExtractionContext ctx;
        ctx.visitedFiles.insert(jsonPath.generic_string());
        JsonExtractionCore::exploreJsonNode(root, "", "", 0, false, false, jsonPath, intent, catalog, ctx);
        if (suppressStandaloneHealth)
            ctx.itemHealth = 0.0;
        ctx.componentSlots = ShipComponentAnalyzer::collect(root, jsonPath, catalog, localization);

        std::string report = formatFullReport(ctx, intent);
        return report;
    }

    static std::string compareEntities(const std::filesystem::path& jsonPathA, const std::string& nameA, const std::filesystem::path& jsonPathB, const std::string& nameB, const std::vector<double>& scores_mlp2, const std::unordered_map<std::string, std::string>& localization, const CatalogData& catalog)
    {
        IntentFlags intent = JsonExtractionCore::resolveIntentFlags(scores_mlp2);
        ComparableProfile profA = buildComparableProfile(jsonPathA, nameA, intent, catalog, localization);
        ComparableProfile profB = buildComparableProfile(jsonPathB, nameB, intent, catalog, localization);

        std::string result = "=== COMPARAISON : " + profA.displayName + "  VS  " + profB.displayName + " ===\n";

        if (profA.isWeapon && profB.isWeapon)
        {
            if (profA.weapon.category != profB.weapon.category)
            {
                result += "\n=== CATEGORIES DIFFERENTES : COMPARAISON DIRECTE IMPOSSIBLE ===\n";
                result += "\n=== FICHE 1 : " + profA.displayName + " ===\n" + WeaponAnalyzer::buildReport(profA.weapon);
                result += "\n=== FICHE 2 : " + profB.displayName + " ===\n" + WeaponAnalyzer::buildReport(profB.weapon);
                return result;
            }
            result += WeaponAnalyzer::buildComparison(profA.weapon, profB.weapon);
            if (profA.isSpecialized && profB.isSpecialized)
                result += formatSpecializedComparison(profA, profB);
            else if (profA.isSpecialized || profB.isSpecialized)
            {
                if (profA.isSpecialized) result += "\n=== DONNEES COMPLEMENTAIRES : " + profA.displayName + " ===\n" + profA.specializedReport;
                if (profB.isSpecialized) result += "\n=== DONNEES COMPLEMENTAIRES : " + profB.displayName + " ===\n" + profB.specializedReport;
            }
            return result;
        }

        if (profA.isArmor && profB.isArmor)
        {
            result += formatArmorComparison(profA, profB);
            return result;
        }

        if (profA.isSpecialized && profB.isSpecialized && profA.category == profB.category)
        {
            result += formatSpecializedComparison(profA, profB);
            return result;
        }

        if (profA.isSpecialized || profB.isSpecialized || profA.category != profB.category)
        {
            result += "\n=== FICHE 1 : " + profA.displayName + " ===\n";
            result += profA.isSpecialized ? profA.specializedReport : formatFullReport(profA.ctx, intent);
            result += "\n=== FICHE 2 : " + profB.displayName + " ===\n";
            result += profB.isSpecialized ? profB.specializedReport : formatFullReport(profB.ctx, intent);
            return result;
        }

        if (intent.wantCombat)
            result += formatCombatComparison(profA.ctx, profB.ctx);
        result += formatToolsComparison(profA.ctx, profB.ctx);
        if (intent.wantSurvival)
            result += formatSurvivalComparison(profA.ctx, profB.ctx);
        result += formatMobilityUtilityComparison(profA.ctx, profB.ctx, intent);
        result += formatComponentComparisonBlocks(profA, profB);

        return result;
    }

private:
    static std::string formatComparisonRow(const std::string& label, double valA, double valB, const std::string& unit, bool higherIsBetter = true)
    {
        if (std::abs(valA) < 0.0001 && std::abs(valB) < 0.0001)
            return "";
        std::string suffix = unit.empty() ? "" : (" " + unit);
        const bool hasA = std::abs(valA) >= 0.0001;
        const bool hasB = std::abs(valB) >= 0.0001;
        std::string diffText = "N/D";
        if (hasA && hasB)
        {
            const double diff = valB - valA;
            if (std::abs(diff) < 0.005) diffText = "Egalite";
            else
            {
                const std::string sign = diff > 0.0 ? "+" : "";
                diffText = sign + JsonExtractionCore::formatNumber(diff) + suffix;
                diffText += " | " + sign + JsonExtractionCore::formatNumber((diff / valA) * 100.0) + "%";
                diffText += (higherIsBetter ? diff > 0.0 : diff < 0.0) ? " | #2 meilleur" : " | #1 meilleur";
            }
        }
        auto safe = [](std::string value) { std::replace(value.begin(), value.end(), '|', '/'); return value; };
        return "  @VSROW|" + safe(label) + "|" + (hasA ? JsonExtractionCore::formatNumber(valA) + suffix : "N/D")
            + "|" + (hasB ? JsonExtractionCore::formatNumber(valB) + suffix : "N/D") + "|" + safe(diffText) + "\n";
    }

    static std::string comparisonRow(const std::string& label, const std::string& left, const std::string& right, const std::string& difference)
    {
        auto safe = [](std::string value) { std::replace(value.begin(), value.end(), '|', '/'); return value; };
        return "  @VSROW|" + safe(label) + "|" + safe(left) + "|" + safe(right) + "|" + safe(difference) + "\n";
    }

    static std::map<std::string, std::string> collectSpecialReportValues(const std::string& report)
    {
        std::map<std::string, std::string> values;
        std::istringstream lines(report);
        std::string line, section, subgroup;
        while (std::getline(lines, line))
        {
            const std::string content = TextUtils::trimStr(line);
            if (content.empty())
                continue;
            if (content.rfind("===", 0) == 0)
            {
                section = content;
                subgroup.clear();
                continue;
            }
            if (!content.empty() && content.back() == ':')
            {
                subgroup = content.substr(0, content.size() - 1);
                continue;
            }
            const size_t split = content.find(" : ");
            if (split == std::string::npos) continue;
            const std::string label = content.substr(0, split);
            const std::string value = content.substr(split + 3);
            std::string key = section + " / " + subgroup + " / " + label;
            int suffix = 2;
            const std::string base = key;
            while (values.find(key) != values.end()) key = base + " #" + std::to_string(suffix++);
            values.emplace(std::move(key), value);
        }
        return values;
    }

    static std::string formatSpecializedComparison(const ComparableProfile& a, const ComparableProfile& b)
    {
        const auto left = collectSpecialReportValues(a.specializedReport);
        const auto right = collectSpecialReportValues(b.specializedReport);
        std::set<std::string> keys;
        for (const auto& value : left) keys.insert(value.first);
        for (const auto& value : right) keys.insert(value.first);
        std::string out = "\n=== COMPARAISON DES EQUIPEMENTS SPECIAUX ===\n";
        for (const auto& key : keys)
        {
            const auto va = left.find(key), vb = right.find(key);
            const std::string textA = va == left.end() ? "N/D" : va->second;
            const std::string textB = vb == right.end() ? "N/D" : vb->second;
            std::string difference = "Valeurs differentes";
            if (va == left.end() || vb == right.end()) 
                difference = "Present sur une seule cible";
            else if (textA == textB) 
                difference = "Identique";
            else
            {
                std::istringstream parseA(textA), parseB(textB);
                double numberA = 0.0, numberB = 0.0;
                if ((parseA >> numberA) && (parseB >> numberB))
                {
                    std::string unitA, unitB;
                    parseA >> unitA; parseB >> unitB;
                    if (unitA == unitB)
                    {
                        const double delta = numberB - numberA;
                        difference = std::abs(delta) < 0.005 ? "Identique" :
                            ((delta > 0.0 ? "+" : "") + JsonExtractionCore::formatNumber(delta) + (unitA.empty() ? "" : " " + unitA));
                    }
                }
            }
            out += comparisonRow(key, textA, textB, difference);
        }
        if (keys.empty()) 
            out += "  Aucune statistique comparable n'a ete extraite.\n";
        return out;
    }

    static ComparableProfile buildComparableProfile(const std::filesystem::path& jsonPath, const std::string& displayName, const IntentFlags& intent, const CatalogData& catalog, const std::unordered_map<std::string, std::string>& localization)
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
            bool suppressStandaloneHealth = false;
            prof.category = ItemCategoryClassifier::classify(root);
            if (ItemCategoryClassifier::isWeapon(prof.category))
            {
                prof.weapon = WeaponAnalyzer::analyze(root, catalog);
                prof.isWeapon = prof.weapon.isWeapon;
                prof.specializedReport = SpecialItemAnalyzer::buildReport(root, jsonPath, catalog, localization, suppressStandaloneHealth);
            }
            else if (prof.category == ItemCategory::MiningTool)
                prof.specializedReport = MiningAnalyzer::buildReport(root, suppressStandaloneHealth);
            else if (prof.category == ItemCategory::MedicalEquipment)
            {
                prof.specializedReport = MedicalAnalyzer::buildReport(root);
                prof.specializedReport += SpecialItemAnalyzer::buildReport(root, jsonPath, catalog, localization, suppressStandaloneHealth);
            }
            else if (prof.category == ItemCategory::TractorTool)
                prof.specializedReport = TractorBeamAnalyzer::buildReport(root);
            else if (prof.category == ItemCategory::SupportTool || prof.category == ItemCategory::Consumable || prof.category == ItemCategory::WeaponAttachment)
                prof.specializedReport = SpecialItemAnalyzer::buildReport(root, jsonPath, catalog, localization, suppressStandaloneHealth);
            else if (prof.category == ItemCategory::Explosive)
                prof.specializedReport = ExplosiveAnalyzer::buildReport(root);
            else if (prof.category == ItemCategory::MeleeWeapon)
                prof.specializedReport = MeleeAnalyzer::buildReport(root, catalog);
            if (prof.specializedReport.empty())
                prof.specializedReport = ComponentStatsAnalyzer::buildReport(root);
            prof.isSpecialized = !prof.specializedReport.empty();
            prof.ctx.visitedFiles.insert(jsonPath.generic_string());
            JsonExtractionCore::exploreJsonNode(root, "", "", 0, false, false, jsonPath, intent, catalog, prof.ctx);
            if (suppressStandaloneHealth)
                prof.ctx.itemHealth = 0.0;
            prof.ctx.componentSlots = ShipComponentAnalyzer::collect(root, jsonPath, catalog, localization);
        }
        return prof;
    }

    static std::string formatFullReport(const ExtractionContext& ctx, const IntentFlags& intent)
    {
        std::string r;
        bool hasWeaponData = intent.wantCombat && (ctx.pelletDamage > 0.0 || ctx.fireRate > 0.0 || ctx.projectileSpeed > 0.0);
        if (hasWeaponData)
            r += "\n=== ARMEMENT ===\n";
        if (hasWeaponData)
        {
            double shot = ctx.pelletDamage * static_cast<double>(ctx.pelletCount);
            if (ctx.pelletDamage > 0.0)
            {
                r += "  [Arme] Degats par tir : " + JsonExtractionCore::formatNumber(shot) + (ctx.pelletCount > 1 ? (" (x" + std::to_string(ctx.pelletCount) + ")") : "") + "\n";
                if (ctx.fireRate > 0.0)
                    r += "  [Arme] DPS theorique : " + JsonExtractionCore::formatNumber(shot * (ctx.fireRate / 60.0)) + "\n";
            }
            if (ctx.fireRate > 0.0) 
                r += "  [Arme] Cadence de tir : " + JsonExtractionCore::formatNumber(ctx.fireRate) + " RPM\n";
            if (ctx.magazineCapacity > 0.0)
                r += "  [Arme] Chargeur : " + JsonExtractionCore::formatNumber(ctx.magazineCapacity) + " munitions\n";
            if (ctx.projectileSpeed > 0.0) 
                r += "  [Arme] Velocite : " + JsonExtractionCore::formatNumber(ctx.projectileSpeed) + " m/s\n";
            if (ctx.projectileSpeed > 0.0 && ctx.projectileLifetime > 0.0)
                r += "  [Arme] Portee maximale : " + JsonExtractionCore::formatNumber(ctx.projectileSpeed * ctx.projectileLifetime) + " m\n";
            if (ctx.spreadMin > 0.0 || ctx.spreadMax > 0.0)
                r += "  [Arme] Dispersion : " + JsonExtractionCore::formatNumber(ctx.spreadMin) + " a " + JsonExtractionCore::formatNumber(ctx.spreadMax) + " deg\n";
        }
        bool hasToolData = ctx.tractorMaxMass > 0.0 || ctx.tractorForce > 0.0 || ctx.tractorMaxDist > 0.0 || ctx.miningMaxPower > 0.0 || ctx.miningMaxRange > 0.0 || !ctx.toolModifierLines.empty();
        if (hasToolData) 
            r += "\n=== OUTILS ===\n";
        if (ctx.tractorMaxMass > 0.0) 
            r += "  Tracteur : charge max " + JsonExtractionCore::formatNumber(ctx.tractorMaxMass) + " kg\n";
        if (ctx.tractorForce > 0.0)
            r += "  Tracteur : force " + JsonExtractionCore::formatNumber(ctx.tractorForce) + " N\n";
        if (ctx.tractorMaxDist > 0.0)
            r += "  Tracteur : portee " + JsonExtractionCore::formatNumber(ctx.tractorMinDist) + " a " + JsonExtractionCore::formatNumber(ctx.tractorMaxDist) + " m\n";
        if (ctx.miningMaxPower > 0.0) 
            r += "  Minage : puissance laser " + JsonExtractionCore::formatNumber(ctx.miningMinPower) + " a " + JsonExtractionCore::formatNumber(ctx.miningMaxPower) + "\n";
        if (ctx.miningMaxRange > 0.0) 
            r += "  Minage : portee optimale " + JsonExtractionCore::formatNumber(ctx.miningOptRange) + " m, max " + JsonExtractionCore::formatNumber(ctx.miningMaxRange) + " m\n";
        for (const auto& mod : ctx.toolModifierLines)
            r += mod + "\n";

        if (intent.wantSurvival)
        {
            if (!ctx.hullParts.empty() || ctx.maxShieldHp > 0.0 || ctx.itemHealth > 0.0)
                r += "\n=== RESISTANCE ET COQUE ===\n";
            if (!ctx.hullParts.empty())
            {
                std::vector<PartHp> sorted = ctx.hullParts;
                std::sort(sorted.begin(), sorted.end(), [](const PartHp& a, const PartHp& b) { return a.hp > b.hp; });
                r += "  Coque : " + JsonExtractionCore::formatNumber(ctx.totalHullHp) + " HP au total, " + std::to_string(ctx.hullParts.size()) + " sections\n";
                for (size_t i = 0; i < std::min<size_t>(15, sorted.size()); ++i)
                    r += "    " + sorted[i].name + " : " + JsonExtractionCore::formatNumber(sorted[i].hp) + " HP\n";
                if (sorted.size() > 15)
                    r += "    ... " + std::to_string(sorted.size() - 15) + " autres sections\n";
            }
            if (ctx.maxShieldHp > 0.0)
                r += "  Boucliers : " + JsonExtractionCore::formatNumber(ctx.maxShieldHp) + " HP (regeneration " + JsonExtractionCore::formatNumber(ctx.maxShieldRegen) + " HP/s)\n";
            if (ctx.hullParts.empty() && ctx.itemHealth > 0.0)
                r += "  Points de vie : " + JsonExtractionCore::formatNumber(ctx.itemHealth) + " HP\n";
        }
        if (intent.wantMobility)
        {
            if (ctx.scmSpeed > 0.0 || ctx.maxBoostSpeed > 15.0 || ctx.quantumSpeed > 0.0)
                r += "\n=== MOBILITE ===\n";
            if (ctx.scmSpeed > 0.0 || ctx.maxBoostSpeed > 15.0) 
                r += "  Vol atmospherique : SCM " + JsonExtractionCore::formatNumber(ctx.scmSpeed) + " m/s, maximum " + JsonExtractionCore::formatNumber(ctx.maxBoostSpeed) + " m/s\n";
            if (ctx.quantumSpeed > 0.0)
                r += "  Quantum : " + JsonExtractionCore::formatNumber(ctx.quantumSpeed) + " m/s\n";
        }
        if (intent.wantUtility && ctx.cargoScu > 0.0)
            r += "\n=== CAPACITES ===\n  Cargo : " + JsonExtractionCore::formatNumber(ctx.cargoScu) + " SCU\n";
        r += formatComponentList("COMPOSANTS ET EMPLACEMENTS (" + std::to_string(ctx.componentSlots.size()) + ")", ctx.componentSlots);
        if (intent.isGlobal)
        {
            std::string specs;
            if (ctx.itemSize > 0) 
                specs += "Taille S" + std::to_string(ctx.itemSize);
            if (ctx.itemGrade > 0)
                specs += (specs.empty() ? "" : " | ") + std::string("Grade ") + std::to_string(ctx.itemGrade);
            if (ctx.crewSize > 0)
                specs += (specs.empty() ? "" : " | ") + std::string("Equipage ") + std::to_string(ctx.crewSize);
            if (ctx.entityMass > 0.0)
                specs += (specs.empty() ? "" : " | ") + std::string("Masse ") + JsonExtractionCore::formatNumber(ctx.entityMass) + " kg";
            if (!specs.empty())
                r += "\n=== INFORMATIONS GENERALES ===\n  " + specs + "\n";
        }
        if (r.empty())
            r = "Aucune statistique exploitable trouvee dans les fichiers associes.\n";
        return r;
    }

    static std::string formatComponentList(const std::string& heading, const std::vector<ShipComponentSlot>& slots)
    {
        if (slots.empty())
            return {};
        std::string result = "\n=== " + heading + " ===\n";
        for (const auto& slot : slots)
        {
            const std::string sizeRange = slot.minSize > 0 && slot.minSize != slot.maxSize
                ? ("S" + std::to_string(slot.minSize) + " a S" + std::to_string(slot.maxSize))
                : ("S" + std::to_string(slot.maxSize));
            result += "  @PORT|" + slot.category + "|" + slot.name + "|" + slot.internalName + "|" + sizeRange
                + "|" + (slot.installed.empty() ? "Aucun equipement de serie renseigne" : slot.installed)
                + "|" + slot.allowedTypes + "|" + slot.restrictions + "\n";
        }
        return result;
    }

    static std::string formatComponentComparisonBlocks(const ComparableProfile& a, const ComparableProfile& b)
    {
        auto keyFor = [](const ShipComponentSlot& slot)
        {
            std::string label = TextUtils::trimStr(slot.name);
            const std::string normalized = TextUtils::toLowerStr(label);
            if (label.empty() || normalized == "attachdef" || normalized == "itemport" || normalized == "hardpoint")
                label = slot.internalName;
            std::replace(label.begin(), label.end(), ' ', '_');
            return TextUtils::toLowerStr(slot.category + "|" + label);
        };
        std::map<std::string, const ShipComponentSlot*> left, right;
        std::set<std::string> keys;
        auto indexSlots = [&](const std::vector<ShipComponentSlot>& slots, std::map<std::string, const ShipComponentSlot*>& indexed)
        {
            std::map<std::string, int> occurrence;
            for (const auto& slot : slots)
            {
                const std::string base = keyFor(slot);
                const int ordinal = ++occurrence[base];
                const std::string key = base + "#" + std::to_string(ordinal);
                indexed[key] = &slot;
                keys.insert(key);
            }
        };
        indexSlots(a.ctx.componentSlots, left);
        indexSlots(b.ctx.componentSlots, right);

        auto sizeText = [](const ShipComponentSlot& slot)
        {
            if (slot.minSize > 0 && slot.minSize != slot.maxSize)
                return "S" + std::to_string(slot.minSize) + " a S" + std::to_string(slot.maxSize);
            return slot.maxSize > 0 ? ("S" + std::to_string(slot.maxSize)) : std::string("N/D");
        };
        auto detailText = [&](const ShipComponentSlot* slot)
        {
            if (!slot) return std::string("Absent");
            std::string text = "Taille " + sizeText(*slot);
            text += " ; serie : " + (slot->installed.empty() ? std::string("aucun montage renseigne") : slot->installed);
            if (!slot->allowedTypes.empty()) 
                text += " ; types : " + slot->allowedTypes;
            if (!slot->restrictions.empty()) 
                text += " ; restrictions : " + slot->restrictions;
            return text;
        };
        auto signature = [&](const ShipComponentSlot* slot)
        {
            if (!slot) 
                return std::string{};
            return sizeText(*slot) + "|" + slot->installed + "|" + slot->allowedTypes + "|" + slot->restrictions;
        };
        auto safe = [](std::string value)
        {
            std::replace(value.begin(), value.end(), '|', '/');
            return value;
        };

        std::string out = "\n=== COMPARAISON DES COMPOSANTS ===\n";
        for (const auto& key : keys)
        {
            const auto la = left.find(key), rb = right.find(key);
            const ShipComponentSlot* slotA = la == left.end() ? nullptr : la->second;
            const ShipComponentSlot* slotB = rb == right.end() ? nullptr : rb->second;
            const ShipComponentSlot* label = slotA ? slotA : slotB;
            std::string difference;
            if (!slotA) 
                difference = "Present uniquement sur #2";
            else if (!slotB)
                difference = "Present uniquement sur #1";
            else 
                difference = signature(slotA) == signature(slotB) ? "Identique" : "Configuration differente";
            out += "  @PORTVS|" + safe(label->category) + "|" + safe(label->name.empty() ? label->internalName : label->name)
                + "|" + safe(detailText(slotA)) + "|" + safe(detailText(slotB)) + "|" + difference + "\n";
        }
        if (keys.empty())
            out += "  Aucun emplacement de composant exploitable sur les deux vehicules.\n";
        return out;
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
        double gForceA = 0.0, gForceB = 0.0;
        for (const auto& part : profA.armorParts) 
            if (part.hasGForceResistance) 
                gForceA += part.gForceResistance;
        for (const auto& part : profB.armorParts) 
            if (part.hasGForceResistance) 
                gForceB += part.gForceResistance;
        if (gForceA != 0.0 || gForceB != 0.0)
            out += formatComparisonRow("[Armure] Resistance aux forces G cumulee", gForceA * 100.0, gForceB * 100.0, "%", true);
        std::set<std::string> types;
        for (const auto& kv : redA) 
            types.insert(kv.first);
        for (const auto& kv : redB) 
            types.insert(kv.first);
        for (const auto& dt : types)
            out += formatComparisonRow("[Armure] Reduction degats " + dt, redA[dt], redB[dt], "%", true);
        if (hasTA || hasTB) 
            out += formatComparisonRow("[Armure] Temp Min", minTA, minTB, "C", false) + formatComparisonRow("[Armure] Temp Max", maxTA, maxTB, "C", true);
        return out + formatComparisonRow("[Armure] Stockage total", scuA / 1000.0, scuB / 1000.0, "mSCU", true);
    }
};

#endif
