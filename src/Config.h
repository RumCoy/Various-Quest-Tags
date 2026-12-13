#pragma once

#include "TagDeck.h"
#include "TagText.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>

namespace VariousQuestTags
{
    struct MenuSettingsUpdate
    {
        std::optional<bool> enabled;
        std::optional<bool> pluginNameFallbackEnabled;
        std::optional<bool> immersiveMode;
        std::optional<bool> officialContentTagsEnabled;
        std::optional<VariousTagText::Style> tagWrapperStyle;
        std::optional<VariousTagText::Position> tagPosition;
    };

    struct Rule
    {
        bool requiresPluginNameFallback{ false };
        std::string tag;
        std::unordered_set<std::uint32_t> includeForms;
        std::unordered_set<std::uint32_t> excludeForms;
        bool tagEnabled{ true };

        [[nodiscard]] bool Allows(std::uint32_t localFormID, bool lightFormID) const;
    };

    class Config
    {
    public:
        static Config& GetSingleton();

        bool Load(std::string_view embeddedTagDeck,
            std::string_view embeddedOfficialTagDeck,
            const std::filesystem::path& userConfigPath,
            const std::filesystem::path& tempCachePath,
            bool isExternal = false);

        [[nodiscard]] bool Enabled() const noexcept;
        [[nodiscard]] bool PluginNameFallbackEnabled() const noexcept;
        [[nodiscard]] bool ImmersiveMode() const noexcept;
        [[nodiscard]] bool OfficialContentTagsEnabled() const noexcept;
        [[nodiscard]] VariousTagText::Style TagWrapperStyle() const noexcept;
        [[nodiscard]] VariousTagText::Position TagPosition() const noexcept;
        [[nodiscard]] bool ApplyMenuSettings(const MenuSettingsUpdate& update);
        [[nodiscard]] bool IsOfficialPlugin(std::string_view pluginName) const;
        [[nodiscard]] const Rule* FindRule(std::string_view pluginName) const;

    private:
        void Reset();
        bool LoadTagDeck(std::string_view source, bool isExternal);
        bool LoadOfficialTagDeck(std::string_view source, bool isExternal);
        std::size_t LoadTagDeckDynamicFiles(const std::filesystem::path& directory);
        void ResolveTagDeck();
        bool LoadTempCache(const std::filesystem::path& path);
        bool LoadTomlUserFile(const std::filesystem::path& path);
        bool LoadToml(std::string_view source, std::string sourceName);

        [[nodiscard]] bool PersistMenuSettings(const MenuSettingsUpdate& update);
        [[nodiscard]] bool SyncUserGeneralSettingsToTempCache();
        [[nodiscard]] bool WriteTempCache() const;
        [[nodiscard]] bool UpdateUserConfig(const MenuSettingsUpdate& update) const;

        bool enabled_{ true };
        bool pluginNameFallbackEnabled_{ false };
        bool immersiveMode_{ false };
        bool officialContentTagsEnabled_{ false };
        VariousTagText::Style tagWrapperStyle_{ VariousTagText::Style::kParentheses };
        VariousTagText::Position tagPosition_{ VariousTagText::Position::kEnd };

        std::optional<bool> userEnabledOverride_;
        std::optional<bool> userPluginNameFallbackEnabledOverride_;
        std::optional<bool> userImmersiveModeOverride_;
        std::optional<bool> userOfficialContentTagsEnabledOverride_;
        std::optional<VariousTagText::Style> userTagWrapperStyleOverride_;
        std::optional<VariousTagText::Position> userTagPositionOverride_;

        std::optional<bool> cachedEnabledOverride_;
        std::optional<bool> cachedPluginNameFallbackEnabledOverride_;
        std::optional<bool> cachedImmersiveModeOverride_;
        std::optional<bool> cachedOfficialContentTagsEnabledOverride_;
        std::optional<VariousTagText::Style> cachedTagWrapperStyleOverride_;
        std::optional<VariousTagText::Position> cachedTagPositionOverride_;

        std::filesystem::path userConfigPath_;
        std::filesystem::path tempCachePath_;
        VxTTagDeck::Deck tagDeck_;
        std::unordered_set<std::string> officialPlugins_;
        std::unordered_map<std::string, Rule> rules_;
    };
}
