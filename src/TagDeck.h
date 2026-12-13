#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace VxTTagDeck
{
    enum class Product
    {
        kDialogue,
        kBook,
        kQuest,
        kNotification
    };

    enum class ParseMode
    {
        kCanonical,
        kOverlay
    };

    using Tags = std::vector<std::string>;
    using Forms = std::unordered_set<std::uint32_t>;

    struct ProductOverride
    {
        std::optional<bool> requiresPluginNameFallback;
        std::optional<Tags> tag;
        std::optional<bool> tagEnabled;
        std::optional<bool> skillTagsEnabled;
        std::optional<Forms> includeForms;
        std::optional<Forms> excludeForms;

        [[nodiscard]] bool Empty() const noexcept;
    };

    struct PluginEntry
    {
        std::optional<bool> requiresPluginNameFallback;
        std::optional<Tags> shortTag;
        std::optional<Tags> longTag;
        std::array<ProductOverride, 4> products;

        [[nodiscard]] bool Empty() const noexcept;
    };

    struct Deck
    {
        std::unordered_map<std::string, PluginEntry> plugins;
    };

    struct ParseResult
    {
        Deck deck;
        std::size_t pluginCount{};
        std::size_t ignoredEntries{};
        std::size_t ignoredFields{};
    };

    struct Rule
    {
        bool requiresPluginNameFallback{ false };
        std::string tag;
        std::vector<Tags> tagRepresentations;
        Forms includeForms;
        Forms excludeForms;
        bool tagEnabled{ true };
        bool skillTagsEnabled{ true };
    };

    struct ResolveResult
    {
        std::unordered_map<std::string, Rule> rules;
        std::size_t pluginCount{};
    };

    [[nodiscard]] ParseResult Parse(std::string_view source, ParseMode mode);
    void Merge(Deck& destination, Deck source);
    [[nodiscard]] ResolveResult Resolve(const Deck& deck, Product product);
}
