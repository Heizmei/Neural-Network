#ifndef CATALOG_TYPES_H
#define CATALOG_TYPES_H

#include <string>
#include <vector>
#include <unordered_map>
#include <filesystem>
#include <algorithm>
#include <sstream>
#include <cctype>

struct EntityEntry
{
    std::string displayName;
    std::string internalName;
    std::string uuid;
    std::filesystem::path filePath;
    size_t fileSize = 0;
    double score = 0.0;
};

struct ShopListing
{
    std::string shopName;
    std::string location;
    double buyPrice = 0.0;
    double rentPrice = 0.0;
};

struct CatalogData
{
    std::vector<EntityEntry> entries;
    std::unordered_map<std::string, std::filesystem::path> byUuid;
    std::unordered_map<std::string, std::filesystem::path> byInternalName;
    std::unordered_map<std::string, std::string> itemKeyByInternalName;
    std::unordered_map<std::string, double> defaultBuyPrice;
    std::unordered_map<std::string, double> defaultRentPrice;
    std::unordered_map<std::string, std::vector<ShopListing>> shopsByItemUuid;
};

struct ComparisonQuery
{
    bool isComparison = false;
    std::string leftQuery;
    std::string rightQuery;
};

namespace TextUtils
{
    inline std::string toLowerStr(std::string s)
    {
        std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c)
            {
                return static_cast<char>(std::tolower(c));
            });
        return s;
    }

    inline std::string trimStr(const std::string& s)
    {
        size_t start = 0;
        while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start])))
            ++start;
        size_t end = s.size();
        while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1])))
            --end;
        return s.substr(start, end - start);
    }

    inline std::string sanitizeText(const std::string& raw)
    {
        std::string out;
        out.reserve(raw.size());
        for (size_t i = 0; i < raw.size(); ++i)
        {
            unsigned char c = static_cast<unsigned char>(raw[i]);
            if (c == 0xC2 && i + 1 < raw.size() && static_cast<unsigned char>(raw[i + 1]) == 0xA0)
            {
                out += ' ';
                ++i;
            }
            else if (c == 0xA0)
                out += ' ';
            else
                out += static_cast<char>(c);
        }
        return out;
    }

    inline bool containsAny(const std::string& haystack, const std::vector<std::string>& needles)
    {
        for (const auto& n : needles)
        {
            if (haystack.find(n) != std::string::npos)
                return true;
        }
        return false;
    }

    inline bool hasExactWord(const std::string& text, const std::string& word)
    {
        if (word.empty())
            return false;
        size_t pos = text.find(word);
        while (pos != std::string::npos)
        {
            bool leftOk = (pos == 0) || !std::isalnum(static_cast<unsigned char>(text[pos - 1]));
            bool rightOk = (pos + word.size() == text.size()) || !std::isalnum(static_cast<unsigned char>(text[pos + word.size()]));
            if (leftOk && rightOk)
                return true;
            pos = text.find(word, pos + 1);
        }
        return false;
    }

    inline std::string normalizeUuid(const std::string& raw)
    {
        size_t start = 0;
        while (start < raw.size() && (std::isspace(static_cast<unsigned char>(raw[start])) || raw[start] == '{' || raw[start] == '"'))
            ++start;
        size_t end = raw.size();
        while (end > start && (std::isspace(static_cast<unsigned char>(raw[end - 1])) || raw[end - 1] == '}' || raw[end - 1] == '"'))
            --end;

        size_t len = end - start;
        if (len != 36 && len != 32)
            return "";

        std::string hexOnly;
        hexOnly.reserve(32);
        for (size_t i = start; i < end; ++i)
        {
            size_t idx = i - start;
            char c = static_cast<char>(std::tolower(static_cast<unsigned char>(raw[i])));
            if (len == 36 && (idx == 8 || idx == 13 || idx == 18 || idx == 23))
            {
                if (c != '-')
                    return "";
                continue;
            }
            if (!std::isxdigit(static_cast<unsigned char>(c)))
                return "";
            hexOnly.push_back(c);
        }

        if (hexOnly.size() != 32 || hexOnly == "00000000000000000000000000000000")
            return "";

        return hexOnly.substr(0, 8) + "-" + hexOnly.substr(8, 4) + "-" +
            hexOnly.substr(12, 4) + "-" + hexOnly.substr(16, 4) + "-" + hexOnly.substr(20, 12);
    }

    inline std::vector<std::string> tokenizeSentence(const std::string& raw)
    {
        std::string cleaned;
        cleaned.reserve(raw.size() * 2);

        for (size_t i = 0; i < raw.size(); ++i)
        {
            unsigned char c = static_cast<unsigned char>(raw[i]);
            if (c == 0xC3 && i + 1 < raw.size())
            {
                unsigned char next = static_cast<unsigned char>(raw[i + 1]);
                if (next == 0xA9 || next == 0xA8 || next == 0xAA || next == 0xAB ||
                    next == 0x89 || next == 0x88 || next == 0x8A || next == 0x8B)
                {
                    cleaned += 'e';
                    ++i;
                    continue;
                }
                if (next == 0xA0 || next == 0xA2 || next == 0xA4 ||
                    next == 0x80 || next == 0x82 || next == 0x84)
                {
                    cleaned += 'a';
                    ++i;
                    continue;
                }
            }

            if (c == 0x82 || c == 0x8A || c == 0x88 || c == 0xE9 || c == 0xE8 || c == 0xEA)
            {
                cleaned += 'e';
                continue;
            }
            if (c == 0x85 || c == 0x83 || c == 0xE0 || c == 0xE2)
            {
                cleaned += 'a';
                continue;
            }

            char lower = static_cast<char>(std::tolower(c));
            if (lower == '?')
                cleaned += " ? ";
            else if (std::string("',.!;:()_-<>\"/").find(lower) != std::string::npos)
                cleaned += ' ';
            else
                cleaned += lower;
        }

        std::vector<std::string> tokens;
        std::istringstream iss(cleaned);
        std::string word;
        while (iss >> word)
            tokens.push_back(word);
        return tokens;
    }
}

#endif