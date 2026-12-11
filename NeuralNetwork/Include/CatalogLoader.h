#ifndef CATALOG_LOADER_H
#define CATALOG_LOADER_H

#include <string>
#include <vector>
#include <unordered_map>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <thread>
#include <chrono>
#include <algorithm>
#include "CatalogTypes.h"
#include "Json/json.hpp"

using json = nlohmann::json;

class CatalogLoader
{
public:
    static std::unordered_map<std::string, std::string> loadLocalization(const std::filesystem::path& subDataDir)
    {
        namespace fs = std::filesystem;
        std::unordered_map<std::string, std::string> dict;
        std::error_code ec;

        fs::path iniPath = subDataDir / "Localization" / "english" / "global.ini";
        if (!fs::exists(iniPath, ec) && fs::exists(subDataDir, ec))
        {
            for (const auto& entry : fs::recursive_directory_iterator(subDataDir, fs::directory_options::skip_permission_denied, ec))
            {
                if (entry.is_regular_file() && TextUtils::toLowerStr(entry.path().filename().string()) == "global.ini")
                {
                    iniPath = entry.path();
                    break;
                }
            }
        }

        std::ifstream file(iniPath, std::ios::binary);
        if (!file.is_open())
            return dict;

        dict.reserve(120000);
        std::string line;
        bool firstLine = true;
        while (std::getline(file, line))
        {
            if (firstLine)
            {
                firstLine = false;
                if (line.size() >= 3 &&
                    static_cast<unsigned char>(line[0]) == 0xEF &&
                    static_cast<unsigned char>(line[1]) == 0xBB &&
                    static_cast<unsigned char>(line[2]) == 0xBF)
                {
                    line.erase(0, 3);
                }
            }
            if (!line.empty() && line.back() == '\r')
                line.pop_back();

            size_t eqPos = line.find('=');
            if (eqPos == std::string::npos || eqPos == 0)
                continue;

            std::string key = TextUtils::trimStr(line.substr(0, eqPos));
            std::string val = TextUtils::sanitizeText(line.substr(eqPos + 1));
            if (!key.empty() && key[0] == '@')
                key.erase(0, 1);

            std::string lowerKey = TextUtils::toLowerStr(std::move(key));
            if (lowerKey.empty())
                continue;

            size_t commaPos = lowerKey.find(',');
            if (commaPos != std::string::npos)
                dict[lowerKey.substr(0, commaPos)] = val;
            dict[std::move(lowerKey)] = std::move(val);
        }
        return dict;
    }

    static CatalogData loadRawCatalog(const std::filesystem::path& dataDir, bool forceRebuild = false)
    {
        namespace fs = std::filesystem;
        // Version 21 stores entity paths relative to dataDir so the cache can
        // be moved with the installation to another user's machine.
        fs::path cacheFile = dataDir / "raw_catalog_v21.json";
        CatalogData catalog;
        std::error_code ec;

        if (!forceRebuild && fs::exists(cacheFile, ec))
        {
            if (loadFromCache(cacheFile, catalog))
                return catalog;
        }

        auto t0 = std::chrono::steady_clock::now();
        unsigned int numThreads = std::clamp(std::thread::hardware_concurrency(), 1u, 16u);
        std::cout << "[Indexation] Construction du catalogue (" << numThreads << " threads)...\n";

        auto locDict = loadLocalization(dataDir / "Data");
        fs::path entitiesDir = dataDir / "entities";
        if (!fs::exists(entitiesDir, ec))
            return catalog;

        std::string entitiesPrefix = TextUtils::toLowerStr(entitiesDir.generic_string());
        if (!entitiesPrefix.empty() && entitiesPrefix.back() != '/')
            entitiesPrefix += '/';

        std::vector<fs::path> entityFiles;
        entityFiles.reserve(65000);

        for (const auto& entry : fs::recursive_directory_iterator(dataDir, fs::directory_options::skip_permission_denied, ec))
        {
            if (!entry.is_regular_file())
                continue;

            const fs::path& p = entry.path();
            if (TextUtils::toLowerStr(p.extension().string()) != ".json")
                continue;

            std::string lowName = TextUtils::toLowerStr(p.filename().string());
            if (lowName.rfind("raw_catalog_", 0) == 0)
                continue;

            std::string lowP = TextUtils::toLowerStr(p.generic_string());
            if (lowP.rfind(entitiesPrefix, 0) == 0)
                entityFiles.push_back(p);
        }

        std::vector<WorkerBucket> buckets(numThreads);
        std::vector<std::thread> workers;
        workers.reserve(numThreads);

        size_t chunkSize = (entityFiles.size() + numThreads - 1) / numThreads;
        for (unsigned int t = 0; t < numThreads; ++t)
        {
            size_t start = t * chunkSize;
            size_t end = std::min(start + chunkSize, entityFiles.size());
            if (start >= end)
                break;

            workers.emplace_back([&, t, start, end]()
                {
                    parseEntitySlice(entityFiles, start, end, locDict, buckets[t]);
                });
        }
        for (auto& w : workers)
            w.join();

        catalog.entries.reserve(entityFiles.size());
        catalog.byUuid.reserve(entityFiles.size());
        catalog.byInternalName.reserve(entityFiles.size());

        for (auto& b : buckets)
        {
            for (auto& item : b.items)
            {
                std::string lowInternal = TextUtils::toLowerStr(item.entry.internalName);
                if (!item.entry.uuid.empty())
                    catalog.byUuid[item.entry.uuid] = item.entry.filePath;

                catalog.byInternalName[lowInternal] = item.entry.filePath;

                catalog.entries.push_back(std::move(item.entry));
            }
        }

        saveToCache(cacheFile, dataDir, catalog);

        double elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        std::cout << "[Indexation] Terminee en " << elapsed << "s.\n";
        return catalog;
    }

private:
    struct ParsedEntityItem
    {
        EntityEntry entry;
    };

    struct WorkerBucket
    {
        std::vector<ParsedEntityItem> items;
    };

    static std::string extractUuidAfterKey(const std::string& text, size_t keyEndPos)
    {
        size_t colon = text.find(':', keyEndPos);
        if (colon == std::string::npos || colon - keyEndPos > 16)
            return "";
        size_t q1 = text.find('"', colon + 1);
        if (q1 == std::string::npos || q1 - colon > 16)
            return "";
        size_t q2 = text.find('"', q1 + 1);
        if (q2 != std::string::npos && (q2 - q1 - 1) <= 40)
            return TextUtils::normalizeUuid(text.substr(q1 + 1, q2 - q1 - 1));
        return "";
    }

    static std::string extractRootUuidFast(const std::string& rawJson)
    {
        // 1. Dans les JSON StarBreaker, "__id" racine est indente de 2 espaces en fin de fichier (apres "Components")
        for (const char* rootKey : { "\n  \"__id\"", "\n  \"_recordid_\"", "\n  \"__ID\"", "\n  \"_RecordID_\"" })
        {
            size_t pos = rawJson.rfind(rootKey);
            if (pos != std::string::npos)
            {
                std::string norm = extractUuidAfterKey(rawJson, pos + std::char_traits<char>::length(rootKey));
                if (!norm.empty())
                    return norm;
            }
        }

        // 2. Fallback sur les 1024 premiers ou 1024 derniers octets (JSON compact sans indentation)
        std::string head = TextUtils::toLowerStr(rawJson.substr(0, std::min<size_t>(rawJson.size(), 1024)));
        std::string tail = (rawJson.size() > 1024)
            ? TextUtils::toLowerStr(rawJson.substr(rawJson.size() - 1024))
            : std::string();

        for (const char* key : { "\"_recordid_\"", "\"__id\"" })
        {
            size_t kLen = std::char_traits<char>::length(key);
            if (!tail.empty())
            {
                size_t pos = tail.rfind(key);
                if (pos != std::string::npos)
                {
                    std::string norm = extractUuidAfterKey(tail, pos + kLen);
                    if (!norm.empty())
                        return norm;
                }
            }
            size_t pos = head.find(key);
            if (pos != std::string::npos)
            {
                std::string norm = extractUuidAfterKey(head, pos + kLen);
                if (!norm.empty())
                    return norm;
            }
        }

        // 3. Repli pour d'autres formats JSON
        std::string scanHead = TextUtils::toLowerStr(rawJson.substr(0, std::min<size_t>(rawJson.size(), 4096)));
        for (const char* key : { "\"recordid\"", "\"guid\"", "\"uuid\"", "\"id\"" })
        {
            size_t pos = scanHead.find(key);
            if (pos != std::string::npos)
            {
                std::string norm = extractUuidAfterKey(scanHead, pos + std::char_traits<char>::length(key));
                if (!norm.empty())
                    return norm;
            }
        }
        return "";
    }

    static void parseEntitySlice(const std::vector<std::filesystem::path>& files, size_t start, size_t end, const std::unordered_map<std::string, std::string>& locDict, WorkerBucket& outBucket)
    {
        outBucket.items.reserve(end - start);
        std::string rawContent;
        for (size_t i = start; i < end; ++i)
        {
            const auto& filePath = files[i];
            std::ifstream f(filePath, std::ios::binary | std::ios::ate);
            if (!f.is_open())
                continue;

            std::streamsize sz = f.tellg();
            if (sz <= 0)
                continue;
            f.seekg(0, std::ios::beg);
            rawContent.resize(static_cast<size_t>(sz));
            f.read(&rawContent[0], sz);

            std::string internalName = filePath.stem().string();
            std::string displayName = extractDisplayNameFast(rawContent, locDict, internalName);
            std::string primaryUuid = extractRootUuidFast(rawContent);

            outBucket.items.push_back({
                { std::move(displayName), std::move(internalName), std::move(primaryUuid), filePath, static_cast<size_t>(sz), 0.0 }
                });
        }
    }

    static std::string extractDisplayNameFast(const std::string& rawJson, const std::unordered_map<std::string, std::string>& locDict, const std::string& fallbackStem)
    {
        if (locDict.empty())
            return fallbackStem;

        for (const char* field : { "\"displayName\"", "\"DisplayName\"", "\"name\"", "\"Name\"" })
        {
            size_t pos = 0;
            size_t fieldLen = std::char_traits<char>::length(field);
            while ((pos = rawJson.find(field, pos)) != std::string::npos)
            {
                pos += fieldLen;
                size_t colon = rawJson.find(':', pos);
                if (colon == std::string::npos)
                    break;
                size_t quoteStart = rawJson.find('"', colon + 1);
                if (quoteStart == std::string::npos)
                    break;
                if (quoteStart + 1 < rawJson.size() && rawJson[quoteStart + 1] == '@')
                {
                    size_t quoteEnd = rawJson.find('"', quoteStart + 2);
                    if (quoteEnd != std::string::npos)
                    {
                        std::string key = TextUtils::toLowerStr(rawJson.substr(quoteStart + 2, quoteEnd - (quoteStart + 2)));
                        if (key != "loc_empty" && key != "loc_uninitialized")
                        {
                            auto it = locDict.find(key);
                            if (it != locDict.end() && !it->second.empty())
                                return TextUtils::sanitizeText(it->second);
                        }
                    }
                }
                pos = quoteStart + 1;
            }
        }
        return fallbackStem;
    }

    static bool loadFromCache(const std::filesystem::path& cacheFile, CatalogData& catalog)
    {
        std::ifstream in(cacheFile, std::ios::binary);
        if (!in.is_open())
            return false;

        json cached = json::parse(in, nullptr, false);
        if (!cached.is_object() || !cached.contains("entries") || !cached["entries"].is_array() || cached["entries"].empty())
            return false;

        const auto& entriesArr = cached["entries"];
        catalog.entries.reserve(entriesArr.size());
        catalog.byUuid.reserve(entriesArr.size());
        catalog.byInternalName.reserve(entriesArr.size());

        for (const auto& item : entriesArr)
        {
            std::string disp = TextUtils::sanitizeText(item.value("displayName", ""));
            std::string intern = item.value("internalName", "");
            std::string uuid = item.value("uuid", "");
            std::filesystem::path fPath(item.value("filePath", ""));
            if (fPath.is_relative())
                fPath = cacheFile.parent_path() / fPath;
            size_t fSize = item.value("fileSize", size_t(0));
            std::string lowIntern = TextUtils::toLowerStr(intern);

            if (!uuid.empty())
                catalog.byUuid[uuid] = fPath;
            if (!lowIntern.empty())
            {
                catalog.byInternalName[lowIntern] = fPath;
            }
            catalog.entries.push_back({ std::move(disp), std::move(intern), std::move(uuid), std::move(fPath), fSize, 0.0 });
        }


        return true;
    }

    static void appendEscapedJson(std::string& out, const std::string& s)
    {
        out.push_back('"');
        for (unsigned char c : s)
        {
            if (c == '"')
                out += "\\\"";
            else if (c == '\\')
                out += "\\\\";
            else if (c == '\n')
                out += "\\n";
            else if (c == '\r')
                out += "\\r";
            else if (c == '\t')
                out += "\\t";
            else if (c >= 0x20)
                out.push_back(static_cast<char>(c));
        }
        out.push_back('"');
    }



    static void saveToCache(const std::filesystem::path& cacheFile, const std::filesystem::path& dataDir, const CatalogData& catalog)
    {
        std::string buf;
        buf.reserve(catalog.entries.size() * 140);
        buf += "{\"entries\":[";

        for (size_t i = 0; i < catalog.entries.size(); ++i)
        {
            if (i > 0)
                buf.push_back(',');
            const auto& e = catalog.entries[i];
            buf += "{\"displayName\":";
            appendEscapedJson(buf, e.displayName);
            buf += ",\"internalName\":";
            appendEscapedJson(buf, e.internalName);
            buf += ",\"uuid\":";
            appendEscapedJson(buf, e.uuid);
            buf += ",\"filePath\":";
            std::error_code pathError;
            auto relativePath = std::filesystem::relative(e.filePath, dataDir, pathError);
            appendEscapedJson(buf, (pathError ? e.filePath : relativePath).generic_string());
            buf += ",\"fileSize\":" + std::to_string(e.fileSize) + "}";
        }

        buf += "]}";

        std::ofstream out(cacheFile, std::ios::binary);
        if (out.is_open())
            out.write(buf.data(), static_cast<std::streamsize>(buf.size()));
    }
};

#endif
