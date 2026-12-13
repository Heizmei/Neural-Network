#ifndef ITEM_CATEGORY_H
#define ITEM_CATEGORY_H

#include <string>
#include <utility>
#include "CatalogTypes.h"
#include "Json/json.hpp"

enum class ItemCategory
{
    Unknown,
    MiningTool,
    MedicalEquipment,
    TractorTool,
    SupportTool,
    PersonalWeapon,
    ShipWeapon,
    Explosive,
    MeleeWeapon,
    Consumable,
    WeaponAttachment
};

// Selects one primary family from DataCore types and AttachDef metadata. The
// ordering is intentional: gameplay tools and medical equipment must be
// handled before the generic weapon-component family.
class ItemCategoryClassifier
{
    using Json = nlohmann::json;

public:
    static ItemCategory classify(const Json& root)
    {
        if (hasMiningData(root) || attachMetadataHas(root, { "mining", "mineable" }))
            return ItemCategory::MiningTool;
        if (hasType(root, "sweaponactionfirehealingbeamparams") ||
            attachMetadataHas(root, { "medical", "medgun", "medipen", "healer", "healing", "medicine" }))
            return ItemCategory::MedicalEquipment;
        if (hasType(root, "sweaponactionfiretractorbeamparams") ||
            hasType(root, "sweaponactionfiretractorbeamtowingparams") ||
            attachMetadataHas(root, { "tractorbeam", "towingbeam" }))
            return ItemCategory::TractorTool;
        if (hasType(root, "sweaponactionfiresalvagerepairparams") ||
            hasType(root, "sweaponactionfireextinguisherparams"))
            return ItemCategory::SupportTool;
        if (attachMetadataHas(root, { "meleeweapon", "melee_weapon", "melee-weapon", "knife", "sword" }) ||
            attachHasExactMarker(root, "melee"))
            return ItemCategory::MeleeWeapon;

        if (hasType(root, "scitemweaponcomponentparams"))
        {
            if (isPersonalEquipment(root))
                return ItemCategory::PersonalWeapon;
            return ItemCategory::ShipWeapon;
        }

        if (hasType(root, "scitemmissileparams") || hasType(root, "scitembombparams") ||
            hasType(root, "striggerabledevicesbehaviorexplosionparams"))
            return ItemCategory::Explosive;
        if (hasType(root, "scitemconsumableparams"))
            return ItemCategory::Consumable;
        if (hasType(root, "itemweaponmodifiersparams"))
            return ItemCategory::WeaponAttachment;
        return ItemCategory::Unknown;
    }

    static bool isWeapon(ItemCategory category)
    {
        return category == ItemCategory::PersonalWeapon || category == ItemCategory::ShipWeapon;
    }

    static bool isPersonalEquipment(const Json& root)
    {
        return hasType(root, "weaponpersonal") || hasType(root, "fpsweapon") || hasType(root, "personalweapon") ||
            attachMetadataHas(root, { "weaponpersonal", "fpsweapon", "personalweapon", "fps" });
    }

    static const char* displayName(ItemCategory category)
    {
        switch (category)
        {
        case ItemCategory::MiningTool: return "Outil de minage";
        case ItemCategory::MedicalEquipment: return "Equipement medical";
        case ItemCategory::TractorTool: return "Faisceau tracteur";
        case ItemCategory::SupportTool: return "Outil de support";
        case ItemCategory::PersonalWeapon: return "Arme personnelle";
        case ItemCategory::ShipWeapon: return "Arme de vaisseau";
        case ItemCategory::Explosive: return "Explosif";
        case ItemCategory::MeleeWeapon: return "Arme de corps a corps";
        case ItemCategory::Consumable: return "Consommable";
        case ItemCategory::WeaponAttachment: return "Accessoire d'arme";
        default: return "Objet";
        }
    }

private:
    static std::string lower(std::string value) { return TextUtils::toLowerStr(std::move(value)); }

    static bool hasType(const Json& node, const std::string& token)
    {
        if (node.is_object())
        {
            auto type = node.find("_Type_");
            if (type != node.end() && type->is_string() && lower(type->get<std::string>()).find(token) != std::string::npos)
                return true;
            for (auto it = node.begin(); it != node.end(); ++it)
                if (hasType(it.value(), token))
                    return true;
        }
        else if (node.is_array())
            for (const auto& value : node)
                if (hasType(value, token))
                    return true;
        return false;
    }

    static bool hasMiningData(const Json& node)
    {
        return hasType(node, "mininglaserparams") || hasType(node, "itemminingmodifierparams") ||
            hasType(node, "itemmineablerockmodifierparams") || hasType(node, "miningfilteritemmodifierparams") ||
            hasType(node, "fireminingbeamparams");
    }

    static bool attachMetadataHas(const Json& node, const std::vector<std::string>& markers)
    {
        if (node.is_object())
        {
            auto attach = node.find("AttachDef");
            if (attach != node.end() && attach->is_object())
            {
                std::string metadata;
                for (const char* key : { "Type", "SubType", "Tags" })
                {
                    auto value = attach->find(key);
                    if (value != attach->end() && value->is_string())
                        metadata += " " + lower(value->get<std::string>());
                }
                for (const auto& marker : markers)
                    if (metadata.find(marker) != std::string::npos)
                        return true;
            }
            for (auto it = node.begin(); it != node.end(); ++it)
                if (attachMetadataHas(it.value(), markers))
                    return true;
        }
        else if (node.is_array())
            for (const auto& value : node)
                if (attachMetadataHas(value, markers))
                    return true;
        return false;
    }

    static bool attachHasExactMarker(const Json& node, const std::string& marker)
    {
        if (node.is_object())
        {
            auto attach = node.find("AttachDef");
            if (attach != node.end() && attach->is_object())
            {
                for (const char* key : { "Type", "SubType", "Tags" })
                {
                    auto value = attach->find(key);
                    if (value != attach->end() && value->is_string() && TextUtils::hasExactWord(lower(value->get<std::string>()), marker))
                        return true;
                }
            }
            for (auto it = node.begin(); it != node.end(); ++it)
                if (attachHasExactMarker(it.value(), marker))
                    return true;
        }
        else if (node.is_array())
            for (const auto& value : node)
                if (attachHasExactMarker(value, marker))
                    return true;
        return false;
    }
};

#endif
