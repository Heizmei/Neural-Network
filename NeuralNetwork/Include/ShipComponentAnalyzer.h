#ifndef SHIP_COMPONENT_ANALYZER_H
#define SHIP_COMPONENT_ANALYZER_H

#include <filesystem>
#include <fstream>
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <string>
#include <unordered_map>
#include <vector>
#include "CatalogTypes.h"
#include "Json/json.hpp"

using ShipJson = nlohmann::json;

struct ShipComponentSlot
{
    std::string category;
    std::string name;
    std::string internalName;
    std::string allowedTypes;
    std::string restrictions;
    std::string installed;
    int minSize = 0;
    int maxSize = 0;
};

class ShipComponentAnalyzer
{
public:
    using Localization = std::unordered_map<std::string, std::string>;

    static std::vector<ShipComponentSlot> collect(const ShipJson& root, const std::filesystem::path& entityPath, const CatalogData& catalog, const Localization& localization)
    {
        std::unordered_map<std::string, std::vector<std::string>> defaultLoadout;
        std::unordered_map<std::string, std::string> displayCache;
        std::vector<ShipComponentSlot> slots;
        std::unordered_map<std::string, size_t> slotByName;
        std::string definitionPath;
        std::string modification;
        collectRawData(root, catalog, localization, displayCache, defaultLoadout, slots, slotByName, definitionPath, modification);

        const std::filesystem::path definition = resolveDefinition(entityPath, definitionPath);
        if (!definition.empty())
            collectDefinition(definition, modification, localization, slots, slotByName);

        for (auto& slot : slots)
        {
            const auto installed = defaultLoadout.find(TextUtils::toLowerStr(slot.internalName));
            if (installed != defaultLoadout.end() && !installed->second.empty())
                slot.installed = joinCounts(installed->second);
        }

        std::sort(slots.begin(), slots.end(), [](const ShipComponentSlot& a, const ShipComponentSlot& b) {
            if (a.category != b.category) 
                return a.category < b.category;
            if (a.name != b.name) 
                return a.name < b.name;
            return a.internalName < b.internalName;
        });
        return slots;
    }

private:
    static std::string text(const ShipJson& object, const char* key)
    {
        if (!object.is_object()) 
            return {};
        auto it = object.find(key);
        if (it == object.end() || !it->is_string())
            return {};
        return it->get<std::string>();
    }

    static int integer(const ShipJson& object, const char* key)
    {
        if (!object.is_object())
            return 0;
        auto it = object.find(key);
        if (it == object.end() || !it->is_number())
            return 0;
        return it->get<int>();
    }

    static std::string translate(std::string value, const Localization& localization)
    {
        const bool isKey = !value.empty() && value.front() == '@';
        const std::string key = TextUtils::toLowerStr(isKey ? value.substr(1) : value);
        const auto found = localization.find(key);
        if (found != localization.end() && !found->second.empty() && TextUtils::toLowerStr(found->second) != "empty")
            return found->second;
        return isKey ? std::string{} : value;
    }

    static std::string itemDisplayName(const std::filesystem::path& itemPath, const Localization& localization)
    {
        std::ifstream input(itemPath, std::ios::binary);
        if (!input)
            return {};
        ShipJson item = ShipJson::parse(input, nullptr, false);
        if (item.is_discarded())
            return {};
        const ShipJson* value = &item;
        auto recordValue = item.find("_RecordValue_");
        if (recordValue != item.end() && recordValue->is_object())
            value = &*recordValue;
        auto components = value->find("Components");
        if (components == value->end() || !components->is_array())
            return {};
        for (const auto& component : *components)
        {
            if (TextUtils::toLowerStr(text(component, "_Type_")) != "sattachablecomponentparams")
                continue;
            auto attachDef = component.find("AttachDef");
            if (attachDef == component.end() || !attachDef->is_object())
                continue;
            auto localizationBlock = attachDef->find("Localization");
            if (localizationBlock == attachDef->end() || !localizationBlock->is_object())
                continue;
            const std::string name = translate(text(*localizationBlock, "Name"), localization);
            if (!name.empty()) 
                return name;
        }
        return {};
    }

    static std::string displayClass(const std::string& className, const std::string& reference,
        const CatalogData& catalog, const Localization& localization, std::unordered_map<std::string, std::string>& cache)
    {
        std::string internal = className;
        if (internal.empty() && reference.rfind("file://", 0) == 0)
            internal = std::filesystem::path(reference.substr(7)).stem().string();
        if (internal.empty()) 
            return {};
        const std::string key = TextUtils::toLowerStr(internal);
        const auto cached = cache.find(key);
        if (cached != cache.end()) 
            return cached->second;
        const auto file = catalog.byInternalName.find(key);
        std::string display = file == catalog.byInternalName.end() ? std::string{} : itemDisplayName(file->second, localization);
        cache.emplace(key, display.empty() ? internal : display);
        return cache[key];
    }

    static void collectLoadoutEntry(const ShipJson& entry, const CatalogData& catalog, const Localization& localization,
        std::unordered_map<std::string, std::string>& displayCache, std::vector<std::string>& names)
    {
        const std::string className = text(entry, "entityClassName");
        const std::string reference = text(entry, "entityClassReference");
        const std::string label = displayClass(className, reference, catalog, localization, displayCache);
        if (!label.empty()) names.push_back(label);

        auto loadout = entry.find("loadout");
        if (loadout == entry.end() || !loadout->is_object())
            return;
        auto entries = loadout->find("entries");
        if (entries == loadout->end() || !entries->is_array())
            return;
        for (const auto& child : *entries)
            collectLoadoutEntry(child, catalog, localization, displayCache, names);
    }

    static std::string categoryFor(const std::string& typeText)
    {
        const std::string type = TextUtils::toLowerStr(typeText);

        if (type.find("mining") != std::string::npos)
            return "Minage";
        if (type.find("tractor") != std::string::npos || type.find("towing") != std::string::npos)
            return "Faisceau tracteur";
        if (type.find("salvage") != std::string::npos || type.find("repair") != std::string::npos)
            return "Salvage / reparation";
        if (type.find("extinguisher") != std::string::npos || type.find("firefighting") != std::string::npos)
            return "Extincteur";
        if (TextUtils::containsAny(type, { "missilelauncher", "missilerack", "bomblauncher" }))
            return "Missiles et bombes";
        if (TextUtils::containsAny(type, { "weapon", "turret", "missile", "bomblauncher", "gatling", "gun" }))
            return "Armement";
        if (type.find("shield") != std::string::npos)
            return "Boucliers";
        if (type.find("cooler") != std::string::npos)
            return "Refroidissement";
        if (TextUtils::containsAny(type, { "powerplant", "power plant" }))
            return "Centrale electrique";
        if (TextUtils::containsAny(type, { "quantumdrive", "qdrive" }))
            return "Propulsion quantique";
        if (TextUtils::containsAny(type, { "radar", "sensor" }))
            return "Radar / capteur";
        if (TextUtils::containsAny(type, { "thruster", "propulsion", "engine", "maneuver" }))
            return "Propulsion / moteurs";
        if (TextUtils::containsAny(type, { "fueltank", "quantumfuel", "fuelintake" }))
            return "Carburant";
        if (TextUtils::containsAny(type, { "mining", "tractor", "salvage", "utility" }))
            return "Outils utilitaires";
        if (TextUtils::containsAny(type, { "armor", "armour" }))
            return "Blindage";
        if (type.find("lifesupport") != std::string::npos)
            return "Support de vie";
        if (type.find("cargogrid") != std::string::npos)
            return "Cargo";
        return {};
    }

    static std::string join(const std::vector<std::string>& values, const char* separator)
    {
        std::string result;
        for (const auto& value : values)
        {
            if (value.empty())
                continue;
            if (!result.empty())
                result += separator;
            result += value;
        }
        return result;
    }

    static std::string joinCounts(const std::vector<std::string>& values)
    {
        std::vector<std::pair<std::string, size_t>> counts;
        for (const auto& value : values)
        {
            auto found = std::find_if(counts.begin(), counts.end(), [&](const auto& item) { return item.first == value; });
            if (found == counts.end())
                counts.push_back({ value, 1 });
            else ++found->second;
        }
        std::string result;
        for (const auto& [name, count] : counts)
        {
            if (!result.empty())
                result += "  /  ";
            result += name;
            if (count > 1)
                result += " x" + std::to_string(count);
        }
        return result;
    }

    static std::string prettyInternalName(std::string name)
    {
        const std::string prefix = "hardpoint_";
        if (name.rfind(prefix, 0) == 0)
            name.erase(0, prefix.size());
        for (char& ch : name)
            if (ch == '_')
                ch = ' ';
        if (!name.empty()) name[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(name[0])));
        return name;
    }

    static bool isPlaceholderName(const std::string& name)
    {
        const std::string low = TextUtils::toLowerStr(TextUtils::trimStr(name));
        return low.empty() || low == "attachdef" || low == "itemport" || low == "hardpoint" || low == "default";
    }

    static void addSlot(std::vector<ShipComponentSlot>& slots, std::unordered_map<std::string, size_t>& slotByName, ShipComponentSlot slot)
    {
        if (slot.category.empty() || slot.internalName.empty() || slot.maxSize <= 0)
            return;
        const std::string key = TextUtils::toLowerStr(slot.internalName);
        const auto found = slotByName.find(key);
        if (found == slotByName.end())
        {
            if (isPlaceholderName(slot.name))
                slot.name = prettyInternalName(slot.internalName);
            slotByName[key] = slots.size();
            slots.push_back(std::move(slot));
            return;
        }

        ShipComponentSlot& old = slots[found->second];
        if (old.category.empty())
            old.category = slot.category;
        if (isPlaceholderName(old.name) || old.name.front() == '@')
            old.name = isPlaceholderName(slot.name) ? prettyInternalName(slot.internalName) : slot.name;
        if (old.allowedTypes.empty())
            old.allowedTypes = slot.allowedTypes;
        if (old.restrictions.empty())
            old.restrictions = slot.restrictions;
        old.minSize = slot.minSize;
        old.maxSize = slot.maxSize;
    }

    static void collectRawData( const ShipJson& node, const CatalogData& catalog, const Localization& localization,
        std::unordered_map<std::string, std::string>& displayCache,
        std::unordered_map<std::string, std::vector<std::string>>& defaultLoadout,
        std::vector<ShipComponentSlot>& slots, std::unordered_map<std::string, size_t>& slotByName,
        std::string& definitionPath, std::string& modification)
    {
        if (node.is_object())
        {
            const std::string type = text(node, "_Type_");
            if (TextUtils::toLowerStr(type) == "vehiclecomponentparams")
            {
                definitionPath = text(node, "vehicleDefinition");
                modification = text(node, "modification");
            }
            if (TextUtils::toLowerStr(type) == "sentitycomponentdefaultloadoutparams")
            {
                auto loadout = node.find("loadout");
                if (loadout != node.end() && loadout->is_object())
                {
                    auto entries = loadout->find("entries");
                    if (entries != loadout->end() && entries->is_array())
                    {
                        for (const auto& entry : *entries)
                        {
                            const std::string port = text(entry, "itemPortName");
                            if (port.empty())
                                continue;
                            auto& names = defaultLoadout[TextUtils::toLowerStr(port)];
                            collectLoadoutEntry(entry, catalog, localization, displayCache, names);
                        }
                    }
                }
            }
            if (TextUtils::toLowerStr(type) == "sitemportdef")
            {
                ShipComponentSlot slot;
                slot.internalName = text(node, "Name");
                slot.name = translate(text(node, "DisplayName"), localization);
                slot.minSize = integer(node, "MinSize");
                slot.maxSize = integer(node, "MaxSize");
                auto types = node.find("Types");
                if (types != node.end() && types->is_array())
                {
                    std::vector<std::string> typeNames;
                    for (const auto& typeEntry : *types)
                    {
                        std::string fullType = text(typeEntry, "Type");
                        auto subtypes = typeEntry.find("SubTypes");
                        if (subtypes != typeEntry.end() && subtypes->is_array())
                            for (const auto& subtype : *subtypes)
                                if (subtype.is_string() && !subtype.get<std::string>().empty())
                                    fullType += "." + subtype.get<std::string>();
                        if (!fullType.empty()) 
                            typeNames.push_back(fullType);
                        if (slot.category.empty())
                            slot.category = categoryFor(fullType);
                    }
                    slot.allowedTypes = join(typeNames, ", ");
                }
                slot.restrictions = text(node, "RequiredPortTags");
                if (slot.restrictions.empty()) 
                    slot.restrictions = text(node, "PortTags");
                addSlot(slots, slotByName, std::move(slot));
            }
            for (auto it = node.begin(); it != node.end(); ++it)
                collectRawData(it.value(), catalog, localization, displayCache, defaultLoadout, slots, slotByName, definitionPath, modification);
        }
        else if (node.is_array())
            for (const auto& child : node)
                collectRawData(child, catalog, localization, displayCache, defaultLoadout, slots, slotByName, definitionPath, modification);
    }

    static std::filesystem::path resolveDefinition(const std::filesystem::path& entityPath, std::string rel)
    {
        if (rel.empty())
            return {};
        std::replace(rel.begin(), rel.end(), '\\', '/');
        std::filesystem::path relative(rel);
        while (!relative.empty() && (relative.begin()->string() == "." || relative.begin()->string() == ".."))
            relative = relative.lexically_relative(relative.begin()->string());
        std::error_code ec;
        std::filesystem::path dir = entityPath.parent_path();
        for (int up = 0; up < 12 && !dir.empty(); ++up)
        {
            for (const auto& base : { dir, dir / "Data", dir / "data", dir / "entities" })
            {
                auto candidate = base / relative;
                if (std::filesystem::is_regular_file(candidate, ec)) 
                    return candidate;
                candidate.replace_extension(".json");
                if (std::filesystem::is_regular_file(candidate, ec))
                    return candidate;
            }
            if (dir == dir.parent_path())
                break;
            dir = dir.parent_path();
        }
        return {};
    }

    static std::string attribute(const std::string& tag, const std::string& wanted)
    {
        const std::string lower = TextUtils::toLowerStr(tag);
        const std::string key = TextUtils::toLowerStr(wanted);
        size_t pos = 0;
        while ((pos = lower.find(key, pos)) != std::string::npos)
        {
            const bool left = pos == 0 || !(std::isalnum(static_cast<unsigned char>(lower[pos - 1])) || lower[pos - 1] == '_');
            size_t end = pos + key.size();
            while (end < lower.size() && std::isspace(static_cast<unsigned char>(lower[end]))) ++end;
            if (!left || end >= lower.size() || lower[end] != '=') {
                pos += key.size();
                continue;
            }
            ++end;
            while (end < tag.size() && std::isspace(static_cast<unsigned char>(tag[end]))) ++end;
            if (end >= tag.size() || (tag[end] != '\'' && tag[end] != '"'))
                return {};
            const char quote = tag[end++];
            const size_t close = tag.find(quote, end);
            return close == std::string::npos ? std::string{} : tag.substr(end, close - end);
        }
        return {};
    }

    static std::string readFile(const std::filesystem::path& path)
    {
        std::ifstream input(path, std::ios::binary);
        if (!input) 
            return {};
        return std::string(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
    }

    static std::unordered_map<std::string, std::unordered_map<std::string, std::string>>
        selectedModificationOverrides(const std::string& xml, const std::string& selectedName)
    {
        std::unordered_map<std::string, std::unordered_map<std::string, std::string>> result;
        if (selectedName.empty())
            return result;
        size_t pos = 0;
        while ((pos = xml.find("<Modification ", pos)) != std::string::npos)
        {
            const size_t tagEnd = xml.find('>', pos);
            if (tagEnd == std::string::npos)
                break;
            const std::string tag = xml.substr(pos, tagEnd - pos + 1);
            const size_t close = xml.find("</Modification>", tagEnd);
            if (close == std::string::npos)
                break;
            pos = close + std::string("</Modification>").size();
            if (TextUtils::toLowerStr(attribute(tag, "name")) != TextUtils::toLowerStr(selectedName))
                continue;

            size_t elemPos = tagEnd + 1;
            while ((elemPos = xml.find("<Elem ", elemPos)) != std::string::npos && elemPos < close)
            {
                const size_t elemEnd = xml.find('>', elemPos);
                if (elemEnd == std::string::npos || elemEnd > close)
                    break;
                const std::string elem = xml.substr(elemPos, elemEnd - elemPos + 1);
                const std::string id = TextUtils::toLowerStr(attribute(elem, "idRef"));
                const std::string field = TextUtils::toLowerStr(attribute(elem, "name"));
                const std::string value = attribute(elem, "value");
                if (!id.empty() && !field.empty())
                    result[id][field] = value;
                elemPos = elemEnd + 1;
            }
            break;
        }
        return result;
    }

    static std::string portValue(const std::string& itemTag, const std::string& partTag,
        const std::unordered_map<std::string, std::unordered_map<std::string, std::string>>& overrides,
        const std::string& field)
    {
        std::string id = TextUtils::toLowerStr(attribute(itemTag, "id"));
        if (id.empty())
            id = TextUtils::toLowerStr(attribute(partTag, "id"));
        const auto port = overrides.find(id);
        if (port != overrides.end())
        {
            const std::string key = TextUtils::toLowerStr(field);
            const auto value = port->second.find(key);
            if (value != port->second.end())
                return value->second;
            if (key == "display_name")
            {
                const auto alternate = port->second.find("displayname");
                if (alternate != port->second.end())
                    return alternate->second;
            }
        }
        return attribute(itemTag, field);
    }

    static std::string categoryFromXmlTypes(const std::string& typeBlock, std::string& allowedTypes)
    {
        std::vector<std::string> types;
        std::string category;
        size_t pos = 0;
        while ((pos = typeBlock.find("<Type", pos)) != std::string::npos)
        {
            const size_t end = typeBlock.find('>', pos);
            if (end == std::string::npos)
                break;
            const std::string tag = typeBlock.substr(pos, end - pos + 1);
            const std::string type = attribute(tag, "type");
            const std::string subtypes = attribute(tag, "subtypes");
            if (!type.empty())
            {
                types.push_back(subtypes.empty() ? type : type + "." + subtypes);
                if (category.empty())
                    category = categoryFor(type + " " + subtypes);
            }
            pos = end + 1;
        }
        allowedTypes = join(types, ", ");
        return category;
    }

    static void collectDefinition(const std::filesystem::path& path, const std::string& modification,
        const Localization& localization, std::vector<ShipComponentSlot>& slots,
        std::unordered_map<std::string, size_t>& slotByName)
    {
        const std::string xml = readFile(path);
        if (xml.empty())
            return;
        const auto overrides = selectedModificationOverrides(xml, modification);
        size_t pos = 0;
        while ((pos = xml.find("<Part", pos)) != std::string::npos)
        {
            const size_t partEnd = xml.find('>', pos);
            if (partEnd == std::string::npos)
                break;
            const std::string partTag = xml.substr(pos, partEnd - pos + 1);
            pos = partEnd + 1;
            if (TextUtils::toLowerStr(attribute(partTag, "class")) != "itemport") 
                continue;
            const std::string closePart = "</Part>";
            const size_t partClose = xml.find(closePart, pos);
            const size_t nextPart = xml.find("<Part", pos);
            const size_t itemPort = xml.find("<ItemPort", pos);
            if (itemPort == std::string::npos || (nextPart != std::string::npos && nextPart < itemPort) || (partClose != std::string::npos && partClose < itemPort))
                continue;
            const size_t itemEnd = xml.find('>', itemPort);
            if (itemEnd == std::string::npos)
                break;
            const std::string itemTag = xml.substr(itemPort, itemEnd - itemPort + 1);
            const size_t itemClose = xml.find("</ItemPort>", itemEnd);
            const size_t typesStart = xml.find("<Types", itemEnd);
            const size_t typesEnd = typesStart == std::string::npos ? std::string::npos : xml.find("</Types>", typesStart);
            const std::string typeBlock = typesStart != std::string::npos && typesEnd != std::string::npos && (itemClose == std::string::npos || typesEnd < itemClose)
                ? xml.substr(typesStart, typesEnd - typesStart + 8) : std::string{};

            ShipComponentSlot slot;
            slot.internalName = attribute(partTag, "name");
            slot.name = translate(portValue(itemTag, partTag, overrides, "display_name"), localization);
            slot.minSize = std::atoi(portValue(itemTag, partTag, overrides, "minSize").c_str());
            slot.maxSize = std::atoi(portValue(itemTag, partTag, overrides, "maxSize").c_str());
            slot.category = categoryFromXmlTypes(typeBlock, slot.allowedTypes);
            if (slot.category.empty())
            {
                const std::string hints = TextUtils::toLowerStr(slot.internalName + " " + attribute(itemTag, "display_name") + " " + attribute(itemTag, "requiredTags") + " " + attribute(itemTag, "portTags"));
                slot.category = categoryFor(hints);
            }
            slot.restrictions = portValue(itemTag, partTag, overrides, "requiredTags");
            if (slot.restrictions.empty()) 
                slot.restrictions = portValue(itemTag, partTag, overrides, "requiredItemTags");
            if (slot.restrictions.empty()) 
                slot.restrictions = portValue(itemTag, partTag, overrides, "portTags");
            addSlot(slots, slotByName, std::move(slot));
            pos = itemClose == std::string::npos ? itemEnd + 1 : itemClose + std::string("</ItemPort>").size();
        }
    }
};

#endif
