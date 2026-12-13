#pragma once

#include <string_view>

namespace VariousQuestTags::EmbeddedData
{
    [[nodiscard]] std::string_view GetTagDeck() noexcept;
    [[nodiscard]] std::string_view GetOfficialTagDeck() noexcept;
}
