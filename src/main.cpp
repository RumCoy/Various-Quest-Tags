#include "Config.h"
#include "EmbeddedData.h"
#include "JournalMenuHook.h"
#include "Menu.h"
#include "QuestProcessor.h"
#include "VxTTagDeckVersion.h"
#include "VxTResource.h"

#ifdef VQT_OUTPUT_DIAGNOSTICS
#include "QuestDiagnostics.h"
#endif

#include <string>
#include <SKSE/SKSE.h>
#include <spdlog/spdlog.h>

using namespace std::literals;

namespace
{
    void LogRuntimeEnvironment(const SKSE::LoadInterface* skse)
    {
        const auto runtimeVersion = skse->RuntimeVersion();
        const auto skseVersion = REL::Version::unpack(skse->SKSEVersion());
        SKSE::log::info(
            "Skyrim runtime: {}.{}.{}",
            runtimeVersion.major(), runtimeVersion.minor(), runtimeVersion.patch());
        SKSE::log::info(
            "SKSE: {}.{}.{}",
            skseVersion.major(), skseVersion.minor(), skseVersion.patch());
    }

    void OnSKSEMessage(SKSE::MessagingInterface::Message* message)
    {
        if (!message) {
            return;
        }

        switch (message->type) {
        case SKSE::MessagingInterface::kDataLoaded: {
            const auto tagDeck = VariousQuestTags::EmbeddedData::GetTagDeck();
            const auto officialTagDeck = VariousQuestTags::EmbeddedData::GetOfficialTagDeck();
            if (tagDeck.empty() || officialTagDeck.empty()) {
                SKSE::log::critical("VQT initialization stopped: embedded Tag Deck data missing");
                return;
            }

            const bool loaded = VxTResource::Load(
                VxTResource::Snapshot{
                    .revision = VXT_TAG_DECK_DATA_REVISION,
                    .tagDeck = std::string(tagDeck),
                    .officialTagDeck = std::string(officialTagDeck)
                },
                [](const VxTResource::Snapshot& snapshot, bool isExternal) {
                    return VariousQuestTags::Config::GetSingleton().Load(
                        snapshot.tagDeck,
                        snapshot.officialTagDeck,
                        "Data/SKSE/Plugins/VariousQuestTags_UserConfig.toml",
                        "Data/SKSE/Plugins/VariousQuestTags_tempCache.toml",
                        isExternal);
                });
            if (!loaded) return;

            VariousQuestTags::JournalMenuHook::Install();
            VariousQuestTags::QuestProcessor::Refresh("data-loaded"sv);
#ifdef VQT_OUTPUT_DIAGNOSTICS
            VariousQuestTags::QuestDiagnostics::Write();
#endif
            VariousQuestTags::QuestProcessor::QueueRefresh("data-loaded-deferred"sv);
            VariousQuestTags::Menu::Register();
            SKSE::log::info("VQT initialized");
            break;
        }
        case SKSE::MessagingInterface::kPostLoadGame:
            VariousQuestTags::QuestProcessor::QueueRefresh("post-load-game"sv);
            break;
        default:
            break;
        }
    }
}

SKSEPluginLoad(const SKSE::LoadInterface* skse)
{
    SKSE::Init(skse);
    spdlog::set_pattern("[%T.%e] [%=5t] [%l] %v");

#ifdef VXT_DEVELOPMENT_LOGGING
    if (auto logger = spdlog::default_logger()) {
        logger->set_level(spdlog::level::debug);
        logger->flush_on(spdlog::level::debug);
    }
#endif

    LogRuntimeEnvironment(skse);
#ifdef VQT_OUTPUT_DIAGNOSTICS
    SKSE::log::info("Diagnostics: build={}", VQT_GIT_SHA);
#endif

    SKSE::log::info("VxT Tag Deck commit: {}", VXT_TAG_DECK_SHA);

    auto* messaging = SKSE::GetMessagingInterface();
    if (!messaging || !messaging->RegisterListener(OnSKSEMessage)) {
        SKSE::log::critical("VQT initialization failed: SKSE messaging registration unavailable");
        return false;
    }

    return true;
}
