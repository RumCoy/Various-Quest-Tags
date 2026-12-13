#include "JournalMenuHook.h"

#include "Config.h"
#include "QuestProcessor.h"
#include "TagText.h"

#include <SKSE/SKSE.h>
#include <SKSE/Translation.h>

#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <utility>

using namespace std::literals;

namespace
{
    constexpr char kTitleListPath[] =
        "_root.QuestJournalFader.Menu_mc.QuestsFader.Page_mc.TitleList";
    constexpr std::string_view kMiscellaneousTitle = "$MISCELLANEOUS"sv;
    constexpr std::uint8_t kRefreshFrames = 4;

    [[nodiscard]] bool FindVanillaMiscObjectives(RE::JournalMenu* menu, RE::GFxValue& objectives)
    {
        RE::GFxValue titleList;
        if (!menu->uiMovie->GetVariable(&titleList, kTitleListPath) ||
            !titleList.IsObject() || !titleList.HasMember("entryList")) {
            return false;
        }

        RE::GFxValue entryList;
        if (!titleList.GetMember("entryList", &entryList) || !entryList.IsArray()) {
            return false;
        }

        for (std::uint32_t entryIndex = 0; entryIndex < entryList.GetArraySize(); ++entryIndex) {
            RE::GFxValue entry;
            if (!entryList.GetElement(entryIndex, &entry) ||
                !entry.IsObject() || !entry.HasMember("text")) {
                continue;
            }

            RE::GFxValue entryText;
            if (!entry.GetMember("text", &entryText) || !entryText.IsString() ||
                std::string_view(entryText.GetString()) != kMiscellaneousTitle ||
                !entry.HasMember("objectives")) {
                continue;
            }

            if (!entry.GetMember("objectives", &objectives) || !objectives.IsArray()) {
                return false;
            }

            return true;
        }
        return false;
    }

    [[nodiscard]] std::string VisibleText(std::string text)
    {
        if (!text.empty() && text.front() == '$') {
            std::string translated;
            if (!SKSE::Translation::Translate(text, translated) || translated.empty()) {
                return {};
            }
            text = std::move(translated);
        }

        while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back()))) {
            text.pop_back();
        }
        return text;
    }
}

namespace VariousQuestTags
{
    void JournalMenuHook::Install()
    {
        if (installed_) {
            return;
        }

        REL::Relocation<std::uintptr_t> vtable{ RE::VTABLE_JournalMenu[0] };
        originalProcessMessage_ = vtable.write_vfunc(0x4, &JournalMenuHook::ProcessMessageHook);
        originalAdvanceMovie_ = vtable.write_vfunc(0x5, &JournalMenuHook::AdvanceMovieHook);
        installed_ = true;
        SKSE::log::debug("JournalMenu hook installed");
    }

    RE::UI_MESSAGE_RESULTS JournalMenuHook::ProcessMessageHook(RE::UIMessage& message)
    {
        const auto result = originalProcessMessage_(this, message);

        if (message.type == RE::UI_MESSAGE_TYPE::kHide ||
            message.type == RE::UI_MESSAGE_TYPE::kForceHide) {
            refreshFrames_ = 0;
            return result;
        }

        ApplyMiscTags(this);
        if (message.type == RE::UI_MESSAGE_TYPE::kShow) {
            refreshFrames_ = kRefreshFrames;
        }
        return result;
    }

    void JournalMenuHook::AdvanceMovieHook(float interval, std::uint32_t currentTime)
    {
        if (refreshFrames_ > 0) {
            ApplyMiscTags(this);
        }

        originalAdvanceMovie_(this, interval, currentTime);

        if (refreshFrames_ > 0) {
            ApplyMiscTags(this);
            --refreshFrames_;
        }
    }

    void JournalMenuHook::ApplyMiscTags(RE::JournalMenu* menu)
    {
        if (!menu || !menu->uiMovie) {
            return;
        }

        RE::GFxValue objectives;
        if (!FindVanillaMiscObjectives(menu, objectives)) {
            // This is for Quest Journal Overhaul - Entire Journal Redesigned by lecdabster (as I last inspected it, on 2026-Dec-13) compatibility.
            if (!menu->uiMovie->GetVariable(&objectives,
                    "_root.QuestJournalFader.Menu_mc.QuestsFader.Page_mc.MiscQuest.objectives") ||
                !objectives.IsArray()) {
                return;
            }
        }

        const auto& config = Config::GetSingleton();
        const auto redundancyMode = config.ImmersiveMode() ?
            VariousTagText::RedundancyMode::kAnyOccurrence :
            VariousTagText::RedundancyMode::kStructured;
        const auto tagWrapperStyle = config.TagWrapperStyle();
        const auto tagPosition = config.TagPosition();

        std::size_t changed = 0;
        for (std::uint32_t objectiveIndex = 0;
             objectiveIndex < objectives.GetArraySize();
             ++objectiveIndex) {
            RE::GFxValue objective;
            if (!objectives.GetElement(objectiveIndex, &objective) ||
                !objective.IsObject() || !objective.HasMember("text") || !objective.HasMember("formID")) {
                continue;
            }

            RE::GFxValue formIDValue;
            RE::GFxValue textValue;
            if (!objective.GetMember("formID", &formIDValue) || !formIDValue.IsNumber() ||
                !objective.GetMember("text", &textValue) || !textValue.IsString()) {
                continue;
            }

            const auto formIDNumber = formIDValue.GetNumber();
            if (!std::isfinite(formIDNumber) || formIDNumber < 0 ||
                formIDNumber > (std::numeric_limits<RE::FormID>::max)() ||
                std::trunc(formIDNumber) != formIDNumber) {
                continue;
            }

            const auto formID = static_cast<RE::FormID>(formIDNumber);
            auto* quest = RE::TESForm::LookupByID<RE::TESQuest>(formID);
            if (!quest || quest->GetType() != RE::QUEST_DATA::Type::kMiscellaneous) {
                continue;
            }

            const auto tag = QuestProcessor::TagForQuest(quest);
            if (tag.empty()) {
                continue;
            }

            auto visibleText = VisibleText(textValue.GetString());
            if (visibleText.empty()) {
                continue;
            }

            const auto renderedTag = VariousTagText::RenderMissingTags(
                visibleText,
                tag,
                tagWrapperStyle,
                redundancyMode);
            if (renderedTag.empty()) {
                continue;
            }

            visibleText = VariousTagText::PlaceRenderedTags(
                visibleText,
                renderedTag,
                tagPosition);

            RE::GFxValue output;
            menu->uiMovie->CreateString(&output, visibleText.c_str());
            if (objective.SetMember("text", output)) {
                ++changed;
            }
        }


        if (changed > 0) {
            SKSE::log::debug("Misc journal: tagged={}", changed);
        }
    }
}
