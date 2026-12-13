#pragma once

#include <string>
#include <string_view>

namespace RE
{
    class TESQuest;
}

namespace VariousQuestTags::QuestProcessor
{
    [[nodiscard]] bool HasObjectives(const RE::TESQuest* quest);
    [[nodiscard]] std::string TagForQuest(const RE::TESQuest* quest);
    void Refresh(std::string_view reason);
    void QueueRefresh(std::string_view reason);
}
