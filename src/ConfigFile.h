#pragma once

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <system_error>

namespace VxTConfigFile
{
    [[nodiscard]] inline bool Write(std::filesystem::path path, std::string_view contents)
    {
        if (path.empty()) return false;
        std::error_code error;
        const auto status = std::filesystem::symlink_status(path, error);
        if (error && status.type() != std::filesystem::file_type::not_found) return false;
        if (std::filesystem::is_symlink(status)) {
            path = std::filesystem::canonical(path, error);
            if (error || !std::filesystem::is_regular_file(path, error)) return false;
        }

        const auto parent = path.parent_path();
        if (!parent.empty()) {
            std::filesystem::create_directories(parent, error);
            if (error) return false;
        }

        // Stage beside the destination. Only clean up files we created ourselves.
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        for (int attempt = 0; attempt < 8; ++attempt) {
            auto staged = path;
            staged += ".tmp." + std::to_string(stamp) + "." + std::to_string(attempt);
            std::ofstream output(staged, std::ios::binary | std::ios::noreplace);
            if (!output) {
                if (std::filesystem::exists(staged, error)) continue;
                return false;
            }

            output.write(contents.data(), static_cast<std::streamsize>(contents.size()));
            output.flush();
            output.close();
            if (output) {
                // Never remove the live file to make a failed replacement succeed.
                std::filesystem::rename(staged, path, error);
                if (!error) return true;
            }
            std::filesystem::remove(staged, error);
            return false;
        }
        return false;
    }
}
