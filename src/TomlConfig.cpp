#include "Config.h"
#include "ConfigFile.h"

#include <SKSE/SKSE.h>
#include <toml++/toml.hpp>

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <fstream>
#include <initializer_list>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace
{
    using namespace std::literals;
    using Style = VariousTagText::Style;
    using Position = VariousTagText::Position;
    constexpr std::string_view kTagDeckPrefix = "vxt_tagdeck_";
    constexpr std::string_view kTomlExtension = ".toml";

    struct ParsedConfig
    {
        std::optional<bool> enabled; std::optional<toml::source_region> enabledSource;
        std::optional<bool> pluginNameFallbackEnabled; std::optional<toml::source_region> pluginNameFallbackEnabledSource;
        std::optional<bool> immersiveMode; std::optional<toml::source_region> immersiveModeSource;
        std::optional<bool> officialContentTagsEnabled; std::optional<toml::source_region> officialContentTagsEnabledSource;
        std::optional<Style> tagWrapperStyle; std::optional<toml::source_region> tagWrapperStyleSource;
        std::optional<Position> tagPosition; std::optional<toml::source_region> tagPositionSource;
    };
    struct TextEdit { std::size_t begin{}; std::size_t end{}; std::string_view replacement; };

    [[nodiscard]] std::string Lower(std::string value)
    {
        std::transform(value.begin(), value.end(), value.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
        return value;
    }
    [[nodiscard]] bool IsAllowedKey(std::string_view key, std::initializer_list<std::string_view> allowed)
    { return std::find(allowed.begin(), allowed.end(), key) != allowed.end(); }
    void ValidateKeys(const toml::table& table, std::initializer_list<std::string_view> allowed, std::string_view context)
    {
        for (const auto& [key, node] : table) {
            (void)node;
            if (!IsAllowedKey(key.str(), allowed)) throw std::runtime_error(std::string(context) + ": unsupported key '" + std::string(key.str()) + "'");
        }
    }
    [[nodiscard]] std::optional<bool> ReadBool(const toml::table& table, std::string_view key, std::string_view context)
    {
        const auto* node = table.get(key); if (!node) return std::nullopt;
        if (const auto value = node->value<bool>()) return *value;
        throw std::runtime_error(std::string(context) + "." + std::string(key) + " must be true or false");
    }
    void ReadGeneralBool(const toml::table& table, std::string_view key, std::string_view sourceName,
        std::optional<bool>& destination, std::optional<toml::source_region>& source, bool logIgnored)
    {
        const auto* node = table.get(key); if (!node) return;
        if (const auto value = node->value<bool>()) { destination = *value; source = node->source(); return; }
        if (const auto value = node->value<std::string>(); value && Lower(*value) == "inherit") return;
        if (logIgnored) SKSE::log::warn("TOML {}: ignored [General].{}: expected true, false, or \"INHERIT\"", sourceName, key);
    }
    [[nodiscard]] std::optional<Style> ParseStyle(std::string_view value)
    {
        const auto lowered = Lower(std::string(value));
        if (lowered == "brackets") return Style::kBrackets;
        if (lowered == "parentheses") return Style::kParentheses;
        if (lowered == "braces") return Style::kBraces;
        return std::nullopt;
    }
    [[nodiscard]] std::optional<Position> ParsePosition(std::string_view value)
    {
        const auto lowered = Lower(std::string(value));
        if (lowered == "start") return Position::kStart;
        if (lowered == "end") return Position::kEnd;
        return std::nullopt;
    }
    [[nodiscard]] std::optional<Style> ReadStyle(const toml::table& table, std::string_view key, std::string_view context)
    {
        const auto* node = table.get(key); if (!node) return std::nullopt;
        if (const auto value = node->value<std::string>()) if (const auto parsed = ParseStyle(*value)) return parsed;
        throw std::runtime_error(std::string(context) + "." + std::string(key) + " must be \"Brackets\", \"Parentheses\", or \"Braces\"");
    }
    [[nodiscard]] std::optional<Position> ReadPosition(const toml::table& table, std::string_view key, std::string_view context)
    {
        const auto* node = table.get(key); if (!node) return std::nullopt;
        if (const auto value = node->value<std::string>()) if (const auto parsed = ParsePosition(*value)) return parsed;
        throw std::runtime_error(std::string(context) + "." + std::string(key) + " must be \"Start\" or \"End\"");
    }
    void ReadGeneralStyle(const toml::table& table, std::string_view sourceName, std::optional<Style>& destination,
        std::optional<toml::source_region>& source, bool logIgnored)
    {
        const auto* node = table.get("TagWrapperStyle"); if (!node) return;
        if (const auto value = node->value<std::string>()) {
            if (Lower(*value) == "inherit") return;
            if (const auto parsed = ParseStyle(*value)) { destination = *parsed; source = node->source(); return; }
        }
        if (logIgnored) SKSE::log::warn("TOML {}: ignored [General].TagWrapperStyle: expected \"Brackets\", \"Parentheses\", \"Braces\", or \"INHERIT\"", sourceName);
    }
    void ReadGeneralPosition(const toml::table& table, std::string_view sourceName, std::optional<Position>& destination,
        std::optional<toml::source_region>& source, bool logIgnored)
    {
        const auto* node = table.get("TagPosition"); if (!node) return;
        if (const auto value = node->value<std::string>()) {
            if (Lower(*value) == "inherit") return;
            if (const auto parsed = ParsePosition(*value)) { destination = *parsed; source = node->source(); return; }
        }
        if (logIgnored) SKSE::log::warn("TOML {}: ignored [General].TagPosition: expected \"Start\", \"End\", or \"INHERIT\"", sourceName);
    }
    [[nodiscard]] std::string ReadFile(const std::filesystem::path& path)
    {
        std::ifstream input(path, std::ios::binary); if (!input) throw std::runtime_error("could not open file");
        std::ostringstream buffer; buffer << input.rdbuf(); if (input.bad()) throw std::runtime_error("could not read file"); return buffer.str();
    }
    [[nodiscard]] bool IsDynamicTagDeckFile(const std::filesystem::path& path)
    {
        const auto filename = Lower(path.filename().string());
        return filename.starts_with(kTagDeckPrefix) && filename.ends_with(kTomlExtension) && filename.size() > kTagDeckPrefix.size() + kTomlExtension.size();
    }
    [[nodiscard]] ParsedConfig ParseConfig(std::string_view source, std::string_view sourceName, bool logIgnored)
    {
        const toml::table root = toml::parse(source);
        const auto version = root["SchemaVersion"].value<std::int64_t>(); if (!version || *version != 1) throw std::runtime_error("SchemaVersion must be 1");
        if (logIgnored) for (const auto& [key, node] : root) {
            (void)node;
            if (!IsAllowedKey(key.str(), { "SchemaVersion"sv, "General"sv })) {
                if (key.str() == "Plugin"sv) SKSE::log::warn("TOML {}: ignored [Plugin]; plugin rules belong in VxT_TagDeck_*.toml", sourceName);
                else SKSE::log::warn("TOML {}: ignored root key '{}'", sourceName, key.str());
            }
        }
        ParsedConfig parsed; const auto* generalNode = root.get("General"); if (!generalNode) return parsed;
        const auto* general = generalNode->as_table(); if (!general) { if (logIgnored) SKSE::log::warn("TOML {}: ignored [General]: table required", sourceName); return parsed; }
        if (logIgnored) for (const auto& [key, node] : *general) {
            (void)node;
            if (!IsAllowedKey(key.str(), { "Enabled"sv, "PluginNameFallbackEnabled"sv, "ImmersiveMode"sv, "OfficialContentTagsEnabled"sv, "TagWrapperStyle"sv, "TagPosition"sv }))
                SKSE::log::warn("TOML {}: ignored [General].{}: unsupported key", sourceName, key.str());
        }
        ReadGeneralBool(*general, "Enabled", sourceName, parsed.enabled, parsed.enabledSource, logIgnored);
        ReadGeneralBool(*general, "PluginNameFallbackEnabled", sourceName, parsed.pluginNameFallbackEnabled, parsed.pluginNameFallbackEnabledSource, logIgnored);
        ReadGeneralBool(*general, "ImmersiveMode", sourceName, parsed.immersiveMode, parsed.immersiveModeSource, logIgnored);
        ReadGeneralBool(*general, "OfficialContentTagsEnabled", sourceName, parsed.officialContentTagsEnabled, parsed.officialContentTagsEnabledSource, logIgnored);
        ReadGeneralStyle(*general, sourceName, parsed.tagWrapperStyle, parsed.tagWrapperStyleSource, logIgnored);
        ReadGeneralPosition(*general, sourceName, parsed.tagPosition, parsed.tagPositionSource, logIgnored);
        return parsed;
    }
    [[nodiscard]] std::size_t Utf8CodePointLength(std::string_view source, std::size_t offset)
    {
        if (offset >= source.size()) throw std::runtime_error("UserConfig source position out of range");
        const auto lead = static_cast<unsigned char>(source[offset]); std::size_t length = 0;
        if (lead < 0x80u) length = 1; else if ((lead & 0xE0u) == 0xC0u) length = 2; else if ((lead & 0xF0u) == 0xE0u) length = 3; else if ((lead & 0xF8u) == 0xF0u) length = 4; else throw std::runtime_error("UserConfig invalid UTF-8 source position");
        if (offset + length > source.size()) throw std::runtime_error("UserConfig truncated UTF-8 source position");
        for (std::size_t i = 1; i < length; ++i) if ((static_cast<unsigned char>(source[offset + i]) & 0xC0u) != 0x80u) throw std::runtime_error("UserConfig invalid UTF-8 source position");
        return length;
    }
    [[nodiscard]] std::size_t SourceOffset(std::string_view source, const toml::source_position& position)
    {
        if (position.line == 0 || position.column == 0) throw std::runtime_error("UserConfig invalid source position");
        std::size_t offset = 0;
        for (toml::source_index line = 1; line < position.line; ++line) { const auto newline = source.find('\n', offset); if (newline == std::string_view::npos) throw std::runtime_error("UserConfig source line out of range"); offset = newline + 1; }
        if (position.line == 1 && source.starts_with("\xEF\xBB\xBF"sv)) offset = 3;
        for (toml::source_index column = 1; column < position.column; ++column) { if (offset >= source.size() || source[offset] == '\r' || source[offset] == '\n') throw std::runtime_error("UserConfig source column out of range"); offset += Utf8CodePointLength(source, offset); }
        return offset;
    }
    void AddBooleanEdit(std::string_view source, std::string_view key, const std::optional<bool>& current,
        const std::optional<toml::source_region>& region, bool replacement, std::vector<TextEdit>& edits)
    {
        if (!current || *current == replacement) return; if (!region) throw std::runtime_error("UserConfig missing source position: " + std::string(key));
        const auto begin = SourceOffset(source, region->begin); const auto end = SourceOffset(source, region->end);
        if (end < begin || end > source.size()) throw std::runtime_error("UserConfig invalid source range: " + std::string(key));
        const auto expected = *current ? "true"sv : "false"sv; if (source.substr(begin, end - begin) != expected) throw std::runtime_error("UserConfig source mismatch: " + std::string(key));
        edits.push_back({ begin, end, replacement ? "true"sv : "false"sv });
    }
    void AddStringEdit(std::string_view source, std::string_view key, bool changed, const std::optional<toml::source_region>& region,
        std::string_view replacement, std::vector<TextEdit>& edits)
    {
        if (!changed) return; if (!region) throw std::runtime_error("UserConfig missing source position: " + std::string(key));
        const auto begin = SourceOffset(source, region->begin); const auto end = SourceOffset(source, region->end);
        if (end < begin || end > source.size()) throw std::runtime_error("UserConfig invalid source range: " + std::string(key)); edits.push_back({ begin, end, replacement });
    }
    [[nodiscard]] constexpr std::string_view StyleSource(Style style) noexcept
    {
        switch (style) { case Style::kBrackets: return "\"Brackets\""; case Style::kParentheses: return "\"Parentheses\""; case Style::kBraces: return "\"Braces\""; }
        return "\"Parentheses\"";
    }
    [[nodiscard]] constexpr std::string_view PositionSource(Position position) noexcept { return position == Position::kStart ? "\"Start\"" : "\"End\""; }
    [[nodiscard]] std::optional<std::string> PatchExplicitGeneralSettings(std::string_view source, const ParsedConfig& parsed, const VariousQuestTags::MenuSettingsUpdate& update)
    {
        std::vector<TextEdit> edits;
        if (update.enabled) AddBooleanEdit(source, "Enabled", parsed.enabled, parsed.enabledSource, *update.enabled, edits);
        if (update.pluginNameFallbackEnabled) AddBooleanEdit(source, "PluginNameFallbackEnabled", parsed.pluginNameFallbackEnabled, parsed.pluginNameFallbackEnabledSource, *update.pluginNameFallbackEnabled, edits);
        if (update.immersiveMode) AddBooleanEdit(source, "ImmersiveMode", parsed.immersiveMode, parsed.immersiveModeSource, *update.immersiveMode, edits);
        if (update.officialContentTagsEnabled) AddBooleanEdit(source, "OfficialContentTagsEnabled", parsed.officialContentTagsEnabled, parsed.officialContentTagsEnabledSource, *update.officialContentTagsEnabled, edits);
        if (update.tagWrapperStyle) AddStringEdit(source, "TagWrapperStyle", parsed.tagWrapperStyle && *parsed.tagWrapperStyle != *update.tagWrapperStyle, parsed.tagWrapperStyleSource, StyleSource(*update.tagWrapperStyle), edits);
        if (update.tagPosition) AddStringEdit(source, "TagPosition", parsed.tagPosition && *parsed.tagPosition != *update.tagPosition, parsed.tagPositionSource, PositionSource(*update.tagPosition), edits);
        if (edits.empty()) return std::nullopt;
        std::sort(edits.begin(), edits.end(), [](const TextEdit& left, const TextEdit& right) { return left.begin > right.begin; });
        std::string patched(source); for (const auto& edit : edits) patched.replace(edit.begin, edit.end - edit.begin, edit.replacement); return patched;
    }
}

namespace VariousQuestTags
{
    bool Config::LoadTagDeck(std::string_view source, bool isExternal)
    {
        try { auto parsed = VxTTagDeck::Parse(source, VxTTagDeck::ParseMode::kCanonical); tagDeck_ = std::move(parsed.deck); SKSE::log::info("Tag Deck: plugins={}", parsed.pluginCount); return true; }
        catch (const std::exception& error) { if (isExternal) {
                SKSE::log::warn("External Tag Deck load failed: {}", error.what());
            } else {
                SKSE::log::critical("Embedded Tag Deck load failed: {}", error.what());
            } return false; }
    }
    std::size_t Config::LoadTagDeckDynamicFiles(const std::filesystem::path& directory)
    {
        if (directory.empty()) return 0; std::error_code error; std::filesystem::directory_iterator iterator(directory, error);
        if (error) { SKSE::log::warn("VxT Tag Deck overlays could not be scanned: {}: {}", directory.string(), error.message()); return 0; }
        std::vector<std::filesystem::path> paths; const std::filesystem::directory_iterator end;
        for (; iterator != end; iterator.increment(error)) { if (error) break; std::error_code typeError; if (iterator->is_regular_file(typeError) && !typeError && IsDynamicTagDeckFile(iterator->path())) paths.push_back(iterator->path()); }
        if (error) SKSE::log::warn("VxT Tag Deck overlay scan stopped early: {}", error.message());
        std::sort(paths.begin(), paths.end(), [](const auto& left, const auto& right) { const auto l = Lower(left.filename().string()); const auto r = Lower(right.filename().string()); return l != r ? l < r : left.filename().string() < right.filename().string(); });
        std::size_t loaded = 0;
        for (const auto& path : paths) {
            try { auto parsed = VxTTagDeck::Parse(ReadFile(path), VxTTagDeck::ParseMode::kOverlay); VxTTagDeck::Merge(tagDeck_, std::move(parsed.deck)); ++loaded; SKSE::log::debug("Tag Deck overlay {}: plugins={} ignoredEntries={} ignoredFields={}", path.filename().string(), parsed.pluginCount, parsed.ignoredEntries, parsed.ignoredFields); }
            catch (const toml::parse_error& parseError) { const auto p = parseError.source().begin; SKSE::log::error("{}: invalid TOML at line {}, column {}; Tag Deck overlay skipped: {}", path.filename().string(), p.line, p.column, parseError.description()); }
            catch (const std::exception& exception) { SKSE::log::error("{}: Tag Deck overlay skipped: {}", path.filename().string(), exception.what()); }
        }
        return loaded;
    }
    void Config::ResolveTagDeck()
    {
        auto resolved = VxTTagDeck::Resolve(tagDeck_, VxTTagDeck::Product::kQuest); rules_.clear(); rules_.reserve(resolved.rules.size());
        for (auto& [pluginName, deckRule] : resolved.rules) { Rule rule; rule.tag = std::move(deckRule.tag); rule.includeForms = std::move(deckRule.includeForms); rule.excludeForms = std::move(deckRule.excludeForms); rule.tagEnabled = deckRule.tagEnabled; rule.requiresPluginNameFallback = deckRule.requiresPluginNameFallback; rules_.emplace(std::move(pluginName), std::move(rule)); }
    }
    bool Config::LoadTempCache(const std::filesystem::path& path)
    {
        if (path.empty()) return false; std::error_code error; const bool exists = std::filesystem::exists(path, error); if (error || !exists) return false;
        try {
            const toml::table root = toml::parse(ReadFile(path)); ValidateKeys(root, { "SchemaVersion"sv, "General"sv }, "cache"sv);
            const auto version = root["SchemaVersion"].value<std::int64_t>(); if (!version || *version != 1) throw std::runtime_error("SchemaVersion must be 1");
            const auto* generalNode = root.get("General"); if (!generalNode) return true; const auto* general = generalNode->as_table(); if (!general) throw std::runtime_error("[General] must be a table");
            ValidateKeys(*general, { "Enabled"sv, "PluginNameFallbackEnabled"sv, "ImmersiveMode"sv, "OfficialContentTagsEnabled"sv, "TagWrapperStyle"sv, "TagPosition"sv }, "[General]"sv);
            if (const auto v = ReadBool(*general, "Enabled", "[General]"sv)) { enabled_ = *v; cachedEnabledOverride_ = v; }
            if (const auto v = ReadBool(*general, "PluginNameFallbackEnabled", "[General]"sv)) { pluginNameFallbackEnabled_ = *v; cachedPluginNameFallbackEnabledOverride_ = v; }
            if (const auto v = ReadBool(*general, "ImmersiveMode", "[General]"sv)) { immersiveMode_ = *v; cachedImmersiveModeOverride_ = v; }
            if (const auto v = ReadBool(*general, "OfficialContentTagsEnabled", "[General]"sv)) { officialContentTagsEnabled_ = *v; cachedOfficialContentTagsEnabledOverride_ = v; }
            if (const auto v = ReadStyle(*general, "TagWrapperStyle", "[General]"sv)) { tagWrapperStyle_ = *v; cachedTagWrapperStyleOverride_ = v; }
            if (const auto v = ReadPosition(*general, "TagPosition", "[General]"sv)) { tagPosition_ = *v; cachedTagPositionOverride_ = v; }
            return true;
        } catch (const std::exception& exception) { SKSE::log::warn("{}: cached in-game settings were not loaded: {}", path.filename().string(), exception.what()); return false; }
    }
    bool Config::WriteTempCache() const
    {
        std::ostringstream output; output << "SchemaVersion = 1\n";
        if (cachedEnabledOverride_ || cachedPluginNameFallbackEnabledOverride_ || cachedImmersiveModeOverride_ || cachedOfficialContentTagsEnabledOverride_ || cachedTagWrapperStyleOverride_ || cachedTagPositionOverride_) {
            output << "\n[General]\n";
            if (cachedEnabledOverride_) output << "Enabled = " << (*cachedEnabledOverride_ ? "true" : "false") << '\n';
            if (cachedPluginNameFallbackEnabledOverride_) output << "PluginNameFallbackEnabled = " << (*cachedPluginNameFallbackEnabledOverride_ ? "true" : "false") << '\n';
            if (cachedImmersiveModeOverride_) output << "ImmersiveMode = " << (*cachedImmersiveModeOverride_ ? "true" : "false") << '\n';
            if (cachedOfficialContentTagsEnabledOverride_) output << "OfficialContentTagsEnabled = " << (*cachedOfficialContentTagsEnabledOverride_ ? "true" : "false") << '\n';
            if (cachedTagWrapperStyleOverride_) output << "TagWrapperStyle = \"" << VariousTagText::StyleName(*cachedTagWrapperStyleOverride_) << "\"\n";
            if (cachedTagPositionOverride_) output << "TagPosition = \"" << VariousTagText::PositionName(*cachedTagPositionOverride_) << "\"\n";
        }
        return output && VxTConfigFile::Write(tempCachePath_, output.str());
    }
    bool Config::LoadTomlUserFile(const std::filesystem::path& path)
    {
        if (path.empty()) return false; std::error_code error; const bool exists = std::filesystem::exists(path, error); if (error || !exists) return false;
        try { return LoadToml(ReadFile(path), path.filename().string()); } catch (const std::exception& exception) { SKSE::log::error("{}: file not loaded: {}", path.string(), exception.what()); return false; }
    }
    bool Config::LoadToml(std::string_view source, std::string sourceName)
    {
        try {
            auto parsed = ParseConfig(source, sourceName, true);
            if (parsed.enabled) { enabled_ = *parsed.enabled; userEnabledOverride_ = parsed.enabled; }
            if (parsed.pluginNameFallbackEnabled) { pluginNameFallbackEnabled_ = *parsed.pluginNameFallbackEnabled; userPluginNameFallbackEnabledOverride_ = parsed.pluginNameFallbackEnabled; }
            if (parsed.immersiveMode) { immersiveMode_ = *parsed.immersiveMode; userImmersiveModeOverride_ = parsed.immersiveMode; }
            if (parsed.officialContentTagsEnabled) { officialContentTagsEnabled_ = *parsed.officialContentTagsEnabled; userOfficialContentTagsEnabledOverride_ = parsed.officialContentTagsEnabled; }
            if (parsed.tagWrapperStyle) { tagWrapperStyle_ = *parsed.tagWrapperStyle; userTagWrapperStyleOverride_ = parsed.tagWrapperStyle; }
            if (parsed.tagPosition) { tagPosition_ = *parsed.tagPosition; userTagPositionOverride_ = parsed.tagPosition; }
            return true;
        } catch (const toml::parse_error& parseError) { const auto p = parseError.source().begin; SKSE::log::error("{}: invalid TOML at line {}, column {}; file not loaded: {}", sourceName, p.line, p.column, parseError.description()); return false; }
        catch (const std::exception& exception) { SKSE::log::error("{}: file not loaded: {}", sourceName, exception.what()); return false; }
    }
    bool Config::UpdateUserConfig(const MenuSettingsUpdate& update) const
    {
        if (userConfigPath_.empty()) return true; std::error_code error; const bool exists = std::filesystem::exists(userConfigPath_, error); if (error || !exists) return !error;
        try { const auto source = ReadFile(userConfigPath_); const auto parsed = ParseConfig(source, userConfigPath_.filename().string(), false); const auto patched = PatchExplicitGeneralSettings(source, parsed, update); if (!patched) return true; (void)toml::parse(*patched); if (!VxTConfigFile::Write(userConfigPath_, *patched)) throw std::runtime_error("could not write file"); return true; }
        catch (const std::exception& exception) { SKSE::log::error("{}: UserConfig was not updated: {}", userConfigPath_.string(), exception.what()); return false; }
    }
}
