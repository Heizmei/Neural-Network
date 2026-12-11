#ifndef JSON_EXTRACTION_CORE_H
#define JSON_EXTRACTION_CORE_H

#include <map>
#include <unordered_map>
#include <unordered_set>
#include <iomanip>
#include <string>
#include <vector>
#include <sstream>
#include <fstream>
#include <algorithm>
#include <filesystem>
#include <cmath>
#include "NeuralNetwork.h"
#include "ShipComponentAnalyzer.h"
#include "WeaponAnalyzer.h"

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
    std::vector<ShipComponentSlot> componentSlots;
    std::unordered_set<std::string> seenParts;
    std::string missingVehicleDef;
    double totalHullHp = 0.0;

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
    int itemSize = 0;
    int itemGrade = 0;
    int crewSize = 0;
};

struct ArmorPartData
{
    std::string slotLabel;
    std::string fileName;
    std::map<std::string, double> damageMultipliers;
    double gForceResistance = 0.0;
    bool hasGForceResistance = false;
    double tempMin = 0.0;
    double tempMax = 0.0;
    bool hasTemp = false;
    double microScu = 0.0;
    double health = 0.0;
};

struct ComparableProfile
{
    std::string displayName;
    std::string specializedReport;
    ItemCategory category = ItemCategory::Unknown;
    bool isArmor = false;
    bool isSpecialized = false;
    WeaponAnalyzer::Profile weapon;
    bool isWeapon = false;
    std::vector<ArmorPartData> armorParts;
    ExtractionContext ctx;
};

class JsonExtractionCore
{
public:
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

    static std::string formatPrice(double val)
    {
        long long rounded = static_cast<long long>(std::llround(val));
        std::string digits = std::to_string(rounded);
        std::string formatted;
        int count = 0;
        for (int i = static_cast<int>(digits.size()) - 1; i >= 0; --i)
        {
            if (count > 0 && count % 3 == 0 && digits[i] != '-')
                formatted += ' ';
            formatted += digits[i];
            ++count;
        }
        std::reverse(formatted.begin(), formatted.end());
        return formatted;
    }

    static void exploreJsonNode(const json& node, const std::string& key, const std::string& parentKey, int depth, bool inAmmoFile, bool inMagFile, const std::filesystem::path& baseJsonPath, const IntentFlags& intent, const CatalogData& catalog, ExtractionContext& ctx)
    {
        static const std::unordered_set<std::string> ignoredParents = { "vec3", "vec2", "quat", "ang3", "color", "bbox", "localoffset", "camera", "animation", "audio", "vfx", "sfx", "ui" };
        static const std::unordered_set<std::string> ignoredKeys = { "x", "y", "z", "w", "r", "g", "b", "a", "version", "flags", "portflags", "index", "hash", "crc", "guid" };

        if (depth > 3)
            return;
        std::string lowParent = TextUtils::toLowerStr(parentKey);
        if (!lowParent.empty() && ignoredParents.find(lowParent) != ignoredParents.end())
            return;

        if (node.is_object())
        {
            if (intent.wantSurvival)
                collectLocalHullPart(node, ctx);
            for (auto it = node.begin(); it != node.end(); ++it)
                exploreJsonNode(it.value(), it.key(), key, depth, inAmmoFile, inMagFile, baseJsonPath, intent, catalog, ctx);
            return;
        }
        if (node.is_array())
        {
            for (const auto& elem : node)
                exploreJsonNode(elem, key, parentKey, depth, inAmmoFile, inMagFile, baseJsonPath, intent, catalog, ctx);
            return;
        }
        if (node.is_string())
        {
            std::string rawStr = node.get<std::string>();
            if (rawStr.empty())
                return;
            if (TextUtils::toLowerStr(key) == "vehicledefinition")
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
                        std::string lowChild = TextUtils::toLowerStr(linkedPath.generic_string());
                        bool childAmmo = inAmmoFile || (lowChild.find("ammoparams") != std::string::npos);
                        bool childMag = inMagFile || TextUtils::containsAny(lowChild, { "magazine", "_mag", "battery" });
                        exploreJsonNode(linkedRoot, "", "", depth + 1, childAmmo, childMag, baseJsonPath, intent, catalog, ctx);
                    }
                }
            }
            return;
        }

        if (key.empty() || key[0] == '_')
            return;
        std::string lowKey = TextUtils::toLowerStr(key);
        if (ignoredKeys.find(lowKey) != ignoredKeys.end() || !node.is_number())
            return;

        double numericVal = node.get<double>();
        std::string valStr = node.is_number_float() ? formatNumber(numericVal) : std::to_string(node.get<long long>());

        if (inAmmoFile && (lowKey == "gravityscale" || lowKey == "gravitymultiplier" || lowKey == "gravity"))
        {
            ctx.hasGravityField = true;
            ctx.gravityScale = numericVal;
        }
        if (std::abs(numericVal) < 0.0001 || (depth == 0 && lowKey == "health" && numericVal <= 1.0))
            return;

        collectMetrics(key, lowKey, parentKey, lowParent, valStr, numericVal, depth, inAmmoFile, inMagFile, ctx);
        ctx.genericNumericStats[key] = (ctx.genericNumericStats.find(key) == ctx.genericNumericStats.end()) ? numericVal : std::max(ctx.genericNumericStats[key], numericVal);
    }

private:
    static std::filesystem::path resolveLinkedPath(const std::string& key, const std::string& valStr, const CatalogData& catalog, const IntentFlags& intent)
    {
        std::string lowKey = TextUtils::toLowerStr(key);
        if (lowKey == "id" || lowKey == "__id")
            return {};

        std::filesystem::path foundPath;
        if (valStr.rfind("file://", 0) == 0)
        {
            auto it = catalog.byInternalName.find(TextUtils::toLowerStr(std::filesystem::path(valStr.substr(7)).stem().string()));
            if (it != catalog.byInternalName.end())
                foundPath = it->second;
        }
        else if (!TextUtils::normalizeUuid(valStr).empty())
        {
            auto it = catalog.byUuid.find(TextUtils::normalizeUuid(valStr));
            if (it != catalog.byUuid.end())
                foundPath = it->second;
        }
        else if (lowKey == "entityclassname")
        {
            auto it = catalog.byInternalName.find(TextUtils::toLowerStr(valStr));
            if (it != catalog.byInternalName.end())
                foundPath = it->second;
        }

        if (foundPath.empty())
            return {};
        std::string p = TextUtils::toLowerStr(foundPath.generic_string());
        if (TextUtils::containsAny(p, { "scitemmanufacturer", "/audio/", "/vfx/", "/sfx/", "/materials/", "/textures/", "/animations/", "/cinematic/", "landinggear", "seataccess", "dashboard", "radar_display" }))
            return {};
        if (intent.isGlobal || p.find("_template") != std::string::npos || p.find("loadout") != std::string::npos)
            return foundPath;
        return foundPath;
    }

    static void collectLocalHullPart(const json& node, ExtractionContext& ctx)
    {
        double localDmg = 0.0;
        std::string localName;
        for (auto it = node.begin(); it != node.end(); ++it)
        {
            std::string lk = TextUtils::toLowerStr(it.key());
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

    static void parseVehicleDefinition(const std::filesystem::path& jsonPath, const std::string& relDefPath, ExtractionContext& ctx)
    {
        std::string rel = relDefPath;
        std::replace(rel.begin(), rel.end(), '\\', '/');
        std::filesystem::path dir = jsonPath.parent_path();
        std::filesystem::path foundDef;

        for (int up = 0; up < 10 && !dir.empty() && foundDef.empty(); ++up)
        {
            for (const auto& rootCand : { dir, dir / "Data", dir / "data", dir / "entities" })
            {
                std::filesystem::path direct = rootCand / rel;
                if (std::filesystem::is_regular_file(direct))
                {
                    foundDef = direct;
                    break;
                }
                std::filesystem::path asJson = std::filesystem::path(direct).replace_extension(".json");
                if (std::filesystem::is_regular_file(asJson))
                {
                    foundDef = asJson;
                    break;
                }
            }
            if (dir == dir.parent_path())
                break;
            dir = dir.parent_path();
        }
        if (foundDef.empty())
            return;

        std::ifstream vf(foundDef, std::ios::binary);
        if (!vf.is_open())
            return;
        std::string content((std::istreambuf_iterator<char>(vf)), std::istreambuf_iterator<char>());
        std::string lowContent = TextUtils::toLowerStr(content);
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
            size_t q2 = (q1 != std::string::npos) ? lowTag.find(lowTag[q1], q1 + 1) : std::string::npos;
            if (q2 == std::string::npos)
                continue;

            double dmgVal = 0.0;
            try { dmgVal = std::stod(rawTag.substr(q1 + 1, q2 - q1 - 1)); }
            catch (...) { continue; }
            if (dmgVal <= 1.0)
                continue;

            std::string partName = "Part";
            size_t namePos = lowTag.find("name=");
            if (namePos != std::string::npos)
            {
                size_t nq1 = lowTag.find_first_of("\"'", namePos + 5);
                size_t nq2 = (nq1 != std::string::npos) ? lowTag.find(lowTag[nq1], nq1 + 1) : std::string::npos;
                if (nq2 != std::string::npos)
                    partName = rawTag.substr(nq1 + 1, nq2 - nq1 - 1);
            }
            if (ctx.seenParts.insert(partName).second)
            {
                ctx.hullParts.push_back({ partName, dmgVal });
                ctx.totalHullHp += dmgVal;
            }
        }
    }

    static void collectMetrics(const std::string& key, const std::string& lowKey, const std::string& parentKey, const std::string& lowParent, const std::string& valStr, double v, int depth, bool inAmmo, bool inMag, ExtractionContext& ctx)
    {
        if ((lowKey == "firerate" || lowKey == "roundsperminute") && ctx.fireRate == 0.0)
            ctx.fireRate = v;
        if (inAmmo)
        {
            if (lowKey == "speed" && ctx.projectileSpeed == 0.0)
                ctx.projectileSpeed = v;
            else if (lowKey == "lifetime" && ctx.projectileLifetime == 0.0)
                ctx.projectileLifetime = v;
            else if ((lowKey == "pelletcount" || lowKey == "projectilespershot" || lowKey == "submunitioncount") && v >= 1.0)
                ctx.pelletCount = static_cast<int>(v);
            else if ((lowKey == "lineardrag" || lowKey == "drag") && ctx.linearDrag == 0.0)
                ctx.linearDrag = v;
            else if (lowKey.rfind("damage", 0) == 0 && lowParent.find("explosion") == std::string::npos && lowParent.find("detonation") == std::string::npos)
            {
                std::string dt = key.substr(6).empty() ? "Base" : key.substr(6);
                if (ctx.damageByType.find(dt) == ctx.damageByType.end())
                {
                    ctx.damageByType[dt] = v;
                    ctx.pelletDamage += v;
                }
            }
        }
        if ((lowKey == "maxammocount" || lowKey == "initialammocount" || (inMag && (lowKey == "ammocount" || lowKey == "capacity" || lowKey == "maxcharges"))) && v > ctx.magazineCapacity)
            ctx.magazineCapacity = v;
        if (lowKey == "minspread" || (lowKey == "min" && lowParent.find("spread") != std::string::npos))
            ctx.spreadMin = v;
        if (lowKey == "maxspread" || (lowKey == "max" && lowParent.find("spread") != std::string::npos))
            ctx.spreadMax = v;
        if ((lowKey == "maxforce" || lowKey == "pullforce" || lowKey == "pushforce" || (lowKey == "force" && lowParent.find("tractor") != std::string::npos)) && v > ctx.tractorForce)
            ctx.tractorForce = v;
        if ((lowKey == "maxmass" || lowKey == "maxtargetmass" || lowKey == "towingmaxmass" || lowKey == "masslimit") && v > ctx.tractorMaxMass)
            ctx.tractorMaxMass = v;
        if ((lowKey == "mindistance" || lowKey == "minrange") && (lowParent.find("tractor") != std::string::npos || lowParent.find("tether") != std::string::npos || depth == 0) && ctx.tractorMinDist == 0.0)
            ctx.tractorMinDist = v;
        if ((lowKey == "maxdistance" || lowKey == "tetherlength" || lowKey == "maxrange") && (lowParent.find("tractor") != std::string::npos || lowParent.find("tether") != std::string::npos || lowParent.find("beam") != std::string::npos) && v > ctx.tractorMaxDist)
            ctx.tractorMaxDist = v;
        if ((lowKey == "reelspeed" || lowKey == "pullspeed" || lowKey == "pushspeed" || lowKey == "tetherspeed") && v > ctx.tractorSpeed)
            ctx.tractorSpeed = v;
        if ((lowKey == "maxangle" || lowKey == "breakangle") && ctx.tractorMaxAngle == 0.0)
            ctx.tractorMaxAngle = v;
        if (lowKey == "minlaserpower" || (lowKey == "minpower" && (lowParent.find("mining") != std::string::npos || lowParent.find("laser") != std::string::npos)))
            ctx.miningMinPower = v;
        if ((lowKey == "maxlaserpower" || lowKey == "laserpower" || (lowKey == "maxpower" && (lowParent.find("mining") != std::string::npos || lowParent.find("laser") != std::string::npos))) && v > ctx.miningMaxPower)
            ctx.miningMaxPower = v;
        if (lowKey == "optimalrange" && ctx.miningOptRange == 0.0)
            ctx.miningOptRange = v;
        if (lowKey == "maxrange" && (lowParent.find("mining") != std::string::npos || lowParent.find("laser") != std::string::npos) && v > ctx.miningMaxRange)
            ctx.miningMaxRange = v;
        if ((lowKey == "extractionrate" || lowKey == "extractionspeed") && v > ctx.miningExtraction)
            ctx.miningExtraction = v;
        if (TextUtils::containsAny(lowKey, { "instability", "windowsize", "optimalchargewindow", "chargerate", "overchargerate", "shatterdamage", "inertmaterial", "clustering", "resistancemodifier" }) ||
            (lowKey == "multiplier" && TextUtils::containsAny(lowParent, { "mining", "instability", "window", "charge", "extraction", "shatter" })))
        {
            std::string modLine = "  [Outil / Mod] " + ((lowKey == "multiplier" && !parentKey.empty()) ? (parentKey + "." + key) : key) + " : " + valStr;
            if (ctx.addedStats.insert(modLine).second)
                ctx.toolModifierLines.push_back(modLine);
        }
        if (lowKey == "maxshieldhealth")
            ctx.maxShieldHp += v;
        if (lowKey == "maxshieldregen")
            ctx.maxShieldRegen += v;
        if ((lowKey == "health" || lowKey == "hitpoints") && ctx.itemHealth == 0.0)
            ctx.itemHealth = v;
        if (lowKey == "scmspeed" && ctx.scmSpeed == 0.0)
            ctx.scmSpeed = v;
        if ((lowKey == "maxspeed" || lowKey == "boostspeed" || lowKey == "afterburnerspeed") && v > ctx.maxBoostSpeed)
            ctx.maxBoostSpeed = v;
        if ((lowKey == "quantumspeed" || lowKey == "drivespeed") && v > ctx.quantumSpeed)
            ctx.quantumSpeed = v;
        if (depth == 0 && (lowKey == "standardcargounits" || lowKey == "scu"))
            ctx.cargoScu += v;
        if (depth == 0 && lowKey == "mass" && ctx.entityMass == 0.0)
            ctx.entityMass = v;
        if (depth == 0 && lowKey == "size" && ctx.itemSize == 0)
            ctx.itemSize = static_cast<int>(v);
        if (depth == 0 && lowKey == "grade" && ctx.itemGrade == 0)
            ctx.itemGrade = static_cast<int>(v);
        if (depth == 0 && lowKey == "crewsize" && ctx.crewSize == 0)
            ctx.crewSize = static_cast<int>(v);
    }
};

#endif
