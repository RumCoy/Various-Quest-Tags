#include "Menu.h"

#include "Config.h"
#include "QuestProcessor.h"

#include <RE/Skyrim.h>
#include <SKSE/SKSE.h>
#include <SKSEMenuFramework.h>

#include <array>
#include <cstddef>
#include <utility>

using namespace std::literals;

namespace VariousQuestTags::Menu
{
    namespace
    {
        constexpr std::array<VariousTagText::Style, 3> kWrapperStyles{
            VariousTagText::Style::kParentheses,
            VariousTagText::Style::kBrackets,
            VariousTagText::Style::kBraces
        };
        constexpr std::array<VariousTagText::Position, 2> kTagPositions{
            VariousTagText::Position::kEnd,
            VariousTagText::Position::kStart
        };

        struct MenuSettings
        {
            bool enabled{};
            bool immersiveMode{};
            bool pluginNameFallbackEnabled{};
            bool officialContentTagsEnabled{};
            VariousTagText::Style tagWrapperStyle{ VariousTagText::Style::kParentheses };
            VariousTagText::Position tagPosition{ VariousTagText::Position::kEnd };
        };

        [[nodiscard]] int WrapperStyleIndex(VariousTagText::Style style) noexcept
        {
            for (std::size_t index = 0; index < kWrapperStyles.size(); ++index) {
                if (kWrapperStyles[index] == style) return static_cast<int>(index);
            }
            return 0;
        }

        [[nodiscard]] int TagPositionIndex(VariousTagText::Position position) noexcept
        {
            return position == VariousTagText::Position::kEnd ? 0 : 1;
        }

        [[nodiscard]] bool IsAvailable()
        {
            return SKSEMenuFramework::IsInstalled() &&
                   SKSEMenuFramework::GetMenuFrameworkVersion() > 0.0F;
        }

        void QueueSettingsUpdate(MenuSettingsUpdate update)
        {
            auto* taskInterface = SKSE::GetTaskInterface();
            if (!taskInterface) {
                SKSE::log::error("Settings change could not be applied: SKSE task interface unavailable");
                return;
            }

            taskInterface->AddTask([update = std::move(update)]() {
                auto& config = Config::GetSingleton();
                (void)config.ApplyMenuSettings(update);
                QuestProcessor::Refresh("menu-settings"sv);
            });
        }

        void __stdcall RenderSettings()
        {
            static MenuSettings settings;
            static bool initialized = false;
            if (!initialized) {
                const auto& config = Config::GetSingleton();
                settings.enabled = config.Enabled();
                settings.immersiveMode = config.ImmersiveMode();
                settings.pluginNameFallbackEnabled = config.PluginNameFallbackEnabled();
                settings.officialContentTagsEnabled = config.OfficialContentTagsEnabled();
                settings.tagWrapperStyle = config.TagWrapperStyle();
                settings.tagPosition = config.TagPosition();
                initialized = true;
            }

            MenuSettingsUpdate update;
            if (ImGuiMCP::Checkbox("Enable Various Quest Tags", &settings.enabled)) {
                update.enabled = settings.enabled;
            }

            if (ImGuiMCP::Checkbox(
                    "Enable \"immersive\" mode (more aggressive auto-hide feature)",
                    &settings.immersiveMode)) {
                update.immersiveMode = settings.immersiveMode;
            }
            if (ImGuiMCP::IsItemHovered(0)) {
                ImGuiMCP::SetTooltip(
                    "DEFAULT: OFF\n"
                    "> Hides plugin tags when their tag name appears anywhere in the quest title, rather than only when already present as a tag");
            }

            if (ImGuiMCP::Checkbox(
                    "Allow plugin-filename fallback tags",
                    &settings.pluginNameFallbackEnabled)) {
                update.pluginNameFallbackEnabled = settings.pluginNameFallbackEnabled;
            }
            if (ImGuiMCP::IsItemHovered(0)) {
                ImGuiMCP::SetTooltip(
                    "DEFAULT: OFF\n"
                    "> Uses plugin filename as tag for unconfigured plugins");
            }

            if (ImGuiMCP::Checkbox(
                    "Allow tags for Official (vanilla/CC) content",
                    &settings.officialContentTagsEnabled)) {
                update.officialContentTagsEnabled = settings.officialContentTagsEnabled;
            }
            if (ImGuiMCP::IsItemHovered(0)) {
                ImGuiMCP::SetTooltip(
                    "DEFAULT: OFF\n"
                    "> Allows tags such as (Fishing) or (Skyrim)");
            }

            int wrapperStyle = WrapperStyleIndex(settings.tagWrapperStyle);
            const char* wrapperStyleNames[] = {
                "Parentheses ( )",
                "Brackets [ ]",
                "Braces { }"
            };
            if (ImGuiMCP::Combo(
                    "Tag wrapper", &wrapperStyle, wrapperStyleNames,
                    static_cast<int>(kWrapperStyles.size()))) {
                settings.tagWrapperStyle = kWrapperStyles[static_cast<std::size_t>(wrapperStyle)];
                update.tagWrapperStyle = settings.tagWrapperStyle;
            }
            if (ImGuiMCP::IsItemHovered(0)) {
                ImGuiMCP::SetTooltip(
                    "DEFAULT: PARENTHESES");
            }

            int tagPosition = TagPositionIndex(settings.tagPosition);
            const char* tagPositionNames[] = { "End", "Start" };
            if (ImGuiMCP::Combo(
                    "Tag position", &tagPosition, tagPositionNames,
                    static_cast<int>(kTagPositions.size()))) {
                settings.tagPosition = kTagPositions[static_cast<std::size_t>(tagPosition)];
                update.tagPosition = settings.tagPosition;
            }
            if (ImGuiMCP::IsItemHovered(0)) {
                ImGuiMCP::SetTooltip(
                    "DEFAULT: END\n"
                    "> Positions/places tags before or after text");
            }

            if (update.enabled.has_value() || update.immersiveMode.has_value() ||
                update.pluginNameFallbackEnabled.has_value() ||
                update.officialContentTagsEnabled.has_value() ||
                update.tagWrapperStyle.has_value() || update.tagPosition.has_value()) {
                QueueSettingsUpdate(std::move(update));
            }
        }
    }

    void Register()
    {
        static bool registered = false;
        if (registered) return;

        if (!IsAvailable()) {
            SKSE::log::info("SKSE Menu Framework not detected; in-game settings menu unavailable");
            return;
        }

        SKSE::log::info(
            "SKSE Menu Framework: {}",
            SKSEMenuFramework::GetMenuFrameworkVersion());
        SKSEMenuFramework::SetSection("Various x Tags");
        SKSEMenuFramework::AddSectionItem("Quests", RenderSettings);
        registered = true;
    }
}
