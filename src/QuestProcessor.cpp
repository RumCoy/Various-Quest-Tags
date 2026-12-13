#include "QuestProcessor.h"

#include "Config.h"
#include "FormOrigin.h"
#include "TagText.h"

#include <SKSE/SKSE.h>
#include <SKSE/Translation.h>

#include <cctype>
#include <cstddef>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>

using namespace std::literals;

namespace
{
    struct NameState
    {
        std::string baseName;
        std::string appliedName;
        std::string appliedDecoration;
        VariousTagText::Position appliedPosition{ VariousTagText::Position::kEnd };
    };

    enum class TagSource
    {
        kUnattributed,
        kOfficialOrigin,
        kConfigPass,
        kExplicitRule,
        kPluginFallback
    };

    struct TagResolution
    {
        TagSource source{ TagSource::kUnattributed };
        std::string tag;
    };

    std::unordered_map<RE::TESQuest*, NameState> nameStates;

    [[nodiscard]] std::string MakeFallbackTag(std::string_view filename)
    {
        if (filename.empty()) {
            return {};
        }
        const auto extension = filename.find_last_of('.');
        const auto basename = filename.substr(0, extension);
        return basename.empty() ? std::string{} : std::string{ basename };
    }

    [[nodiscard]] std::string_view TagSourceName(TagSource source)
    {
        switch (source) {
        case TagSource::kUnattributed:
            return "unattributed"sv;
        case TagSource::kOfficialOrigin:
            return "official-origin"sv;
        case TagSource::kConfigPass:
            return "rule-pass"sv;
        case TagSource::kExplicitRule:
            return "configured-tag"sv;
        case TagSource::kPluginFallback:
            return "plugin-fallback"sv;
        }
        return "unknown"sv;
    }

    [[nodiscard]] TagResolution ResolveTag(
        const VariousQuestTags::FormOrigin::Provenance& provenance,
        const VariousQuestTags::Config& config)
    {
        const auto& origin = provenance.origin;
        if (origin.filename.empty()) {
            return { TagSource::kUnattributed, {} };
        }

        const auto* rule = config.FindRule(origin.filename);
        const bool ruleApplies = rule &&
            rule->Allows(origin.localFormID, origin.localFormIDIsLight);
        if (ruleApplies && !rule->tagEnabled) {
            return { TagSource::kConfigPass, {} };
        }

        const bool official = config.IsOfficialPlugin(origin.filename);
        if (official && !config.OfficialContentTagsEnabled()) {
            return { TagSource::kOfficialOrigin, {} };
        }
        if (ruleApplies && !rule->tag.empty() &&
            (!rule->requiresPluginNameFallback || config.PluginNameFallbackEnabled())) {
            return { TagSource::kExplicitRule, rule->tag };
        }
        if (official) {
            return { TagSource::kOfficialOrigin, {} };
        }
        if (!config.PluginNameFallbackEnabled() || (rule && !ruleApplies)) {
            return { TagSource::kConfigPass, {} };
        }
        return { TagSource::kPluginFallback, MakeFallbackTag(origin.filename) };
    }

    std::string StripOwnedDecoration(
        std::string current,
        std::string_view decoration,
        VariousTagText::Position position)
    {
        if (decoration.empty()) {
            return current;
        }
        if (position == VariousTagText::Position::kStart) {
            if (current.starts_with(decoration)) {
                current.erase(0, decoration.size());
            }
        } else if (current.ends_with(decoration)) {
            current.resize(current.size() - decoration.size());
        }
        return current;
    }

    std::string MakeDecoration(
        std::string_view text,
        std::string_view renderedTags,
        VariousTagText::Position position)
    {
        if (renderedTags.empty()) {
            return {};
        }
        std::string decoration;
        decoration.reserve(renderedTags.size() + 1);
        if (position == VariousTagText::Position::kStart) {
            decoration.append(renderedTags);
            if (!text.empty() && !std::isspace(static_cast<unsigned char>(text.front()))) {
                decoration.push_back(' ');
            }
        } else {
            if (!text.empty() && !std::isspace(static_cast<unsigned char>(text.back()))) {
                decoration.push_back(' ');
            }
            decoration.append(renderedTags);
        }
        return decoration;
    }

    bool RestoreBaseName(RE::TESQuest* quest, NameState& state)
    {
        if (!quest) {
            return false;
        }

        const char* currentName = quest->GetName();
        const bool changed = !currentName || state.baseName != currentName;
        if (changed) {
            quest->SetFullName(state.baseName.c_str());
        }
        state.appliedName = state.baseName;
        state.appliedDecoration.clear();
        return changed;
    }
}

namespace VariousQuestTags::QuestProcessor
{
    bool HasObjectives(const RE::TESQuest* quest)
    {
        return quest && !quest->objectives.empty();
    }

    std::string TagForQuest(const RE::TESQuest* quest)
    {
        if (!quest || !HasObjectives(quest)) {
            return {};
        }

        const auto& config = Config::GetSingleton();
        if (!config.Enabled()) {
            return {};
        }

        const auto provenance = FormOrigin::Resolve(quest);
        if (!provenance) {
            return {};
        }
        return ResolveTag(*provenance, config).tag;
    }

    void Refresh(std::string_view reason)
    {
        auto* dataHandler = RE::TESDataHandler::GetSingleton();
        if (!dataHandler) {
            SKSE::log::critical("Quest refresh skipped ({}): TESDataHandler unavailable", reason);
            return;
        }

        const auto& config = Config::GetSingleton();
        const auto redundancyMode = config.ImmersiveMode() ?
            VariousTagText::RedundancyMode::kAnyOccurrence :
            VariousTagText::RedundancyMode::kStructured;
        const auto tagWrapperStyle = config.TagWrapperStyle();
        const auto tagPosition = config.TagPosition();

        std::size_t inspected = 0;
        std::size_t noObjectives = 0;
        std::size_t named = 0;
        std::size_t changed = 0;
        std::size_t externalRewrites = 0;
        std::size_t restored = 0;
        std::size_t official = 0;
        std::size_t nonOfficial = 0;
        std::size_t winnerDivergence = 0;
        std::size_t localizedResolved = 0;
        std::size_t localizedFailed = 0;
        std::size_t taggedByRule = 0;
        std::size_t taggedByFallback = 0;
        std::size_t redundantSuppressed = 0;
        std::size_t passedOfficial = 0;
        std::size_t passedConfig = 0;
        std::size_t passedUnattributed = 0;

        for (auto* quest : dataHandler->GetFormArray<RE::TESQuest>()) {
            if (!quest) {
                continue;
            }
            ++inspected;

            if (!HasObjectives(quest)) {
                ++noObjectives;
                continue;
            }

            const char* currentNameRaw = quest->GetName();
            if (!currentNameRaw || currentNameRaw[0] == '\0') {
                continue;
            }
            ++named;

            std::string currentName{ currentNameRaw };
            auto [entry, inserted] = nameStates.try_emplace(
                quest, NameState{ currentName, currentName, {}, VariousTagText::Position::kEnd });
            auto& state = entry->second;
            const bool externalRewrite = !inserted && currentName != state.appliedName;
            if (externalRewrite) {
                state.baseName = StripOwnedDecoration(
                    std::move(currentName), state.appliedDecoration, state.appliedPosition);
                ++externalRewrites;
            }

            if (quest->GetType() == RE::QUEST_DATA::Type::kMiscellaneous) {
                if (RestoreBaseName(quest, state)) {
                    ++restored;
                    ++changed;
                }
                continue;
            }

            const auto provenance = FormOrigin::Resolve(quest);
            if (!provenance) {
                ++passedUnattributed;
                if (RestoreBaseName(quest, state)) {
                    ++restored;
                    ++changed;
                }
                continue;
            }

            if (externalRewrite) {
                SKSE::log::debug(
                    "[{}] external-rewrite: form={:08X} origin={} winner={} base={}",
                    reason, quest->GetFormID(), provenance->origin.filename,
                    provenance->winner.filename, state.baseName);
            }

            if (config.IsOfficialPlugin(provenance->origin.filename)) {
                ++official;
            } else {
                ++nonOfficial;
            }
            if (provenance->winner.file != provenance->origin.file) {
                ++winnerDivergence;
            }

            if (!config.Enabled()) {
                ++passedConfig;
                if (RestoreBaseName(quest, state)) {
                    ++restored;
                    ++changed;
                }
                continue;
            }

            const auto resolution = ResolveTag(*provenance, config);
            if (resolution.tag.empty()) {
                switch (resolution.source) {
                case TagSource::kOfficialOrigin:
                    ++passedOfficial;
                    break;
                case TagSource::kUnattributed:
                    ++passedUnattributed;
                    break;
                default:
                    ++passedConfig;
                    break;
                }

                if (RestoreBaseName(quest, state)) {
                    ++restored;
                    ++changed;
                }
                continue;
            }

            std::string visibleBase = state.baseName;
            if (visibleBase.starts_with('$')) {
                std::string translated;
                if (!SKSE::Translation::Translate(visibleBase, translated) || translated.empty()) {
                    ++localizedFailed;
                    if (RestoreBaseName(quest, state)) {
                        ++restored;
                        ++changed;
                    }
                    SKSE::log::debug(
                        "[{}] localization-unresolved: form={:08X} key={}",
                        reason, quest->GetFormID(), visibleBase);
                    continue;
                }
                visibleBase = std::move(translated);
                ++localizedResolved;
            }

            while (!visibleBase.empty() &&
                   std::isspace(static_cast<unsigned char>(visibleBase.back()))) {
                visibleBase.pop_back();
            }
            if (visibleBase.empty()) {
                if (RestoreBaseName(quest, state)) {
                    ++restored;
                    ++changed;
                }
                continue;
            }

            const auto renderedTag = VariousTagText::RenderMissingTags(
                visibleBase,
                resolution.tag,
                tagWrapperStyle,
                redundancyMode);
            if (renderedTag.empty()) {
                ++redundantSuppressed;
                if (RestoreBaseName(quest, state)) {
                    ++restored;
                    ++changed;
                }
                SKSE::log::debug(
                    "[{}] redundant: form={:08X} origin={} winner={} basis={} base={}",
                    reason, quest->GetFormID(), provenance->origin.filename,
                    provenance->winner.filename, TagSourceName(resolution.source), state.baseName);
                continue;
            }

            if (resolution.source == TagSource::kExplicitRule) {
                ++taggedByRule;
            } else if (resolution.source == TagSource::kPluginFallback) {
                ++taggedByFallback;
            }

            const auto decoration = MakeDecoration(visibleBase, renderedTag, tagPosition);
            std::string output;
            if (tagPosition == VariousTagText::Position::kStart) {
                output = decoration;
                output.append(visibleBase);
            } else {
                output = visibleBase;
                output.append(decoration);
            }

            const char* currentAfterState = quest->GetName();
            if (currentAfterState && output == currentAfterState) {
                state.appliedName = output;
                state.appliedDecoration = decoration;
                state.appliedPosition = tagPosition;
                continue;
            }

            quest->SetFullName(output.c_str());
            state.appliedName = output;
            state.appliedDecoration = decoration;
            state.appliedPosition = tagPosition;
            ++changed;

            SKSE::log::debug(
                "[{}] tagged: form={:08X} origin={} winner={} basis={} output={}",
                reason, quest->GetFormID(), provenance->origin.filename,
                provenance->winner.filename, TagSourceName(resolution.source), output);
        }

        SKSE::log::debug(
            "[{}] refresh: inspected={} noObjectives={} named={} changed={} restored={} externalRewrites={} official={} nonOfficial={} winnerDivergence={} localizedResolved={} localizedFailed={} taggedByRule={} taggedByFallback={} redundant={} immersive={} passedOfficial={} passedConfig={} passedUnattributed={}",
            reason, inspected, noObjectives, named, changed, restored, externalRewrites, official, nonOfficial,
            winnerDivergence, localizedResolved, localizedFailed, taggedByRule,
            taggedByFallback, redundantSuppressed, config.ImmersiveMode(),
            passedOfficial, passedConfig, passedUnattributed);
    }

    void QueueRefresh(std::string_view reason)
    {
        auto* taskInterface = SKSE::GetTaskInterface();
        if (!taskInterface) {
            SKSE::log::error("Quest refresh not queued ({}): SKSE task interface unavailable", reason);
            return;
        }

        std::string ownedReason{ reason };
        taskInterface->AddTask([ownedReason = std::move(ownedReason)]() {
            Refresh(ownedReason);
        });
    }
}
