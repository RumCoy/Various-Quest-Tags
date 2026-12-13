#include "TagDeck.h"

#include <toml++/toml.hpp>

#include <SKSE/SKSE.h>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>

namespace
{
    using namespace std::literals;

    [[nodiscard]] std::string Lower(std::string value)
    {
        std::transform(value.begin(), value.end(), value.begin(),
            [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
        return value;
    }

    [[nodiscard]] bool IsPluginFilename(std::string_view value)
    {
        const auto lowered = Lower(std::string(value));
        return lowered.ends_with(".esp") || lowered.ends_with(".esm") || lowered.ends_with(".esl");
    }

    [[nodiscard]] std::size_t ProductIndex(VxTTagDeck::Product product) noexcept
    {
        switch (product) {
        case VxTTagDeck::Product::kDialogue: return 0;
        case VxTTagDeck::Product::kBook: return 1;
        case VxTTagDeck::Product::kQuest: return 2;
        case VxTTagDeck::Product::kNotification: return 3;
        }
        return 0;
    }

    [[nodiscard]] std::optional<VxTTagDeck::Product> ProductFromKey(std::string_view key) noexcept
    {
        if (key == "VDT"sv) return VxTTagDeck::Product::kDialogue;
        if (key == "VBT"sv) return VxTTagDeck::Product::kBook;
        if (key == "VQT"sv) return VxTTagDeck::Product::kQuest;
        if (key == "VNT"sv) return VxTTagDeck::Product::kNotification;
        return std::nullopt;
    }

    [[nodiscard]] bool UsesLongTag(VxTTagDeck::Product product) noexcept
    {
        return product == VxTTagDeck::Product::kBook;
    }

    void Invalid(VxTTagDeck::ParseMode mode, std::size_t& ignored, std::string message)
    {
        if (mode == VxTTagDeck::ParseMode::kCanonical) {
            throw std::runtime_error(std::move(message));
        }
        SKSE::log::warn("Tag Deck overlay: ignored {}", message);
        ++ignored;
    }

    [[nodiscard]] std::optional<VxTTagDeck::Tags> ParseTags(
        const toml::node& node,
        std::string_view context,
        VxTTagDeck::ParseMode mode,
        std::size_t& ignoredFields)
    {
        VxTTagDeck::Tags tags;
        if (const auto value = node.value<std::string>()) {
            if (value->empty()) {
                Invalid(mode, ignoredFields, std::string(context) + ": tag must not be empty");
                return std::nullopt;
            }
            tags.push_back(*value);
            return tags;
        }

        const auto* array = node.as_array();
        if (!array) {
            Invalid(mode, ignoredFields,
                std::string(context) + ": tag must be a string or string array");
            return std::nullopt;
        }
        if (array->empty()) {
            if (mode == VxTTagDeck::ParseMode::kOverlay) {
                return tags;
            }
            Invalid(mode, ignoredFields,
                std::string(context) + ": canonical tag array must not be empty");
            return std::nullopt;
        }

        tags.reserve(array->size());
        for (const auto& item : *array) {
            const auto value = item.value<std::string>();
            if (!value || value->empty()) {
                Invalid(mode, ignoredFields,
                    std::string(context) + ": compound tags require non-empty strings");
                return std::nullopt;
            }
            tags.push_back(*value);
        }
        return tags;
    }

    [[nodiscard]] std::optional<bool> ParseBool(
        const toml::node& node,
        std::string_view context,
        VxTTagDeck::ParseMode mode,
        std::size_t& ignoredFields)
    {
        if (const auto value = node.value_exact<bool>()) return *value;
        Invalid(mode, ignoredFields, std::string(context) + ": expected true or false");
        return std::nullopt;
    }

    [[nodiscard]] std::optional<VxTTagDeck::Forms> ParseForms(
        const toml::node& node,
        std::string_view context,
        VxTTagDeck::ParseMode mode,
        std::size_t& ignoredFields)
    {
        const auto* array = node.as_array();
        if (!array) {
            Invalid(mode, ignoredFields, std::string(context) + ": expected integer array");
            return std::nullopt;
        }

        VxTTagDeck::Forms forms;
        for (const auto& item : *array) {
            const auto value = item.value<std::int64_t>();
            if (!value || *value < 0 ||
                static_cast<std::uint64_t>(*value) > std::numeric_limits<std::uint32_t>::max()) {
                Invalid(mode, ignoredFields, std::string(context) + ": invalid FormID");
                return std::nullopt;
            }
            const auto form = static_cast<std::uint32_t>(*value);
            forms.insert(form);
        }
        return forms;
    }

    void ParseProductOverride(
        const toml::node& node,
        VxTTagDeck::Product product,
        std::string_view pluginName,
        VxTTagDeck::ParseMode mode,
        VxTTagDeck::ProductOverride& output,
        std::size_t& ignoredFields)
    {
        const auto* table = node.as_table();
        if (!table) {
            Invalid(mode, ignoredFields,
                std::string(pluginName) + ": product override must be a table");
            return;
        }

        for (const auto& [key, value] : *table) {
            const auto name = key.str();
            const std::string context = std::string(pluginName) + "." + std::string(name);
            if (name == "Tag"sv) {
                if (auto parsed = ParseTags(value, context, mode, ignoredFields)) output.tag = std::move(*parsed);
            } else if (name == "TagEnabled"sv) {
                if (const auto parsed = ParseBool(value, context, mode, ignoredFields)) output.tagEnabled = *parsed;
            } else if (name == "RequiresPluginNameFallback"sv) {
                if (const auto parsed = ParseBool(value, context, mode, ignoredFields)) output.requiresPluginNameFallback = *parsed;
            } else if (name == "SkillTagsEnabled"sv && product == VxTTagDeck::Product::kBook) {
                if (const auto parsed = ParseBool(value, context, mode, ignoredFields)) output.skillTagsEnabled = *parsed;
            } else if (name == "IncludeForms"sv) {
                if (auto parsed = ParseForms(value, context, mode, ignoredFields)) output.includeForms = std::move(*parsed);
            } else if (name == "ExcludeForms"sv) {
                if (auto parsed = ParseForms(value, context, mode, ignoredFields)) output.excludeForms = std::move(*parsed);
            } else {
                Invalid(mode, ignoredFields,
                    std::string(pluginName) + ": unsupported product key '" + std::string(name) + "'");
            }
        }
    }

    void AddRepresentation(std::vector<VxTTagDeck::Tags>& representations,
        const std::optional<VxTTagDeck::Tags>& tags)
    {
        if (!tags || tags->empty()) return;
        if (std::find(representations.begin(), representations.end(), *tags) == representations.end()) {
            representations.push_back(*tags);
        }
    }

    [[nodiscard]] std::string EncodeTags(const VxTTagDeck::Tags& tags)
    {
        std::string encoded;
        for (const auto& tag : tags) {
            if (!encoded.empty()) encoded += "][";
            encoded += tag;
        }
        return encoded;
    }

    template <class T>
    void Overlay(std::optional<T>& destination, std::optional<T>& source)
    {
        if (source.has_value()) destination = std::move(source);
    }
}

namespace VxTTagDeck
{
    bool ProductOverride::Empty() const noexcept
    {
        return !requiresPluginNameFallback.has_value() && !tag.has_value() && !tagEnabled.has_value() && !skillTagsEnabled.has_value() &&
               !includeForms.has_value() && !excludeForms.has_value();
    }

    bool PluginEntry::Empty() const noexcept
    {
        if (requiresPluginNameFallback.has_value() || shortTag.has_value() || longTag.has_value()) return false;
        return std::all_of(products.begin(), products.end(),
            [](const ProductOverride& product) { return product.Empty(); });
    }

    ParseResult Parse(std::string_view source, ParseMode mode)
    {
        const toml::table root = toml::parse(source);
        ParseResult result;

        for (const auto& [key, node] : root) {
            (void)node;
            if (key.str() == "SchemaVersion"sv || key.str() == "Plugin"sv) continue;
            if (mode == ParseMode::kCanonical) {
                throw std::runtime_error("root: unsupported key '" + std::string(key.str()) + "'");
            }
            SKSE::log::warn("Tag Deck overlay: ignored root key '{}'", key.str());
            ++result.ignoredFields;
        }

        const auto* versionNode = root.get("SchemaVersion");
        if (mode == ParseMode::kCanonical || versionNode) {
            const auto version = versionNode ? versionNode->value<std::int64_t>() : std::nullopt;
            if (!version || *version != 1) {
                throw std::runtime_error("root: SchemaVersion must be integer 1");
            }
        }

        const auto* plugins = root["Plugin"].as_table();
        if (!plugins) {
            if (mode == ParseMode::kCanonical) throw std::runtime_error("root: Plugin must be a table");
            return result;
        }

        std::unordered_map<std::string, std::size_t> nameCounts;
        for (const auto& [pluginKey, pluginNode] : *plugins) {
            (void)pluginNode;
            ++nameCounts[Lower(std::string(pluginKey.str()))];
        }

        for (const auto& [pluginKey, pluginNode] : *plugins) {
            const std::string pluginName(pluginKey.str());
            const auto normalized = Lower(pluginName);
            if (nameCounts[normalized] > 1) {
                if (mode == ParseMode::kCanonical) throw std::runtime_error("case-insensitive duplicate plugin key: " + pluginName);
                SKSE::log::warn("Tag Deck overlay: ignored case-insensitive duplicate plugin '{}'", pluginName);
                ++result.ignoredEntries;
                continue;
            }
            if (!IsPluginFilename(pluginName)) {
                Invalid(mode, result.ignoredEntries, "invalid .esp/.esm/.esl plugin filename: " + pluginName);
                continue;
            }

            const auto* table = pluginNode.as_table();
            if (!table) {
                Invalid(mode, result.ignoredEntries, pluginName + ": plugin entry must be a table");
                continue;
            }

            PluginEntry entry;
            for (const auto& [key, value] : *table) {
                const auto name = key.str();
                if (name == "ShortTag"sv) {
                    if (auto parsed = ParseTags(value, pluginName + ".ShortTag", mode, result.ignoredFields)) entry.shortTag = std::move(*parsed);
                    continue;
                }
                if (name == "LongTag"sv) {
                    if (auto parsed = ParseTags(value, pluginName + ".LongTag", mode, result.ignoredFields)) entry.longTag = std::move(*parsed);
                    continue;
                }
                if (name == "RequiresPluginNameFallback"sv) {
                    if (const auto parsed = ParseBool(value, pluginName + ".RequiresPluginNameFallback", mode, result.ignoredFields)) entry.requiresPluginNameFallback = *parsed;
                    continue;
                }
                if (const auto product = ProductFromKey(name)) {
                    ParseProductOverride(value, *product, pluginName, mode,
                        entry.products[ProductIndex(*product)], result.ignoredFields);
                    continue;
                }
                Invalid(mode, result.ignoredFields,
                    pluginName + ": unsupported key '" + std::string(name) + "'");
            }

            if (mode == ParseMode::kCanonical && !entry.shortTag.has_value() && !entry.longTag.has_value()) {
                throw std::runtime_error(pluginName + ": requires ShortTag or LongTag");
            }
            if (entry.Empty()) {
                ++result.ignoredEntries;
                continue;
            }

            result.deck.plugins.insert_or_assign(normalized, std::move(entry));
            ++result.pluginCount;
        }

        if (mode == ParseMode::kCanonical && result.deck.plugins.empty()) {
            throw std::runtime_error("root: Plugin must contain at least one entry");
        }
        return result;
    }

    void Merge(Deck& destination, Deck source)
    {
        for (auto& [pluginName, sourceEntry] : source.plugins) {
            auto& destinationEntry = destination.plugins[pluginName];
            Overlay(destinationEntry.shortTag, sourceEntry.shortTag);
            Overlay(destinationEntry.longTag, sourceEntry.longTag);
            Overlay(destinationEntry.requiresPluginNameFallback, sourceEntry.requiresPluginNameFallback);
            for (std::size_t index = 0; index < destinationEntry.products.size(); ++index) {
                auto& destinationProduct = destinationEntry.products[index];
                auto& sourceProduct = sourceEntry.products[index];
                Overlay(destinationProduct.tag, sourceProduct.tag);
                Overlay(destinationProduct.tagEnabled, sourceProduct.tagEnabled);
                Overlay(destinationProduct.requiresPluginNameFallback, sourceProduct.requiresPluginNameFallback);
                Overlay(destinationProduct.skillTagsEnabled, sourceProduct.skillTagsEnabled);
                Overlay(destinationProduct.includeForms, sourceProduct.includeForms);
                Overlay(destinationProduct.excludeForms, sourceProduct.excludeForms);
            }
        }
    }

    ResolveResult Resolve(const Deck& deck, Product product)
    {
        ResolveResult result;
        result.rules.reserve(deck.plugins.size());
        const auto productIndex = ProductIndex(product);

        for (const auto& [pluginName, entry] : deck.plugins) {
            Rule rule;
            AddRepresentation(rule.tagRepresentations, entry.shortTag);
            AddRepresentation(rule.tagRepresentations, entry.longTag);

            const auto& preferred = UsesLongTag(product) ? entry.longTag : entry.shortTag;
            const auto& fallback = UsesLongTag(product) ? entry.shortTag : entry.longTag;
            if (preferred && !preferred->empty()) rule.tag = EncodeTags(*preferred);
            else if (fallback && !fallback->empty()) rule.tag = EncodeTags(*fallback);

            const auto& productOverride = entry.products[productIndex];
            rule.requiresPluginNameFallback = productOverride.requiresPluginNameFallback.value_or(entry.requiresPluginNameFallback.value_or(false));
            AddRepresentation(rule.tagRepresentations, productOverride.tag);
            if (productOverride.tag) rule.tag = EncodeTags(*productOverride.tag);
            if (productOverride.tagEnabled) rule.tagEnabled = *productOverride.tagEnabled;
            if (product == Product::kBook && productOverride.skillTagsEnabled) rule.skillTagsEnabled = *productOverride.skillTagsEnabled;
            if (productOverride.includeForms) rule.includeForms = *productOverride.includeForms;
            if (productOverride.excludeForms) rule.excludeForms = *productOverride.excludeForms;

            result.rules.emplace(pluginName, std::move(rule));
        }

        result.pluginCount = result.rules.size();
        return result;
    }
}
