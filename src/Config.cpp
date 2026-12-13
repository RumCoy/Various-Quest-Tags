#include "Config.h"

#include <SKSE/SKSE.h>

#include <algorithm>
#include <cctype>
#include <exception>
#include <memory>
#include <string>
#include <utility>

namespace
{
    [[nodiscard]] std::string Lower(std::string value)
    {
        std::transform(value.begin(), value.end(), value.begin(),
            [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
        return value;
    }
}

namespace VariousQuestTags
{
    bool Rule::Allows(std::uint32_t localFormID, bool lightFormID) const
    {
        const auto mask = lightFormID ? 0x00000FFFu : 0x00FFFFFFu;
        const auto matches = [localFormID, mask](const auto& forms) {
            if (forms.contains(localFormID)) return true;
            for (const auto configuredFormID : forms) {
                if ((configuredFormID & mask) == localFormID) return true;
            }
            return false;
        };
        if (matches(excludeForms)) return false;
        return includeForms.empty() || matches(includeForms);
    }

    Config& Config::GetSingleton()
    {
        static Config instance;
        return instance;
    }

    void Config::Reset()
    {
        enabled_ = true;
        pluginNameFallbackEnabled_ = false;
        immersiveMode_ = false;
        officialContentTagsEnabled_ = false;
        tagWrapperStyle_ = VariousTagText::Style::kParentheses;
        tagPosition_ = VariousTagText::Position::kEnd;

        userEnabledOverride_.reset();
        userPluginNameFallbackEnabledOverride_.reset();
        userImmersiveModeOverride_.reset();
        userOfficialContentTagsEnabledOverride_.reset();
        userTagWrapperStyleOverride_.reset();
        userTagPositionOverride_.reset();

        cachedEnabledOverride_.reset();
        cachedPluginNameFallbackEnabledOverride_.reset();
        cachedImmersiveModeOverride_.reset();
        cachedOfficialContentTagsEnabledOverride_.reset();
        cachedTagWrapperStyleOverride_.reset();
        cachedTagPositionOverride_.reset();

        tagDeck_.plugins.clear();
        officialPlugins_.clear();
        rules_.clear();
    }

    bool Config::Load(std::string_view embeddedTagDeck,
        std::string_view embeddedOfficialTagDeck,
        const std::filesystem::path& userConfigPath,
        const std::filesystem::path& tempCachePath,
        bool isExternal)
    {
        Reset();
        userConfigPath_ = userConfigPath;
        tempCachePath_ = tempCachePath;
        if (!LoadTagDeck(embeddedTagDeck, isExternal)) return false;
        if (!LoadOfficialTagDeck(embeddedOfficialTagDeck, isExternal)) return false;
        const auto dynamicCount = LoadTagDeckDynamicFiles(userConfigPath_.parent_path());
        ResolveTagDeck();

        const bool loadedTempCache = LoadTempCache(tempCachePath_);
        const bool loadedUser = LoadTomlUserFile(userConfigPath_);
        if (loadedUser && !SyncUserGeneralSettingsToTempCache()) {
            SKSE::log::debug("Temp cache sync failed: {}", tempCachePath_.string());
        }

        SKSE::log::debug(
            "Config: rules={} enabled={} fallback={} immersive={} official={} wrapper={} position={} user={} tempCache={} tagDeckOverlays={}",
            rules_.size(), enabled_, pluginNameFallbackEnabled_, immersiveMode_,
            officialContentTagsEnabled_, VariousTagText::StyleName(tagWrapperStyle_),
            VariousTagText::PositionName(tagPosition_), loadedUser, loadedTempCache, dynamicCount);
        return true;
    }

    bool Config::LoadOfficialTagDeck(std::string_view source, bool isExternal)
    {
        try {
            auto parsed = VxTTagDeck::Parse(source, VxTTagDeck::ParseMode::kCanonical);
            officialPlugins_.reserve(parsed.deck.plugins.size());
            for (auto& [pluginName, entry] : parsed.deck.plugins) {
                officialPlugins_.insert(pluginName);
                tagDeck_.plugins.insert_or_assign(pluginName, std::move(entry));
            }
            SKSE::log::info("Official Tag Deck: plugins={}", officialPlugins_.size());
            return true;
        } catch (const std::exception& error) {
            if (isExternal) {
                SKSE::log::warn("External Official Tag Deck load failed: {}", error.what());
            } else {
                SKSE::log::critical("Embedded Official Tag Deck load failed: {}", error.what());
            }
            return false;
        }
    }

    bool Config::Enabled() const noexcept { return enabled_; }
    bool Config::PluginNameFallbackEnabled() const noexcept { return pluginNameFallbackEnabled_; }
    bool Config::ImmersiveMode() const noexcept { return immersiveMode_; }
    bool Config::OfficialContentTagsEnabled() const noexcept { return officialContentTagsEnabled_; }
    VariousTagText::Style Config::TagWrapperStyle() const noexcept { return tagWrapperStyle_; }
    VariousTagText::Position Config::TagPosition() const noexcept { return tagPosition_; }

    bool Config::ApplyMenuSettings(const MenuSettingsUpdate& update)
    {
        if (update.enabled) enabled_ = *update.enabled;
        if (update.pluginNameFallbackEnabled) pluginNameFallbackEnabled_ = *update.pluginNameFallbackEnabled;
        if (update.immersiveMode) immersiveMode_ = *update.immersiveMode;
        if (update.officialContentTagsEnabled) officialContentTagsEnabled_ = *update.officialContentTagsEnabled;
        if (update.tagWrapperStyle) tagWrapperStyle_ = *update.tagWrapperStyle;
        if (update.tagPosition) tagPosition_ = *update.tagPosition;
        return PersistMenuSettings(update);
    }

    bool Config::PersistMenuSettings(const MenuSettingsUpdate& update)
    {
        bool cacheChanged = false;
        const auto cacheBool = [&cacheChanged](const std::optional<bool>& source, std::optional<bool>& destination) {
            if (!source) return;
            destination = source;
            cacheChanged = true;
        };
        cacheBool(update.enabled, cachedEnabledOverride_);
        cacheBool(update.pluginNameFallbackEnabled, cachedPluginNameFallbackEnabledOverride_);
        cacheBool(update.immersiveMode, cachedImmersiveModeOverride_);
        cacheBool(update.officialContentTagsEnabled, cachedOfficialContentTagsEnabledOverride_);
        if (update.tagWrapperStyle) {
            cachedTagWrapperStyleOverride_ = update.tagWrapperStyle;
            cacheChanged = true;
        }
        if (update.tagPosition) {
            cachedTagPositionOverride_ = update.tagPosition;
            cacheChanged = true;
        }

        bool saved = true;
        if (cacheChanged && !WriteTempCache()) {
            SKSE::log::error("Menu settings cache could not be saved: {}", tempCachePath_.string());
            saved = false;
        }
        if (!UpdateUserConfig(update)) saved = false;
        return saved;
    }

    bool Config::SyncUserGeneralSettingsToTempCache()
    {
        bool changed = false;
        const auto syncBool = [&changed](const std::optional<bool>& source, std::optional<bool>& destination) {
            if (!source || destination == source) return;
            destination = source;
            changed = true;
        };
        syncBool(userEnabledOverride_, cachedEnabledOverride_);
        syncBool(userPluginNameFallbackEnabledOverride_, cachedPluginNameFallbackEnabledOverride_);
        syncBool(userImmersiveModeOverride_, cachedImmersiveModeOverride_);
        syncBool(userOfficialContentTagsEnabledOverride_, cachedOfficialContentTagsEnabledOverride_);
        if (userTagWrapperStyleOverride_ && cachedTagWrapperStyleOverride_ != userTagWrapperStyleOverride_) {
            cachedTagWrapperStyleOverride_ = userTagWrapperStyleOverride_;
            changed = true;
        }
        if (userTagPositionOverride_ && cachedTagPositionOverride_ != userTagPositionOverride_) {
            cachedTagPositionOverride_ = userTagPositionOverride_;
            changed = true;
        }
        return !changed || WriteTempCache();
    }

    bool Config::IsOfficialPlugin(std::string_view pluginName) const
    {
        return officialPlugins_.contains(Lower(std::string(pluginName)));
    }

    const Rule* Config::FindRule(std::string_view pluginName) const
    {
        const auto found = rules_.find(Lower(std::string(pluginName)));
        return found == rules_.end() ? nullptr : std::addressof(found->second);
    }
}
