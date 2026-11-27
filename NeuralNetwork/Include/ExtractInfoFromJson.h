#ifndef EXTRACTINFOSFROMJSON
#define EXTRACTINFOSFROMJSON

#include <map>
#include <set>
#include <unordered_map>
#include <unordered_set>
#include <iomanip>
#include <string>
#include <vector>
#include <sstream>
#include <fstream>
#include <algorithm>
#include <filesystem>
#include <cctype>
#include <cmath>
#include "NeuralNetwork.h"

class ExtractInfos
{
public:
    static std::string extractStatsByIntent(const std::filesystem::path& jsonPath, const std::vector<double>& scores_mlp2, const std::unordered_map<std::string, std::string>& locDict, const CatalogData& catalog)
    {
        std::ifstream f(jsonPath, std::ios::binary);
        if (!f.is_open())
            return "";

        json root = json::parse(f, nullptr, false);
        if (root.is_discarded())
            return "";

        std::string armorReport = buildArmorSetReport(jsonPath, catalog);
        if (!armorReport.empty())
            return armorReport;

        IntentFlags intent = resolveIntentFlags(scores_mlp2);

        ExtractionContext ctx;
        ctx.visitedFiles.insert(jsonPath.generic_string());

        exploreJsonNode(root, "", "", "", 0, false, false, jsonPath, intent, locDict, catalog, ctx);

        return formatFullReport(ctx, intent);
    }

    static std::string compareEntities(const std::filesystem::path& jsonPathA, const std::string& nameA, const std::filesystem::path& jsonPathB, const std::string& nameB, const std::vector<double>& scores_mlp2, const std::unordered_map<std::string, std::string>& locDict, const CatalogData& catalog)
    {
        IntentFlags intent = resolveIntentFlags(scores_mlp2);

        ComparableProfile profA = buildComparableProfile(jsonPathA, nameA, intent, locDict, catalog);
        ComparableProfile profB = buildComparableProfile(jsonPathB, nameB, intent, locDict, catalog);

        std::string result = "=== COMPARAISON : " + profA.displayName + "  VS  " + profB.displayName + " ===\n";

        if (profA.isArmor && profB.isArmor)
        {
            result += formatArmorComparison(profA, profB);
            return result;
        }

        if (intent.wantCombat)
            result += formatCombatComparison(profA.ctx, profB.ctx);

        result += formatToolsComparison(profA.ctx, profB.ctx);

        if (intent.wantSurvival)
            result += formatSurvivalComparison(profA.ctx, profB.ctx);

        result += formatMobilityUtilityComparison(profA.ctx, profB.ctx, intent);
        result += formatGenericSharedStatsComparison(profA.ctx, profB.ctx);

        return result;
    }

private:
    struct IntentFlags
    {
        bool isCombat = false;
        bool isSurvival = false;
        bool isMobility = false;
        bool isUtility = false;
        bool isGeneral = false;
        bool isGlobal = false;
        bool wantCombat = false;
        bool wantSurvival = false;
        bool wantMobility = false;
        bool wantUtility = false;
    };

    struct PartHp
    {
        std::string name;
        double hp = 0.0;
    };

    struct ExtractionContext
    {
        std::vector<PartHp> hullParts;
        std::unordered_set<std::string> seenParts;
        std::string missingVehicleDef;
        double totalHullHp = 0.0;

        std::vector<std::string> priorityLines;
        std::vector<std::string> otherLines;
        std::unordered_set<std::string> addedStats;
        std::unordered_set<std::string> visitedFiles;
        std::map<std::string, double> genericNumericStats;

        double fireRate = 0.0;
        double projectileSpeed = 0.0;
        double projectileLifetime = 0.0;
        double pelletDamage = 0.0;
        int pelletCount = 1;
        std::map<std::string, double> damageByType;
        double magazineCapacity = 0.0;
        double gravityScale = 0.0;
        bool hasGravityField = false;
        double linearDrag = 0.0;
        double spreadMin = 0.0;
        double spreadMax = 0.0;

        double tractorForce = 0.0;
        double tractorMaxMass = 0.0;
        double tractorMinDist = 0.0;
        double tractorMaxDist = 0.0;
        double tractorSpeed = 0.0;
        double tractorMaxAngle = 0.0;

        double miningMinPower = 0.0;
        double miningMaxPower = 0.0;
        double miningOptRange = 0.0;
        double miningMaxRange = 0.0;
        double miningExtraction = 0.0;
        std::vector<std::string> toolModifierLines;

        double maxShieldHp = 0.0;
        double maxShieldRegen = 0.0;
        double itemHealth = 0.0;
        double scmSpeed = 0.0;
        double maxBoostSpeed = 0.0;
        double quantumSpeed = 0.0;
        double cargoScu = 0.0;
        double entityMass = 0.0;
    };

    struct ArmorPartData
    {
        std::string slotLabel;
        std::string fileName;
        std::map<std::string, double> damageMultipliers;
        double tempMin = 0.0;
        double tempMax = 0.0;
        bool hasTemp = false;
        double microScu = 0.0;
        double health = 0.0;
    };

    struct ComparableProfile
    {
        std::string displayName;
        bool isArmor = false;
        std::vector<ArmorPartData> armorParts;
        ExtractionContext ctx;
    };

    static ComparableProfile buildComparableProfile(const std::filesystem::path& jsonPath, const std::string& displayName, const IntentFlags& intent, const std::unordered_map<std::string, std::string>& locDict, const CatalogData& catalog)
    {
        ComparableProfile prof;
        prof.displayName = displayName;
        prof.armorParts = collectArmorParts(jsonPath, catalog);
        prof.isArmor = !prof.armorParts.empty();

        std::ifstream f(jsonPath, std::ios::binary);
        if (!f.is_open())
            return prof;

        json root = json::parse(f, nullptr, false);
        if (root.is_discarded())
            return prof;

        prof.ctx.visitedFiles.insert(jsonPath.generic_string());
        exploreJsonNode(root, "", "", "", 0, false, false, jsonPath, intent, locDict, catalog, prof.ctx);
        return prof;
    }

    static IntentFlags resolveIntentFlags(const std::vector<double>& scores_mlp2)
    {
        IntentFlags intent;
        intent.isCombat = scores_mlp2.size() > 0 && scores_mlp2[0] > 0.5;
        intent.isSurvival = scores_mlp2.size() > 1 && scores_mlp2[1] > 0.5;
        intent.isMobility = scores_mlp2.size() > 2 && scores_mlp2[2] > 0.5;
        intent.isUtility = scores_mlp2.size() > 3 && scores_mlp2[3] > 0.5;
        intent.isGeneral = scores_mlp2.size() > 4 && scores_mlp2[4] > 0.5;

        intent.isGlobal = intent.isGeneral || (!intent.isCombat && !intent.isSurvival && !intent.isMobility && !intent.isUtility);

        intent.wantCombat = intent.isGlobal || intent.isCombat;
        intent.wantSurvival = intent.isGlobal || intent.isSurvival;
        intent.wantMobility = intent.isGlobal || intent.isMobility;
        intent.wantUtility = intent.isGlobal || intent.isUtility;

        return intent;
    }

    static bool shouldFollowChildFile(const std::filesystem::path& childPath, const IntentFlags& intent)
    {
        static const std::vector<std::string> noisyPathSegments = {
            "scitemmanufacturer", "/audio/", "/vfx/", "/sfx/", "/materials/", "/textures/",
            "/animations/", "/cinematic/", "landinggear", "seataccess", "dashboard", "radar_display"
        };

        std::string p = toLowerStr(childPath.generic_string());
        if (containsAny(p, noisyPathSegments))
            return false;
        if (p.find("_template") != std::string::npos || p.find("loadout") != std::string::npos)
            return true;
        if (intent.isGlobal)
            return true;

        if (intent.wantCombat)
        {
            if (p.find("ammo") != std::string::npos || p.find("projectile") != std::string::npos || p.find("weapon") != std::string::npos || p.find("gun") != std::string::npos ||
                p.find("repeater") != std::string::npos || p.find("cannon") != std::string::npos || p.find("missile") != std::string::npos || p.find("turret") != std::string::npos ||
                p.find("mag") != std::string::npos || p.find("battery") != std::string::npos || p.find("cell") != std::string::npos)
                return true;
        }
        if (intent.wantSurvival)
        {
            if (p.find("shield") != std::string::npos || p.find("shld_") != std::string::npos || p.find("armor") != std::string::npos || p.find("armr_") != std::string::npos ||
                p.find("health") != std::string::npos || p.find("atls") != std::string::npos)
                return true;
        }
        if (intent.wantMobility)
        {
            if (p.find("thruster") != std::string::npos || p.find("qdrv_") != std::string::npos || p.find("quantum") != std::string::npos || p.find("flight_blade") != std::string::npos ||
                p.find("wheel") != std::string::npos || p.find("suspension") != std::string::npos)
                return true;
        }
        if (intent.wantUtility)
        {
            if (p.find("powr_") != std::string::npos || p.find("cool_") != std::string::npos || p.find("radr_") != std::string::npos || p.find("cargo") != std::string::npos ||
                p.find("tractor") != std::string::npos || p.find("mining") != std::string::npos || p.find("salvage") != std::string::npos || p.find("med") != std::string::npos)
                return true;
        }
        return false;
    }

    static std::filesystem::path resolveLinkedPath(const std::string& key, const std::string& valStr, const CatalogData& catalog, const IntentFlags& intent)
    {
        std::string lowKey = toLowerStr(key);
        if (lowKey == "id" || lowKey == "__id")
            return {};

        std::filesystem::path foundPath;
        if (valStr.rfind("file://", 0) == 0)
        {
            std::string stem = toLowerStr(std::filesystem::path(valStr.substr(7)).stem().string());
            auto it = catalog.byInternalName.find(stem);
            if (it != catalog.byInternalName.end())
                foundPath = it->second;
        }
        else if (isUuid(valStr))
        {
            auto it = catalog.byUuid.find(toLowerStr(valStr));
            if (it != catalog.byUuid.end())
                foundPath = it->second;
        }
        else if (lowKey == "entityclassname")
        {
            auto it = catalog.byInternalName.find(toLowerStr(valStr));
            if (it != catalog.byInternalName.end())
                foundPath = it->second;
        }

        if (!foundPath.empty() && !shouldFollowChildFile(foundPath, intent))
            return {};
        return foundPath;
    }

    static bool matchesActiveIntent(const std::string& lowKey, const std::string& lowParent, const IntentFlags& intent)
    {
        static const std::vector<std::string> combatKeys = {
            "damage", "speed", "firerate", "roundsperminute", "lifetime", "range",
            "spread", "recoil", "dps", "alpha", "heatpershot", "pellet", "ammo", "projectile",
            "gravity", "drag", "drop", "magazine"
        };

        static const std::vector<std::string> survivalKeys = {
            "health", "shield", "regen", "resistance", "armor", "damagemax", "hitpoints",
            "physical", "energy", "distortion", "thermal", "delay", "absorption"
        };

        static const std::vector<std::string> mobilityKeys = {
            "speed", "scm", "boost", "quantum", "drive", "spool", "cooldown",
            "fuel", "thrust", "angular", "accel", "pitch", "yaw", "roll", "mass"
        };

        static const std::vector<std::string> utilityKeys = {
            "cargo", "scu", "microscu", "capacity", "power", "cooling", "temperature",
            "heal", "signature", "radar", "scan", "emission"
        };

        static const std::vector<std::string> specialToolKeys = {
            "tractor", "towing", "force", "pull", "push", "reel", "tether", "maxmass", "masslimit",
            "mining", "laser", "extraction", "instability", "window", "overcharge", "shatter",
            "cluster", "inert", "salvage", "abrasion", "trawler", "healrate", "med"
        };

        static const std::vector<std::string> generalKeys = {
            "subtype", "size", "grade", "mass", "role", "career", "crewsize"
        };

        if (intent.isGlobal)
        {
            if (containsAny(lowKey, combatKeys) || containsAny(lowKey, survivalKeys) || containsAny(lowKey, mobilityKeys) ||
                containsAny(lowKey, utilityKeys) || containsAny(lowKey, specialToolKeys) || containsAny(lowKey, generalKeys))
                return true;
            if (lowKey == "multiplier" && (containsAny(lowParent, survivalKeys) || containsAny(lowParent, specialToolKeys)))
                return true;
            return false;
        }
        if (intent.isCombat)
            return containsAny(lowKey, combatKeys);
        if (intent.isSurvival)
        {
            if (containsAny(lowKey, survivalKeys))
                return true;
            if (lowKey == "multiplier" && containsAny(lowParent, survivalKeys))
                return true;
            return false;
        }
        if (intent.isMobility)
            return containsAny(lowKey, mobilityKeys);
        if (intent.isUtility)
            return containsAny(lowKey, utilityKeys) || containsAny(lowKey, specialToolKeys);
        return containsAny(lowKey, generalKeys);
    }

    static void scanVehicleJsonParts(const json& node, ExtractionContext& ctx)
    {
        if (node.is_object())
        {
            double dmgMax = 0.0;
            std::string pName;
            for (auto it = node.begin(); it != node.end(); ++it)
            {
                std::string lk = toLowerStr(it.key());
                if ((lk == "damagemax" || lk == "maxdamage" || lk == "hitpoints") && it.value().is_number())
                    dmgMax = it.value().get<double>();
                else if ((lk == "name" || lk == "partname") && it.value().is_string())
                    pName = it.value().get<std::string>();
            }
            if (dmgMax > 1.0 && !pName.empty() && ctx.seenParts.insert(pName).second)
            {
                ctx.hullParts.push_back({ pName, dmgMax });
                ctx.totalHullHp += dmgMax;
            }
            for (auto it = node.begin(); it != node.end(); ++it)
                scanVehicleJsonParts(it.value(), ctx);
        }
        else if (node.is_array())
        {
            for (const auto& el : node)
                scanVehicleJsonParts(el, ctx);
        }
    }

    static void parseVehicleXmlParts(const std::string& content, ExtractionContext& ctx)
    {
        std::string lowContent = toLowerStr(content);
        size_t pos = 0;
        while ((pos = lowContent.find("<part", pos)) != std::string::npos)
        {
            size_t endTag = lowContent.find('>', pos);
            if (endTag == std::string::npos)
                break;

            std::string rawTag = content.substr(pos, endTag - pos);
            std::string lowTag = lowContent.substr(pos, endTag - pos);
            pos = endTag + 1;

            size_t dmgPos = lowTag.find("damagemax=");
            if (dmgPos == std::string::npos)
                continue;

            size_t q1 = lowTag.find_first_of("\"'", dmgPos + 10);
            if (q1 == std::string::npos)
                continue;
            size_t q2 = lowTag.find(lowTag[q1], q1 + 1);
            if (q2 == std::string::npos)
                continue;

            double dmgVal = 0.0;
            try
            {
                dmgVal = std::stod(rawTag.substr(q1 + 1, q2 - q1 - 1));
            }
            catch (...)
            {
                continue;
            }

            if (dmgVal <= 1.0)
                continue;

            std::string partName = "Part";
            size_t namePos = lowTag.find("name=");
            if (namePos != std::string::npos)
            {
                size_t nq1 = lowTag.find_first_of("\"'", namePos + 5);
                if (nq1 != std::string::npos)
                {
                    size_t nq2 = lowTag.find(lowTag[nq1], nq1 + 1);
                    if (nq2 != std::string::npos)
                        partName = rawTag.substr(nq1 + 1, nq2 - nq1 - 1);
                }
            }

            if (ctx.seenParts.insert(partName).second)
            {
                ctx.hullParts.push_back({ partName, dmgVal });
                ctx.totalHullHp += dmgVal;
            }
        }
    }

    static void parseVehicleDefinition(const std::filesystem::path& jsonPath, const std::string& relDefPath, ExtractionContext& ctx)
    {
        std::string rel = relDefPath;
        std::replace(rel.begin(), rel.end(), '\\', '/');

        std::filesystem::path foundDef;
        std::filesystem::path dir = jsonPath.parent_path();

        for (int up = 0; up < 10 && !dir.empty(); ++up)
        {
            for (const auto& rootCand : { dir, dir / "data", dir / "entities" })
            {
                foundDef = findRelativeCaseInsensitive(rootCand, rel);
                if (!foundDef.empty())
                    break;

                std::filesystem::path relJson = std::filesystem::path(rel).replace_extension(".json");
                foundDef = findRelativeCaseInsensitive(rootCand, relJson.generic_string());
                if (!foundDef.empty())
                    break;
            }

            if (!foundDef.empty() || dir == dir.parent_path())
                break;
            dir = dir.parent_path();
        }

        if (foundDef.empty())
        {
            ctx.missingVehicleDef = rel;
            return;
        }

        std::ifstream vf(foundDef, std::ios::binary);
        if (!vf.is_open())
            return;

        std::string content((std::istreambuf_iterator<char>(vf)), std::istreambuf_iterator<char>());

        if (toLowerStr(foundDef.extension().string()) == ".json")
        {
            json vJson = json::parse(content, nullptr, false);
            if (!vJson.is_discarded())
                scanVehicleJsonParts(vJson, ctx);
            return;
        }

        parseVehicleXmlParts(content, ctx);
    }

    static void collectLocalHullPart(const json& node, ExtractionContext& ctx)
    {
        double localDmg = 0.0;
        std::string localName;
        for (auto it = node.begin(); it != node.end(); ++it)
        {
            std::string lk = toLowerStr(it.key());
            if ((lk == "damagemax" || lk == "maxdamage") && it.value().is_number())
                localDmg = it.value().get<double>();
            else if ((lk == "name" || lk == "partname") && it.value().is_string())
                localName = it.value().get<std::string>();
        }
        if (localDmg > 1.0 && !localName.empty() && ctx.seenParts.insert(localName).second)
        {
            ctx.hullParts.push_back({ localName, localDmg });
            ctx.totalHullHp += localDmg;
        }
    }

    static void collectNumericMetrics(const std::string& key, const std::string& lowKey, const std::string& parentKey, const std::string& lowParent, const std::string& valStr, double numericVal, int depth, bool inAmmoFile, bool inMagFile, ExtractionContext& ctx)
    {
        if ((lowKey == "firerate" || lowKey == "roundsperminute") && ctx.fireRate == 0.0)
            ctx.fireRate = numericVal;

        if (inAmmoFile)
        {
            if (lowKey == "speed" && ctx.projectileSpeed == 0.0)
                ctx.projectileSpeed = numericVal;
            else if (lowKey == "lifetime" && ctx.projectileLifetime == 0.0)
                ctx.projectileLifetime = numericVal;
            else if ((lowKey == "pelletcount" || lowKey == "projectilespershot" || lowKey == "submunitioncount") && numericVal >= 1.0)
                ctx.pelletCount = static_cast<int>(numericVal);
            else if ((lowKey == "lineardrag" || lowKey == "drag") && ctx.linearDrag == 0.0)
                ctx.linearDrag = numericVal;
            else if (lowKey.rfind("damage", 0) == 0 && lowParent.find("explosion") == std::string::npos && lowParent.find("detonation") == std::string::npos)
            {
                std::string dmgType = key.substr(6);
                if (dmgType.empty())
                    dmgType = "Base";
                if (ctx.damageByType.find(dmgType) == ctx.damageByType.end())
                {
                    ctx.damageByType[dmgType] = numericVal;
                    ctx.pelletDamage += numericVal;
                }
            }
        }

        if ((lowKey == "maxammocount" || lowKey == "initialammocount" ||
            (inMagFile && (lowKey == "ammocount" || lowKey == "capacity" || lowKey == "maxcharges"))) &&
            numericVal > ctx.magazineCapacity)
            ctx.magazineCapacity = numericVal;
        if (lowKey == "minspread" || (lowKey == "min" && lowParent.find("spread") != std::string::npos))
            ctx.spreadMin = numericVal;
        if (lowKey == "maxspread" || (lowKey == "max" && lowParent.find("spread") != std::string::npos))
            ctx.spreadMax = numericVal;

        if ((lowKey == "maxforce" || lowKey == "pullforce" || lowKey == "pushforce" ||
            (lowKey == "force" && lowParent.find("tractor") != std::string::npos)) && numericVal > ctx.tractorForce)
            ctx.tractorForce = numericVal;
        if ((lowKey == "maxmass" || lowKey == "maxtargetmass" || lowKey == "towingmaxmass" || lowKey == "masslimit") && numericVal > ctx.tractorMaxMass)
            ctx.tractorMaxMass = numericVal;
        if ((lowKey == "mindistance" || lowKey == "minrange") && (lowParent.find("tractor") != std::string::npos || lowParent.find("tether") != std::string::npos || depth == 0) && ctx.tractorMinDist == 0.0)
            ctx.tractorMinDist = numericVal;
        if ((lowKey == "maxdistance" || lowKey == "tetherlength" || lowKey == "maxrange") &&
            (lowParent.find("tractor") != std::string::npos || lowParent.find("tether") != std::string::npos || lowParent.find("beam") != std::string::npos) &&
            numericVal > ctx.tractorMaxDist)
            ctx.tractorMaxDist = numericVal;
        if ((lowKey == "reelspeed" || lowKey == "pullspeed" || lowKey == "pushspeed" || lowKey == "tetherspeed") && numericVal > ctx.tractorSpeed)
            ctx.tractorSpeed = numericVal;
        if ((lowKey == "maxangle" || lowKey == "breakangle") && ctx.tractorMaxAngle == 0.0)
            ctx.tractorMaxAngle = numericVal;

        if (lowKey == "minlaserpower" || (lowKey == "minpower" && (lowParent.find("mining") != std::string::npos || lowParent.find("laser") != std::string::npos)))
            ctx.miningMinPower = numericVal;
        if ((lowKey == "maxlaserpower" || lowKey == "laserpower" || (lowKey == "maxpower" && (lowParent.find("mining") != std::string::npos || lowParent.find("laser") != std::string::npos))) &&
            numericVal > ctx.miningMaxPower)
            ctx.miningMaxPower = numericVal;
        if (lowKey == "optimalrange" && ctx.miningOptRange == 0.0)
            ctx.miningOptRange = numericVal;
        if (lowKey == "maxrange" && (lowParent.find("mining") != std::string::npos || lowParent.find("laser") != std::string::npos) && numericVal > ctx.miningMaxRange)
            ctx.miningMaxRange = numericVal;
        if ((lowKey == "extractionrate" || lowKey == "extractionspeed") && numericVal > ctx.miningExtraction)
            ctx.miningExtraction = numericVal;
        if (containsAny(lowKey, { "instability", "windowsize", "optimalchargewindow", "chargerate", "overchargerate", "shatterdamage", "inertmaterial", "clustering", "resistancemodifier" }) ||
            (lowKey == "multiplier" && containsAny(lowParent, { "mining", "instability", "window", "charge", "extraction", "shatter" })))
        {
            std::string modLabel = (lowKey == "multiplier" && !parentKey.empty()) ? (parentKey + "." + key) : key;
            std::string modLine = "  [Outil / Mod] " + modLabel + " : " + valStr;
            if (ctx.addedStats.insert(modLine).second)
                ctx.toolModifierLines.push_back(modLine);
        }

        if (lowKey == "maxshieldhealth")
            ctx.maxShieldHp += numericVal;
        if (lowKey == "maxshieldregen")
            ctx.maxShieldRegen += numericVal;
        if ((lowKey == "health" || lowKey == "hitpoints") && ctx.itemHealth == 0.0)
            ctx.itemHealth = numericVal;
        if (lowKey == "scmspeed" && ctx.scmSpeed == 0.0)
            ctx.scmSpeed = numericVal;
        if ((lowKey == "maxspeed" || lowKey == "boostspeed" || lowKey == "afterburnerspeed") && numericVal > ctx.maxBoostSpeed)
            ctx.maxBoostSpeed = numericVal;
        if ((lowKey == "quantumspeed" || lowKey == "drivespeed") && numericVal > ctx.quantumSpeed)
            ctx.quantumSpeed = numericVal;
        if (lowKey == "standardcargounits" || lowKey == "scu")
            ctx.cargoScu += numericVal;
        if (depth == 0 && lowKey == "mass" && ctx.entityMass == 0.0)
            ctx.entityMass = numericVal;
    }

    static void exploreJsonNode(const json& node, const std::string& key, const std::string& parentKey, const std::string& sourceTag, int depth, bool inAmmoFile, bool inMagFile, const std::filesystem::path& baseJsonPath, const IntentFlags& intent, const std::unordered_map<std::string, std::string>& locDict, const CatalogData& catalog, ExtractionContext& ctx)
    {
        static const std::unordered_set<std::string> ignoredParentNodes = {
            "vec3", "vec2", "quat", "ang3", "color", "bbox", "localoffset",
            "camera", "animation", "audio", "vfx", "sfx", "ui"
        };

        static const std::unordered_set<std::string> ignoredKeys = {
            "x", "y", "z", "w", "r", "g", "b", "a",
            "version", "flags", "portflags", "index", "hash", "crc", "guid",
            "interactionbasesize", "interactionpointsize", "minsize", "maxsize",
            "vehiclehulldamagenormalizationvalue", "componentpenetrationdamagemultiplier",
            "emergencystatusdamagethreshold", "emergencystatuschargethreshold",
            "healthratio", "healthreductionratio", "regenreductionratio",
            "reservepoolinitialhealthratio", "reservepoolmaxhealthratio", "reservepoolregenrateratio"
        };

        static const std::vector<std::string> headlineSurvivalKeys = {
            "maxshieldhealth", "maxshieldregen", "damagedregendelay", "downedregendelay",
            "health", "damagemax", "hitpoints", "damageenergy", "damagephysical"
        };

        if (depth > 3)
            return;

        std::string lowParent = toLowerStr(parentKey);
        if (!lowParent.empty() && ignoredParentNodes.find(lowParent) != ignoredParentNodes.end())
            return;

        if (node.is_object())
        {
            if (intent.wantSurvival)
                collectLocalHullPart(node, ctx);

            for (auto it = node.begin(); it != node.end(); ++it)
                exploreJsonNode(it.value(), it.key(), key, sourceTag, depth, inAmmoFile, inMagFile, baseJsonPath, intent, locDict, catalog, ctx);
            return;
        }

        if (node.is_array())
        {
            for (const auto& elem : node)
                exploreJsonNode(elem, key, parentKey, sourceTag, depth, inAmmoFile, inMagFile, baseJsonPath, intent, locDict, catalog, ctx);
            return;
        }

        if (node.is_string())
        {
            std::string rawStr = node.get<std::string>();
            if (!rawStr.empty())
            {
                if (toLowerStr(key) == "vehicledefinition")
                {
                    parseVehicleDefinition(baseJsonPath, rawStr, ctx);
                    return;
                }

                std::filesystem::path linkedPath = resolveLinkedPath(key, rawStr, catalog, intent);
                if (!linkedPath.empty() && ctx.visitedFiles.insert(linkedPath.generic_string()).second)
                {
                    std::ifstream lf(linkedPath, std::ios::binary);
                    if (lf.is_open())
                    {
                        json linkedRoot = json::parse(lf, nullptr, false);
                        if (!linkedRoot.is_discarded())
                        {
                            std::string childTag = linkedPath.stem().string();
                            std::string lowChildPath = toLowerStr(linkedPath.generic_string());
                            bool childIsAmmo = inAmmoFile || (lowChildPath.find("ammoparams") != std::string::npos);
                            bool childIsMag = inMagFile || (lowChildPath.find("magazine") != std::string::npos ||
                                lowChildPath.find("_mag") != std::string::npos ||
                                lowChildPath.find("battery") != std::string::npos);

                            exploreJsonNode(linkedRoot, "", "", childTag, depth + 1, childIsAmmo, childIsMag, baseJsonPath, intent, locDict, catalog, ctx);
                        }
                    }
                    return;
                }
            }
        }

        if (key.empty() || key[0] == '_')
            return;

        std::string lowKey = toLowerStr(key);
        if (ignoredKeys.find(lowKey) != ignoredKeys.end())
            return;

        std::string valStr;
        double numericVal = 0.0;
        bool isNumeric = false;

        if (node.is_number_integer())
        {
            long long v = node.get<long long>();
            numericVal = static_cast<double>(v);
            isNumeric = true;
            valStr = std::to_string(v);
        }
        else if (node.is_number_unsigned())
        {
            unsigned long long v = node.get<unsigned long long>();
            numericVal = static_cast<double>(v);
            isNumeric = true;
            valStr = std::to_string(v);
        }
        else if (node.is_number_float())
        {
            double v = node.get<double>();
            numericVal = v;
            isNumeric = true;
            valStr = formatNumber(v);
        }
        else if (node.is_string())
        {
            valStr = node.get<std::string>();
            if (valStr.empty() || isUuid(valStr) || valStr.rfind("file://", 0) == 0)
                return;

            std::string lowVal = toLowerStr(valStr);
            if (lowVal.find("loc_empty") != std::string::npos || lowVal.find("loc_uninitialized") != std::string::npos)
                return;

            if (valStr[0] == '@' && !locDict.empty())
            {
                std::string locKey = toLowerStr(valStr.substr(1));
                auto found = locDict.find(locKey);
                if (found != locDict.end() && !found->second.empty())
                    valStr = found->second;
            }
        }
        else
        {
            return;
        }

        if (inAmmoFile && isNumeric && (lowKey == "gravityscale" || lowKey == "gravitymultiplier" || lowKey == "gravity"))
        {
            ctx.hasGravityField = true;
            ctx.gravityScale = numericVal;
        }

        if (isNumeric && std::abs(numericVal) < 0.0001)
            return;

        if (depth == 0 && lowKey == "health" && isNumeric && numericVal <= 1.0)
            return;

        if (isNumeric)
            collectNumericMetrics(key, lowKey, parentKey, lowParent, valStr, numericVal, depth, inAmmoFile, inMagFile, ctx);

        if (matchesActiveIntent(lowKey, lowParent, intent))
        {
            std::string displayKey = (lowKey == "multiplier" && !parentKey.empty()) ? (parentKey + "." + key) : key;
            std::string prefix = sourceTag.empty() ? "  " : ("  [" + sourceTag + "] ");
            std::string line = prefix + displayKey + " : " + valStr;

            if (isNumeric)
            {
                if (ctx.genericNumericStats.find(displayKey) == ctx.genericNumericStats.end())
                    ctx.genericNumericStats[displayKey] = numericVal;
                else
                    ctx.genericNumericStats[displayKey] = std::max(ctx.genericNumericStats[displayKey], numericVal);
            }

            if (ctx.addedStats.insert(line).second)
            {
                if (isNumeric && (!intent.isSurvival || containsAny(lowKey, headlineSurvivalKeys)))
                    ctx.priorityLines.push_back(line);
                else
                    ctx.otherLines.push_back(line);
            }
        }
    }

    static std::string formatComparisonRow(const std::string& label, double valA, double valB, const std::string& unit, bool higherIsBetter = true)
    {
        if (std::abs(valA) < 0.0001 && std::abs(valB) < 0.0001)
            return "";

        std::string unitSuffix = unit.empty() ? "" : (" " + unit);
        std::string diffText;
        double diff = valB - valA;

        if (std::abs(diff) < 0.005)
        {
            diffText = "Egalite";
        }
        else
        {
            std::string sign = diff > 0.0 ? "+" : "";
            diffText = sign + formatNumber(diff) + unitSuffix;
            if (std::abs(valA) > 0.0001)
            {
                double pct = (diff / valA) * 100.0;
                diffText += " | " + sign + formatNumber(pct) + "%";
            }

            bool bWins = higherIsBetter ? (diff > 0.0) : (diff < 0.0);
            diffText += bWins ? " -> #2" : " -> #1";
        }

        return "  " + label + " : " + formatNumber(valA) + unitSuffix + "  vs  " + formatNumber(valB) + unitSuffix + "  (" + diffText + ")\n";
    }

    static std::string formatCombatComparison(const ExtractionContext& ctxA, const ExtractionContext& ctxB)
    {
        std::string out;
        double shotA = ctxA.pelletDamage * static_cast<double>(ctxA.pelletCount);
        double shotB = ctxB.pelletDamage * static_cast<double>(ctxB.pelletCount);
        double dpsA = (shotA > 0.0 && ctxA.fireRate > 0.0) ? (shotA * (ctxA.fireRate / 60.0)) : 0.0;
        double dpsB = (shotB > 0.0 && ctxB.fireRate > 0.0) ? (shotB * (ctxB.fireRate / 60.0)) : 0.0;
        double rangeA = (ctxA.projectileSpeed > 0.0 && ctxA.projectileLifetime > 0.0) ? (ctxA.projectileSpeed * ctxA.projectileLifetime) : 0.0;
        double rangeB = (ctxB.projectileSpeed > 0.0 && ctxB.projectileLifetime > 0.0) ? (ctxB.projectileSpeed * ctxB.projectileLifetime) : 0.0;

        out += formatComparisonRow("[Arme] DPS theorique", dpsA, dpsB, "", true);
        out += formatComparisonRow("[Arme] Degats par tir", shotA, shotB, "", true);
        out += formatComparisonRow("[Arme] Cadence de tir", ctxA.fireRate, ctxB.fireRate, "RPM", true);
        out += formatComparisonRow("[Arme] Taille du chargeur", ctxA.magazineCapacity, ctxB.magazineCapacity, "", true);
        out += formatComparisonRow("[Arme] Velocite", ctxA.projectileSpeed, ctxB.projectileSpeed, "m/s", true);
        out += formatComparisonRow("[Arme] Portee maximale", rangeA, rangeB, "m", true);
        out += formatComparisonRow("[Arme] Dispersion max", ctxA.spreadMax, ctxB.spreadMax, "deg", false);
        return out;
    }

    static std::string formatToolsComparison(const ExtractionContext& ctxA, const ExtractionContext& ctxB)
    {
        std::string out;
        out += formatComparisonRow("[Tracteur] Poids max", ctxA.tractorMaxMass, ctxB.tractorMaxMass, "kg", true);
        out += formatComparisonRow("[Tracteur] Force max", ctxA.tractorForce, ctxB.tractorForce, "N", true);
        out += formatComparisonRow("[Tracteur] Portee max", ctxA.tractorMaxDist, ctxB.tractorMaxDist, "m", true);
        out += formatComparisonRow("[Tracteur] Vitesse traction", ctxA.tractorSpeed, ctxB.tractorSpeed, "m/s", true);

        out += formatComparisonRow("[Minage] Puissance min", ctxA.miningMinPower, ctxB.miningMinPower, "", false);
        out += formatComparisonRow("[Minage] Puissance max", ctxA.miningMaxPower, ctxB.miningMaxPower, "", true);
        out += formatComparisonRow("[Minage] Portee optimale", ctxA.miningOptRange, ctxB.miningOptRange, "m", true);
        out += formatComparisonRow("[Minage] Portee max", ctxA.miningMaxRange, ctxB.miningMaxRange, "m", true);
        out += formatComparisonRow("[Minage] Extraction", ctxA.miningExtraction, ctxB.miningExtraction, "", true);
        return out;
    }

    static std::string formatSurvivalComparison(const ExtractionContext& ctxA, const ExtractionContext& ctxB)
    {
        std::string out;
        out += formatComparisonRow("[Coque] PV Totaux", ctxA.totalHullHp, ctxB.totalHullHp, "HP", true);
        out += formatComparisonRow("[Survie] Boucliers", ctxA.maxShieldHp, ctxB.maxShieldHp, "HP", true);
        out += formatComparisonRow("[Survie] Regen boucliers", ctxA.maxShieldRegen, ctxB.maxShieldRegen, "HP/s", true);
        if (ctxA.hullParts.empty() && ctxB.hullParts.empty())
            out += formatComparisonRow("[Survie] PV Objet", ctxA.itemHealth, ctxB.itemHealth, "HP", true);
        return out;
    }

    static std::string formatMobilityUtilityComparison(const ExtractionContext& ctxA, const ExtractionContext& ctxB, const IntentFlags& intent)
    {
        std::string out;
        if (intent.wantMobility)
        {
            out += formatComparisonRow("[Mobilite] Vitesse SCM", ctxA.scmSpeed, ctxB.scmSpeed, "m/s", true);
            out += formatComparisonRow("[Mobilite] Vitesse Max", ctxA.maxBoostSpeed, ctxB.maxBoostSpeed, "m/s", true);
            out += formatComparisonRow("[Mobilite] Vitesse Quantum", ctxA.quantumSpeed, ctxB.quantumSpeed, "m/s", true);
            out += formatComparisonRow("[Info] Masse", ctxA.entityMass, ctxB.entityMass, "kg", false);
        }
        if (intent.wantUtility)
            out += formatComparisonRow("[Utilitaire] Cargo", ctxA.cargoScu, ctxB.cargoScu, "SCU", true);
        return out;
    }

    static std::string formatGenericSharedStatsComparison(const ExtractionContext& ctxA, const ExtractionContext& ctxB)
    {
        static const std::unordered_set<std::string> alreadyShown = {
            "firerate", "roundsperminute", "speed", "lifetime", "maxammocount", "initialammocount",
            "minspread", "maxspread", "maxforce", "pullforce", "pushforce", "maxmass", "maxtargetmass",
            "mindistance", "maxdistance", "reelspeed", "minlaserpower", "maxlaserpower", "optimalrange",
            "maxrange", "extractionrate", "maxshieldhealth", "maxshieldregen", "health", "hitpoints",
            "scmspeed", "maxspeed", "boostspeed", "afterburnerspeed", "quantumspeed", "drivespeed",
            "standardcargounits", "scu", "mass"
        };

        std::set<std::string> allKeys;
        for (const auto& kv : ctxA.genericNumericStats)
            allKeys.insert(kv.first);
        for (const auto& kv : ctxB.genericNumericStats)
            allKeys.insert(kv.first);

        std::string out;
        size_t count = 0;
        for (const auto& key : allKeys)
        {
            if (count >= 20)
                break;

            std::string lk = toLowerStr(key);
            if (alreadyShown.find(lk) != alreadyShown.end())
                continue;

            auto itA = ctxA.genericNumericStats.find(key);
            auto itB = ctxB.genericNumericStats.find(key);
            double valA = (itA != ctxA.genericNumericStats.end()) ? itA->second : 0.0;
            double valB = (itB != ctxB.genericNumericStats.end()) ? itB->second : 0.0;

            bool lowerBetter = containsAny(lk, { "delay", "cooldown", "spool", "heat", "draw", "signature", "recoil", "drag", "consumption" });
            std::string row = formatComparisonRow("[Stat] " + key, valA, valB, "", !lowerBetter);
            if (!row.empty())
            {
                out += row;
                ++count;
            }
        }
        return out;
    }

    static std::string formatArmorComparison(const ComparableProfile& profA, const ComparableProfile& profB)
    {
        auto summarizeArmor = [](const std::vector<ArmorPartData>& parts, std::map<std::string, double>& outReductionPct, double& outMinTemp, double& outMaxTemp, bool& outHasTemp, double& outMicroScu, double& outTotalHp)
            {
                std::map<std::string, double> sumMult;
                std::map<std::string, int> countMult;
                outMinTemp = 9999.0;
                outMaxTemp = -9999.0;
                outHasTemp = false;
                outMicroScu = 0.0;
                outTotalHp = 0.0;

                for (const auto& p : parts)
                {
                    outMicroScu += p.microScu;
                    outTotalHp += p.health;
                    if (p.hasTemp)
                    {
                        outMinTemp = std::min(outMinTemp, p.tempMin);
                        outMaxTemp = std::max(outMaxTemp, p.tempMax);
                        outHasTemp = true;
                    }
                    for (const auto& kv : p.damageMultipliers)
                    {
                        sumMult[kv.first] += kv.second;
                        countMult[kv.first] += 1;
                    }
                }
                for (const auto& kv : sumMult)
                {
                    double avgMult = kv.second / static_cast<double>(countMult[kv.first]);
                    outReductionPct[kv.first] = (1.0 - avgMult) * 100.0;
                }
            };

        std::map<std::string, double> redA, redB;
        double minTA, maxTA, scuA, hpA;
        double minTB, maxTB, scuB, hpB;
        bool hasTA, hasTB;

        summarizeArmor(profA.armorParts, redA, minTA, maxTA, hasTA, scuA, hpA);
        summarizeArmor(profB.armorParts, redB, minTB, maxTB, hasTB, scuB, hpB);

        std::string out;
        out += formatComparisonRow("[Armure] Pieces detectees", static_cast<double>(profA.armorParts.size()), static_cast<double>(profB.armorParts.size()), "/4", true);
        out += formatComparisonRow("[Armure] PV cumules", hpA, hpB, "HP", true);

        std::set<std::string> dmgTypes;
        for (const auto& kv : redA)
            dmgTypes.insert(kv.first);
        for (const auto& kv : redB)
            dmgTypes.insert(kv.first);

        for (const auto& dt : dmgTypes)
            out += formatComparisonRow("[Armure] Resistance " + dt, redA[dt], redB[dt], "%", true);

        if (hasTA || hasTB)
        {
            out += formatComparisonRow("[Armure] Temp Min", minTA, minTB, "C", false);
            out += formatComparisonRow("[Armure] Temp Max", maxTA, maxTB, "C", true);
        }
        out += formatComparisonRow("[Armure] Stockage total", scuA / 1000.0, scuB / 1000.0, "mSCU", true);
        return out;
    }

    static std::string formatCombatSection(const ExtractionContext& ctx)
    {
        if (ctx.pelletDamage <= 0.0 && ctx.fireRate <= 0.0 && ctx.projectileSpeed <= 0.0)
            return "";

        std::string result;
        if (ctx.pelletDamage > 0.0)
        {
            double totalShotDamage = ctx.pelletDamage * static_cast<double>(ctx.pelletCount);
            if (ctx.pelletCount > 1)
            {
                result += "  [Arme] Degats par balle (pellet) : " + formatNumber(ctx.pelletDamage) + " (x" + std::to_string(ctx.pelletCount) + " projectiles)\n";
                result += "  [Arme] Degats par tir (salve) : " + formatNumber(totalShotDamage) + "\n";
            }
            else
                result += "  [Arme] Degats par balle / tir : " + formatNumber(ctx.pelletDamage) + "\n";

            if (ctx.damageByType.size() > 1)
            {
                std::string breakdown;
                for (const auto& kv : ctx.damageByType)
                {
                    if (!breakdown.empty())
                        breakdown += " | ";
                    breakdown += kv.first + ": " + formatNumber(kv.second);
                }
                result += "  [Arme] Repartition degats : " + breakdown + "\n";
            }

            if (ctx.fireRate > 0.0)
                result += "  [Arme] DPS theorique : " + formatNumber(totalShotDamage * (ctx.fireRate / 60.0)) + "\n";
        }

        if (ctx.fireRate > 0.0)
            result += "  [Arme] Cadence de tir : " + formatNumber(ctx.fireRate) + " RPM\n";
        if (ctx.magazineCapacity > 0.0)
            result += "  [Arme] Taille du chargeur : " + formatNumber(ctx.magazineCapacity) + " munitions\n";
        if (ctx.projectileSpeed > 0.0)
            result += "  [Arme] Velocite : " + formatNumber(ctx.projectileSpeed) + " m/s\n";
        if (ctx.projectileSpeed > 0.0 && ctx.projectileLifetime > 0.0)
            result += "  [Arme] Portee maximale : " + formatNumber(ctx.projectileSpeed * ctx.projectileLifetime) + " m\n";

        if (ctx.hasGravityField || ctx.linearDrag > 0.0)
        {
            if (ctx.gravityScale > 0.0)
            {
                std::string dropInfo = "  [Arme] Retombee (gravite) : Oui (facteur " + formatNumber(ctx.gravityScale) + ")";
                if (ctx.projectileSpeed > 0.0)
                {
                    double maxR = (ctx.projectileLifetime > 0.0) ? (ctx.projectileSpeed * ctx.projectileLifetime) : 500.0;
                    double refDist = std::min(500.0, maxR);
                    double t = refDist / ctx.projectileSpeed;
                    double dropMeters = 0.5 * 9.81 * ctx.gravityScale * t * t;
                    dropInfo += " -> chute de " + formatNumber(dropMeters) + " m a " + formatNumber(refDist) + " m";
                }
                result += dropInfo + "\n";
            }
            else if (ctx.hasGravityField)
                result += "  [Arme] Retombee (gravite) : Aucune (trajectoire tendue)\n";

            if (ctx.linearDrag > 0.0)
                result += "  [Arme] Trainee aerodynamique (drag) : " + formatNumber(ctx.linearDrag) + "\n";
        }

        if (ctx.spreadMin > 0.0 || ctx.spreadMax > 0.0)
            result += "  [Arme] Dispersion : " + formatNumber(ctx.spreadMin) + " a " + formatNumber(ctx.spreadMax) + " deg\n";

        return result;
    }

    static std::string formatToolsSection(const ExtractionContext& ctx)
    {
        std::string result;
        if (ctx.tractorForce > 0.0 || ctx.tractorMaxMass > 0.0 || ctx.tractorMaxDist > 0.0)
        {
            if (ctx.tractorMaxMass > 0.0)
                result += "  [Tracteur / MaxLift] Poids max soulevable : " + formatNumber(ctx.tractorMaxMass) + " kg (" + formatNumber(ctx.tractorMaxMass / 1000.0) + " tonnes)\n";
            if (ctx.tractorForce > 0.0)
            {
                double liftKg1G = ctx.tractorForce / 9.81;
                result += "  [Tracteur / MaxLift] Force max : " + formatNumber(ctx.tractorForce) + " N (~" + formatNumber(liftKg1G) + " kg / " + formatNumber(liftKg1G / 1000.0) + " t sous 1G)\n";
            }
            if (ctx.tractorMaxDist > 0.0)
                result += "  [Tracteur / MaxLift] Portee : " + formatNumber(ctx.tractorMinDist) + " m a " + formatNumber(ctx.tractorMaxDist) + " m\n";
            if (ctx.tractorSpeed > 0.0)
                result += "  [Tracteur / MaxLift] Vitesse de traction : " + formatNumber(ctx.tractorSpeed) + " m/s\n";
            if (ctx.tractorMaxAngle > 0.0)
                result += "  [Tracteur / MaxLift] Angle max : " + formatNumber(ctx.tractorMaxAngle) + " deg\n";
        }

        if (ctx.miningMaxPower > 0.0 || ctx.miningOptRange > 0.0 || ctx.miningMaxRange > 0.0 || ctx.miningExtraction > 0.0)
        {
            if (ctx.miningMaxPower > 0.0)
                result += "  [Minage] Puissance laser : " + formatNumber(ctx.miningMinPower) + " a " + formatNumber(ctx.miningMaxPower) + "\n";
            if (ctx.miningOptRange > 0.0 || ctx.miningMaxRange > 0.0)
                result += "  [Minage] Portee : optimale " + formatNumber(ctx.miningOptRange) + " m / max " + formatNumber(ctx.miningMaxRange) + " m\n";
            if (ctx.miningExtraction > 0.0)
                result += "  [Minage] Vitesse extraction : " + formatNumber(ctx.miningExtraction) + "\n";
        }

        for (const auto& modLine : ctx.toolModifierLines)
            result += modLine + "\n";

        return result;
    }

    static std::string formatSurvivalSection(const ExtractionContext& ctx)
    {
        std::string result;
        if (!ctx.hullParts.empty())
        {
            std::vector<PartHp> sortedParts = ctx.hullParts;
            std::sort(sortedParts.begin(), sortedParts.end(), [](const PartHp& a, const PartHp& b)
                {
                    return a.hp > b.hp;
                });

            result += "  [Coque / Structure] PV Totaux : " + formatNumber(ctx.totalHullHp) + " HP\n";
            size_t maxParts = std::min<size_t>(15, sortedParts.size());
            for (size_t i = 0; i < maxParts; ++i)
                result += "  [Piece] " + sortedParts[i].name + " : " + formatNumber(sortedParts[i].hp) + " HP\n";
        }
        else if (!ctx.missingVehicleDef.empty())
            result += "  [Info] Structure vehicule non extraite sur disque : " + ctx.missingVehicleDef + "\n";

        if (ctx.maxShieldHp > 0.0)
            result += "  [Survie] Boucliers : " + formatNumber(ctx.maxShieldHp) + " HP (Regen : " + formatNumber(ctx.maxShieldRegen) + " HP/s)\n";
        if (ctx.hullParts.empty() && ctx.itemHealth > 0.0)
            result += "  [Survie] PV Objet / Blindage : " + formatNumber(ctx.itemHealth) + " HP\n";

        return result;
    }

    static std::string formatMobilityAndUtilitySection(const ExtractionContext& ctx, const IntentFlags& intent)
    {
        std::string result;
        if (intent.wantMobility)
        {
            if (ctx.scmSpeed > 0.0 || ctx.maxBoostSpeed > 0.0)
                result += "  [Mobilite] Vitesse : SCM " + formatNumber(ctx.scmSpeed) + " m/s / Max " + formatNumber(ctx.maxBoostSpeed) + " m/s\n";
            if (ctx.quantumSpeed > 0.0)
                result += "  [Mobilite] Vitesse Quantum : " + formatNumber(ctx.quantumSpeed) + " m/s\n";
            if (ctx.entityMass > 0.0)
                result += "  [Info] Masse : " + formatNumber(ctx.entityMass) + " kg\n";
        }

        if (intent.wantUtility && ctx.cargoScu > 0.0)
            result += "  [Utilitaire] Capacite Cargo : " + formatNumber(ctx.cargoScu) + " SCU\n";

        return result;
    }

    static std::string formatDetailLinesSection(const ExtractionContext& ctx, const IntentFlags& intent)
    {
        std::string result;
        size_t maxDetailLines = intent.isGlobal ? 35 : 25;
        size_t count = 0;

        for (const auto& line : ctx.priorityLines)
        {
            if (count >= maxDetailLines)
                break;
            result += line + "\n";
            ++count;
        }
        for (const auto& line : ctx.otherLines)
        {
            if (count >= maxDetailLines)
                break;
            result += line + "\n";
            ++count;
        }

        return result;
    }

    static std::string formatFullReport(const ExtractionContext& ctx, const IntentFlags& intent)
    {
        std::string result;
        if (intent.wantCombat)
            result += formatCombatSection(ctx);
        result += formatToolsSection(ctx);
        if (intent.wantSurvival)
            result += formatSurvivalSection(ctx);
        result += formatMobilityAndUtilitySection(ctx, intent);
        result += formatDetailLinesSection(ctx, intent);
        return result;
    }

    static bool detectArmorSlot(const std::string& internalNameLower, std::string& outSlot, std::string& outPrefix, std::string& outSuffix)
    {
        static const std::vector<std::string> slots = { "helmet", "core", "arms", "legs" };
        for (const auto& slot : slots)
        {
            std::string midToken = "_" + slot + "_";
            size_t pos = internalNameLower.find(midToken);
            if (pos != std::string::npos)
            {
                outSlot = slot;
                outPrefix = internalNameLower.substr(0, pos);
                outSuffix = internalNameLower.substr(pos + midToken.size());
                return true;
            }

            std::string endToken = "_" + slot;
            if (internalNameLower.size() > endToken.size() && internalNameLower.compare(internalNameLower.size() - endToken.size(), endToken.size(), endToken) == 0)
            {
                outSlot = slot;
                outPrefix = internalNameLower.substr(0, internalNameLower.size() - endToken.size());
                outSuffix = "";
                return true;
            }
        }
        return false;
    }

    static void scanArmorPieceNode(const json& node, const std::string& key, const std::string& parentKey, ArmorPartData& data)
    {
        if (node.is_object())
        {
            for (auto it = node.begin(); it != node.end(); ++it)
                scanArmorPieceNode(it.value(), it.key(), key, data);
            return;
        }
        if (node.is_array())
        {
            for (const auto& el : node)
                scanArmorPieceNode(el, key, parentKey, data);
            return;
        }
        if (!node.is_number())
            return;

        double val = node.get<double>();
        std::string lowKey = toLowerStr(key);
        std::string lowParent = toLowerStr(parentKey);

        if (lowKey == "multiplier" && lowParent.find("resistance") != std::string::npos)
        {
            std::string typeName = parentKey;
            size_t resPos = toLowerStr(typeName).find("resistance");
            if (resPos != std::string::npos && resPos > 0)
                typeName = typeName.substr(0, resPos);
            data.damageMultipliers[typeName] = val;
        }
        else if (lowKey == "minresistance")
        {
            data.tempMin = val;
            data.hasTemp = true;
        }
        else if (lowKey == "maxresistance")
        {
            data.tempMax = val;
            data.hasTemp = true;
        }
        else if (lowKey == "microscu" && val > 0.0)
            data.microScu += val;
        else if (lowKey == "scu" && val > 0.0)
            data.microScu += val * 1000000.0;
        else if ((lowKey == "health" || lowKey == "damagemax") && val > 1.0 && data.health == 0.0)
            data.health = val;
    }

    static ArmorPartData parseSingleArmorPiece(const std::filesystem::path& piecePath, const std::string& slotLabel)
    {
        ArmorPartData data;
        data.slotLabel = slotLabel;
        data.fileName = piecePath.filename().string();

        std::ifstream f(piecePath, std::ios::binary);
        if (!f.is_open())
            return data;

        json root = json::parse(f, nullptr, false);
        if (root.is_discarded())
            return data;

        scanArmorPieceNode(root, "", "", data);
        return data;
    }

    static std::vector<ArmorPartData> collectArmorParts(const std::filesystem::path& jsonPath, const CatalogData& catalog)
    {
        std::string stemLow = toLowerStr(jsonPath.stem().string());
        std::string pathLow = toLowerStr(jsonPath.generic_string());

        std::string detectedSlot, prefix, suffix;
        bool isArmorSlot = detectArmorSlot(stemLow, detectedSlot, prefix, suffix);
        if (!isArmorSlot && pathLow.find("/armor/") == std::string::npos)
            return {};

        struct SlotInfo
        {
            std::string token;
            std::string label;
        };
        static const std::vector<SlotInfo> allSlots = {
            { "helmet", "Casque" },
            { "core",   "Torse" },
            { "arms",   "Bras" },
            { "legs",   "Jambes" }
        };

        std::vector<ArmorPartData> parts;

        if (isArmorSlot)
        {
            for (const auto& s : allSlots)
            {
                std::filesystem::path targetPath;
                if (s.token == detectedSlot)
                    targetPath = jsonPath;
                else
                {
                    std::string exactCandidate = suffix.empty()
                        ? (prefix + "_" + s.token)
                        : (prefix + "_" + s.token + "_" + suffix);

                    auto it = catalog.byInternalName.find(exactCandidate);
                    if (it != catalog.byInternalName.end())
                        targetPath = it->second;
                    else
                    {
                        std::string prefixNeedle = prefix + "_" + s.token;
                        for (const auto& entry : catalog.entries)
                        {
                            std::string candLow = toLowerStr(entry.internalName);
                            if (candLow.rfind(prefixNeedle, 0) == 0 && candLow.find("paint") == std::string::npos && candLow.find("test") == std::string::npos)
                            {
                                targetPath = entry.filePath;
                                break;
                            }
                        }
                    }
                }

                if (!targetPath.empty())
                    parts.push_back(parseSingleArmorPiece(targetPath, s.label));
            }
        }
        else
            parts.push_back(parseSingleArmorPiece(jsonPath, "Piece"));

        return parts;
    }

    static std::string formatArmorSetReport(const std::vector<ArmorPartData>& parts)
    {
        std::map<std::string, double> sumMult;
        std::map<std::string, int> countMult;
        double totalMicroScu = 0.0;
        double minTemp = 9999.0;
        double maxTemp = -9999.0;
        bool anyTemp = false;

        for (const auto& p : parts)
        {
            totalMicroScu += p.microScu;
            if (p.hasTemp)
            {
                minTemp = std::min(minTemp, p.tempMin);
                maxTemp = std::max(maxTemp, p.tempMax);
                anyTemp = true;
            }
            for (const auto& kv : p.damageMultipliers)
            {
                sumMult[kv.first] += kv.second;
                countMult[kv.first] += 1;
            }
        }

        std::string out;
        if (parts.size() > 1)
        {
            out += "  [Set Armure] Pieces detectees : " + std::to_string(parts.size()) + "/4\n";
            for (const auto& kv : sumMult)
            {
                double avgMult = kv.second / static_cast<double>(countMult[kv.first]);
                double reductionPct = (1.0 - avgMult) * 100.0;
                out += "  [Set Armure] Resistance " + kv.first + " : -" + formatNumber(reductionPct)
                    + "% (mult " + formatNumber(avgMult) + ")\n";
            }
            if (anyTemp)
                out += "  [Set Armure] Temperature : " + formatNumber(minTemp) + " C a +" + formatNumber(maxTemp) + " C\n";
            if (totalMicroScu > 0.0)
                out += "  [Set Armure] Stockage total : " + formatNumber(totalMicroScu / 1000.0) + " mSCU ("
                + formatNumber(totalMicroScu) + " uSCU)\n";
        }

        for (const auto& p : parts)
        {
            out += "  [" + p.slotLabel + " - " + p.fileName + "]\n";
            if (p.health > 0.0)
                out += "    PV : " + formatNumber(p.health) + "\n";
            for (const auto& kv : p.damageMultipliers)
            {
                double reductionPct = (1.0 - kv.second) * 100.0;
                out += "    " + kv.first + " : -" + formatNumber(reductionPct) + "% (mult " + formatNumber(kv.second) + ")\n";
            }
            if (p.hasTemp)
                out += "    Temp : " + formatNumber(p.tempMin) + " C / +" + formatNumber(p.tempMax) + " C\n";
            if (p.microScu > 0.0)
                out += "    Stockage : " + formatNumber(p.microScu / 1000.0) + " mSCU\n";
        }

        return out;
    }

    static std::string buildArmorSetReport(const std::filesystem::path& jsonPath, const CatalogData& catalog)
    {
        std::vector<ArmorPartData> parts = collectArmorParts(jsonPath, catalog);
        if (parts.empty())
            return "";
        return formatArmorSetReport(parts);
    }

    static std::filesystem::path findRelativeCaseInsensitive(const std::filesystem::path& baseDir, const std::string& relUnixPath)
    {
        namespace fs = std::filesystem;
        std::error_code ec;
        if (!fs::exists(baseDir, ec))
            return {};

        fs::path current = baseDir;
        std::istringstream iss(relUnixPath);
        std::string segment;

        while (std::getline(iss, segment, '/'))
        {
            if (segment.empty() || segment == ".")
                continue;

            fs::path direct = current / segment;
            if (fs::exists(direct, ec))
            {
                current = direct;
                continue;
            }

            std::string lowSeg = toLowerStr(segment);
            bool matched = false;
            for (const auto& entry : fs::directory_iterator(current, ec))
            {
                if (toLowerStr(entry.path().filename().string()) == lowSeg)
                {
                    current = entry.path();
                    matched = true;
                    break;
                }
            }

            if (!matched)
                return {};
        }

        return fs::is_regular_file(current, ec) ? current : fs::path{};
    }

    static bool isUuid(const std::string& s)
    {
        return s.size() == 36 && s[8] == '-' && s[13] == '-' && s[18] == '-' && s[23] == '-';
    }

    static std::string formatNumber(double val)
    {
        std::ostringstream oss;
        oss << std::fixed << std::setprecision(2) << val;
        std::string s = oss.str();
        if (s.find('.') != std::string::npos)
        {
            while (!s.empty() && s.back() == '0')
                s.pop_back();
            if (!s.empty() && s.back() == '.')
                s.pop_back();
        }
        return s;
    }

    static bool containsAny(const std::string& haystack, const std::vector<std::string>& needles)
    {
        for (const auto& n : needles)
        {
            if (haystack.find(n) != std::string::npos)
                return true;
        }
        return false;
    }

    static std::string toLowerStr(std::string s)
    {
        std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c)
            {
                return static_cast<char>(std::tolower(c));
            });
        return s;
    }
};

#endif