#pragma once

#include <SKSE/SKSE.h>
#include <toml++/toml.hpp>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>

namespace VxTResource
{
    inline constexpr std::string_view kExternalPath = "Data/SKSE/Plugins/VxT_Resource.dat";
    inline constexpr std::uintmax_t kMaxResourceBytes = 40u * 1024u * 1024u;
    inline constexpr std::size_t kMaxEncodedPayloadBytes = 12u * 1024u * 1024u;

    struct Snapshot
    {
        std::int64_t revision{};
        std::string tagDeck;
        std::string officialTagDeck;
        std::string tagAliases;
    };

    [[nodiscard]] inline int Base64Value(unsigned char ch) noexcept
    {
        if (ch >= 'A' && ch <= 'Z') return ch - 'A';
        if (ch >= 'a' && ch <= 'z') return ch - 'a' + 26;
        if (ch >= '0' && ch <= '9') return ch - '0' + 52;
        if (ch == '+') return 62;
        if (ch == '/') return 63;
        return -1;
    }

    [[nodiscard]] inline std::string DecodeBase64(std::string_view source)
    {
        if (source.empty() || (source.size() % 4) != 0 ||
            source.size() > kMaxEncodedPayloadBytes) {
            throw std::runtime_error("invalid Base64 payload length");
        }

        std::string result;
        result.reserve((source.size() / 4) * 3);
        for (std::size_t i = 0; i < source.size(); i += 4) {
            const auto a = Base64Value(static_cast<unsigned char>(source[i]));
            const auto b = Base64Value(static_cast<unsigned char>(source[i + 1]));
            if (a < 0 || b < 0) throw std::runtime_error("invalid Base64 alphabet");

            const bool finalBlock = i + 4 == source.size();
            const char third = source[i + 2];
            const char fourth = source[i + 3];
            const int c = third == '=' ? 0 : Base64Value(static_cast<unsigned char>(third));
            const int d = fourth == '=' ? 0 : Base64Value(static_cast<unsigned char>(fourth));
            if (c < 0 || d < 0) throw std::runtime_error("invalid Base64 alphabet");
            if (third == '=' && (fourth != '=' || !finalBlock || (b & 15) != 0)) {
                throw std::runtime_error("invalid Base64 double padding");
            }
            if (fourth == '=' && (!finalBlock || (third != '=' && (c & 3) != 0))) {
                throw std::runtime_error("invalid Base64 padding");
            }

            result.push_back(static_cast<char>((a << 2) | (b >> 4)));
            if (third != '=') {
                result.push_back(static_cast<char>(((b & 15) << 4) | (c >> 2)));
                if (fourth != '=') {
                    result.push_back(static_cast<char>(((c & 3) << 6) | d));
                }
            }
        }
        return result;
    }

    [[nodiscard]] inline Snapshot Decode(std::string_view source)
    {
        const toml::table root = toml::parse(source);
        if (root.size() != 3 || !root.contains("FormatVersion") ||
            !root.contains("DataRevision") || !root.contains("Payload") ||
            root["FormatVersion"].value<std::int64_t>() != 1) {
            throw std::runtime_error("unsupported VxT resource format");
        }
        const auto revision = root["DataRevision"].value<std::int64_t>();
        if (!revision || *revision < 1) {
            throw std::runtime_error("invalid VxT data revision");
        }

        const auto* payload = root["Payload"].as_table();
        if (!payload || payload->size() != 3) {
            throw std::runtime_error("incomplete VxT resource payload");
        }
        const auto load = [payload](std::string_view field) {
            const auto* node = payload->get(field);
            const auto encoded = node ? node->value<std::string>() : std::nullopt;
            if (!encoded) throw std::runtime_error("missing VxT resource field: " + std::string(field));
            return DecodeBase64(*encoded);
        };

        Snapshot data{
            .revision = *revision,
            .tagDeck = load("TagDeck"),
            .officialTagDeck = load("OfficialTagDeck"),
            .tagAliases = load("TagAliases")
        };

        return data;
    }

    template <class Apply>
    [[nodiscard]] inline bool Load(const Snapshot& baseline, Apply&& apply,
        const std::filesystem::path& externalPath = std::filesystem::path(kExternalPath))
    {
        const auto useEmbedded = [&]() -> bool {
            try {
                if (apply(baseline, false)) {
                    SKSE::log::info("VxT Resource: using embedded revision {}", baseline.revision);
                    return true;
                }
            } catch (const std::exception& error) {
                SKSE::log::critical("Embedded VxT data could not be loaded: {}", error.what());
                return false;
            }
            SKSE::log::critical("Embedded VxT data could not be loaded");
            return false;
        };

        std::error_code fsError;
        if (!std::filesystem::exists(externalPath, fsError)) {
            if (fsError) {
                SKSE::log::warn("VxT Resource: could not inspect external file: {}", fsError.message());
            }
            return useEmbedded();
        }

        try {
            if (!std::filesystem::is_regular_file(externalPath)) {
                throw std::runtime_error("external resource is not a regular file");
            }
            const auto fileSize = std::filesystem::file_size(externalPath);
            if (fileSize == 0 || fileSize > kMaxResourceBytes) {
                throw std::runtime_error("invalid external resource file size");
            }
            std::ifstream file(externalPath, std::ios::binary);
            if (!file) throw std::runtime_error("could not open external resource");
            std::string text(static_cast<std::size_t>(fileSize), '\0');
            if (!file.read(text.data(), static_cast<std::streamsize>(text.size()))) {
                throw std::runtime_error("could not read external resource");
            }

            const auto candidate = Decode(text);
            if (candidate.revision > baseline.revision) {
                try {
                    if (apply(candidate, true)) {
                        SKSE::log::info("VxT Resource: external revision {} selected (embedded {})",
                            candidate.revision, baseline.revision);
                        return true;
                    }
                    SKSE::log::warn(
                        "VxT Resource: external revision {} load failed",
                        candidate.revision);
                } catch (const std::exception& error) {
                    SKSE::log::warn(
                        "VxT Resource: external revision {} load failed: {}",
                        candidate.revision, error.what());
                }
                return useEmbedded();
            }

            SKSE::log::info("VxT Resource: external revision {} skipped (embedded {})",
                candidate.revision, baseline.revision);
        } catch (const std::exception& error) {
            SKSE::log::warn("VxT Resource: external ignored: {}", error.what());
        }

        return useEmbedded();
    }
}
