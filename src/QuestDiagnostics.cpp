#include "QuestDiagnostics.h"

#include "Config.h"
#include "FormOrigin.h"
#include "OfficialPlugins.h"
#include "QuestProcessor.h"
#include "TagText.h"

#include <RE/Skyrim.h>
#include <SKSE/SKSE.h>
#include <SKSE/Translation.h>

#include <cctype>
#include <cstddef>
#include <format>
#include <fstream>
#include <string>
#include <string_view>
#include <utility>

using namespace std::literals;

namespace
{
    struct MiscOutput
    {
        std::string source;
        std::string output;
        std::string_view status;
    };

    [[nodiscard]] std::string Escape(std::string_view text)
    {
        std::string escaped;
        escaped.reserve(text.size());
        for (const char character : text) {
            switch (character) {
            case '\\':
                escaped.append("\\\\");
                break;
            case '\t':
                escaped.append("\\t");
                break;
            case '\r':
                escaped.append("\\r");
                break;
            case '\n':
                escaped.append("\\n");
                break;
            default:
                escaped.push_back(character);
                break;
            }
        }
        return escaped;
    }

    [[nodiscard]] std::string VisibleText(std::string text, bool& translated)
    {
        translated = false;
        if (!text.empty() && text.front() == '$') {
            std::string resolved;
            if (!SKSE::Translation::Translate(text, resolved) || resolved.empty()) {
                return {};
            }
            text = std::move(resolved);
            translated = true;
        }

        while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back()))) {
            text.pop_back();
        }
        return text;
    }

    [[nodiscard]] MiscOutput RenderMiscOutput(
        std::string source,
        std::string_view tag,
        VariousTagText::RedundancyMode redundancyMode)
    {
        bool translated = false;
        auto visible = VisibleText(source, translated);
        if (visible.empty()) {
            if (!source.empty() && source.front() == '$') {
                return { std::move(source), {}, "translation-unresolved"sv };
            }
            return { std::move(source), {}, "blank"sv };
        }

        if (tag.empty()) {
            return { std::move(source), std::move(visible), "no-tag"sv };
        }

        const auto renderedTag = VariousTagText::RenderMissingTags(
            visible,
            tag,
            VariousTagText::Style::kParentheses,
            redundancyMode);
        if (renderedTag.empty()) {
            return { std::move(source), std::move(visible), "redundant"sv };
        }

        visible.push_back(' ');
        visible.append(renderedTag);
        return { std::move(source), std::move(visible), translated ? "tagged-translated"sv : "tagged"sv };
    }
}

namespace VariousQuestTags::QuestDiagnostics
{
    void Write()
    {
        const auto logDirectory = SKSE::log::log_directory();
        if (!logDirectory) {
            SKSE::log::warn("Diagnostics: log directory unavailable");
            return;
        }

        const auto path = *logDirectory / "VQT-diagnostics.log";
        std::ofstream output(path, std::ios::trunc);
        if (!output) {
            SKSE::log::warn("Diagnostics: open failed: {}", path.string());
            return;
        }

        auto* dataHandler = RE::TESDataHandler::GetSingleton();
        if (!dataHandler) {
            SKSE::log::warn("Diagnostics: TESDataHandler unavailable");
            return;
        }

        const auto& config = Config::GetSingleton();
        const auto redundancyMode = config.ImmersiveMode() ?
            VariousTagText::RedundancyMode::kAnyOccurrence :
            VariousTagText::RedundancyMode::kStructured;

        output << "# build_sha\t" << VQT_GIT_SHA << '\n';
        output << "# immersive_mode\t" << (config.ImmersiveMode() ? "true" : "false") << '\n';
        output << "# scope\tnon-official-objective-quests\n";
        output << "kind\tform_id\tobjective_index\torigin\twinner\ttag\tstatus\tquest_name\tsource_text\toutput_text\n";

        std::size_t quests = 0;
        std::size_t skippedNoObjectives = 0;
        std::size_t normalRows = 0;
        std::size_t miscQuests = 0;
        std::size_t miscRows = 0;
        std::size_t taggedMiscRows = 0;
        std::size_t redundantMiscRows = 0;
        std::size_t unresolvedMiscRows = 0;

        for (auto* quest : dataHandler->GetFormArray<RE::TESQuest>()) {
            if (!quest) {
                continue;
            }

            const auto provenance = FormOrigin::Resolve(quest);
            if (!provenance || provenance->origin.filename.empty() ||
                VariousOfficialPlugins::Contains(provenance->origin.filename)) {
                continue;
            }

            if (!QuestProcessor::HasObjectives(quest)) {
                ++skippedNoObjectives;
                continue;
            }

            ++quests;
            const auto tag = QuestProcessor::TagForQuest(quest);
            const std::string questName = quest->GetName() ? quest->GetName() : "";
            const auto formID = std::format("{:08X}", quest->GetFormID());

            if (quest->GetType() != RE::QUEST_DATA::Type::kMiscellaneous) {
                std::string_view status = "runtime-output"sv;
                if (questName.empty()) {
                    status = "blank-name"sv;
                } else if (tag.empty()) {
                    status = "no-tag"sv;
                } else if (questName.front() == '$') {
                    status = "translation-unresolved"sv;
                }

                output << "NORMAL\t" << formID << "\t-\t"
                       << Escape(provenance->origin.filename) << '\t'
                       << Escape(provenance->winner.filename) << '\t'
                       << Escape(tag) << '\t'
                       << status << '\t'
                       << Escape(questName) << "\t\t"
                       << Escape(questName) << '\n';
                ++normalRows;
                continue;
            }

            ++miscQuests;
            for (auto* objective : quest->objectives) {
                if (!objective) {
                    continue;
                }

                const std::string source = objective->displayText.c_str();
                if (source.empty()) {
                    continue;
                }

                const auto rendered = RenderMiscOutput(source, tag, redundancyMode);
                if (rendered.status == "tagged"sv || rendered.status == "tagged-translated"sv) {
                    ++taggedMiscRows;
                } else if (rendered.status == "redundant"sv) {
                    ++redundantMiscRows;
                } else if (rendered.status == "translation-unresolved"sv) {
                    ++unresolvedMiscRows;
                }

                output << "MISC\t" << formID << '\t' << objective->index << '\t'
                       << Escape(provenance->origin.filename) << '\t'
                       << Escape(provenance->winner.filename) << '\t'
                       << Escape(tag) << '\t'
                       << rendered.status << '\t'
                       << Escape(questName) << '\t'
                       << Escape(rendered.source) << '\t'
                       << Escape(rendered.output) << '\n';
                ++miscRows;
            }
        }

        output.flush();
        SKSE::log::info(
            "Diagnostics: quests={} skippedNoObjectives={} normalRows={} miscQuests={} miscRows={} taggedMisc={} redundantMisc={} unresolvedMisc={} file={}",
            quests,
            skippedNoObjectives,
            normalRows,
            miscQuests,
            miscRows,
            taggedMiscRows,
            redundantMiscRows,
            unresolvedMiscRows,
            path.string());
    }
}
