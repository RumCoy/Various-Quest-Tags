#pragma once

#include <RE/Skyrim.h>

#include <cstdint>

namespace VariousQuestTags
{
    class JournalMenuHook final : public RE::JournalMenu
    {
    public:
        static void Install();

    private:
        RE::UI_MESSAGE_RESULTS ProcessMessageHook(RE::UIMessage& message);
        void AdvanceMovieHook(float interval, std::uint32_t currentTime);
        static void ApplyMiscTags(RE::JournalMenu* menu);

        static inline bool installed_{};
        static inline std::uint8_t refreshFrames_{};
        static inline REL::Relocation<decltype(&RE::JournalMenu::ProcessMessage)> originalProcessMessage_;
        static inline REL::Relocation<decltype(&RE::JournalMenu::AdvanceMovie)> originalAdvanceMovie_;
    };
}
