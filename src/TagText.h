#pragma once

#include <array>
#include <cctype>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace VariousTagText
{
    enum class Style { kBrackets, kParentheses, kBraces };
    enum class Position { kStart, kEnd };
    enum class RedundancyMode { kStructured, kAnyOccurrence };

    struct WrapperPair { char open{}; char close{}; };
    inline constexpr std::array<WrapperPair, 3> kWrapperPairs{
        WrapperPair{ '[', ']' }, WrapperPair{ '(', ')' }, WrapperPair{ '{', '}' }
    };
    struct WordSpan { std::string_view text; std::size_t begin{}; std::size_t end{}; };

    inline constexpr std::string_view StyleName(Style style) noexcept
    {
        switch (style) {
        case Style::kBrackets: return "Brackets";
        case Style::kParentheses: return "Parentheses";
        case Style::kBraces: return "Braces";
        }
        return "Brackets";
    }
    inline constexpr std::string_view PositionName(Position position) noexcept
    {
        return position == Position::kStart ? "Start" : "End";
    }
    inline WrapperPair WrapperForStyle(Style style)
    {
        switch (style) {
        case Style::kBrackets: return kWrapperPairs[0];
        case Style::kParentheses: return kWrapperPairs[1];
        case Style::kBraces: return kWrapperPairs[2];
        }
        return kWrapperPairs[0];
    }
    inline bool IsWrapperPair(char open, char close)
    {
        for (const auto wrapper : kWrapperPairs) if (wrapper.open == open && wrapper.close == close) return true;
        return false;
    }
    inline bool IsOpeningWrapper(char ch)
    {
        for (const auto wrapper : kWrapperPairs) if (wrapper.open == ch) return true;
        return false;
    }
    inline bool IsClosingWrapper(char ch)
    {
        for (const auto wrapper : kWrapperPairs) if (wrapper.close == ch) return true;
        return false;
    }
    inline char LowerAscii(char ch) { return ch >= 'A' && ch <= 'Z' ? static_cast<char>(ch + ('a' - 'A')) : ch; }
    inline bool EqualsIgnoreCase(std::string_view left, std::string_view right)
    {
        if (left.size() != right.size()) return false;
        for (std::size_t index = 0; index < left.size(); ++index) if (LowerAscii(left[index]) != LowerAscii(right[index])) return false;
        return true;
    }
    inline bool WordsEquivalent(std::string_view left, std::string_view right)
    {
        if (EqualsIgnoreCase(left, right)) return true;
        const auto optionalTerminalS = [](std::string_view shorter, std::string_view longer) {
            if (shorter.size() + 1 != longer.size() || longer.empty() || LowerAscii(longer.back()) != 's') return false;
            if (longer.size() >= 2 && LowerAscii(longer[longer.size() - 2]) == 's') return false;
            return EqualsIgnoreCase(shorter, longer.substr(0, longer.size() - 1));
        };
        return optionalTerminalS(left, right) || optionalTerminalS(right, left);
    }
    inline bool IsWordCharacter(unsigned char ch) { return std::isalnum(ch) != 0 || ch >= 0x80; }
    inline std::vector<WordSpan> TokenizeWords(std::string_view text)
    {
        std::vector<WordSpan> words;
        std::size_t index = 0;
        while (index < text.size()) {
            while (index < text.size() && !IsWordCharacter(static_cast<unsigned char>(text[index]))) ++index;
            const auto begin = index;
            while (index < text.size() && IsWordCharacter(static_cast<unsigned char>(text[index]))) ++index;
            if (begin < index) words.push_back({ text.substr(begin, index - begin), begin, index });
        }
        return words;
    }
    inline std::string_view Trim(std::string_view value)
    {
        while (!value.empty() && std::isspace(static_cast<unsigned char>(value.front())) != 0) value.remove_prefix(1);
        while (!value.empty() && std::isspace(static_cast<unsigned char>(value.back())) != 0) value.remove_suffix(1);
        return value;
    }
    inline std::string_view StripOuterWrappers(std::string_view value)
    {
        value = Trim(value);
        while (value.size() >= 2 && IsWrapperPair(value.front(), value.back())) {
            value.remove_prefix(1); value.remove_suffix(1); value = Trim(value);
        }
        return value;
    }
    inline std::size_t FindNextCompoundSeparator(std::string_view value, std::size_t offset)
    {
        for (std::size_t index = offset; index + 1 < value.size(); ++index) {
            for (const auto wrapper : kWrapperPairs) if (value[index] == wrapper.close && value[index + 1] == wrapper.open) return index;
        }
        return std::string_view::npos;
    }
    inline std::vector<std::string_view> TagLabels(std::string_view tag)
    {
        tag = StripOuterWrappers(tag);
        std::vector<std::string_view> labels;
        std::size_t offset = 0;
        while (offset <= tag.size()) {
            const auto separator = FindNextCompoundSeparator(tag, offset);
            auto label = Trim(tag.substr(offset, separator == std::string_view::npos ? std::string_view::npos : separator - offset));
            label = StripOuterWrappers(label);
            if (!label.empty()) labels.push_back(label);
            if (separator == std::string_view::npos) break;
            offset = separator + 2;
        }
        return labels;
    }
    inline bool HasSeparatorBefore(std::string_view text, std::size_t begin)
    {
        auto cursor = begin;
        while (cursor > 0 && std::isspace(static_cast<unsigned char>(text[cursor - 1])) != 0) --cursor;
        if (cursor == 0) return true;
        const char ch = text[cursor - 1];
        if (IsOpeningWrapper(ch) || ch == ':' || ch == '-' || ch == '|' || ch == '/' || ch == '\\') return true;
        constexpr std::string_view enDash = "\xE2\x80\x93";
        constexpr std::string_view emDash = "\xE2\x80\x94";
        return (cursor >= enDash.size() && text.substr(cursor - enDash.size(), enDash.size()) == enDash) ||
               (cursor >= emDash.size() && text.substr(cursor - emDash.size(), emDash.size()) == emDash);
    }
    inline bool HasSeparatorAfter(std::string_view text, std::size_t end)
    {
        auto cursor = end;
        while (cursor < text.size() && std::isspace(static_cast<unsigned char>(text[cursor])) != 0) ++cursor;
        if (cursor == text.size()) return true;
        const char ch = text[cursor];
        if (IsClosingWrapper(ch) || ch == ':' || ch == '-' || ch == '|' || ch == '/' || ch == '\\') return true;
        constexpr std::string_view enDash = "\xE2\x80\x93";
        constexpr std::string_view emDash = "\xE2\x80\x94";
        return text.substr(cursor).starts_with(enDash) || text.substr(cursor).starts_with(emDash);
    }
    // Word spans omit punctuation at the edges of a rendered label, and may be empty.
    inline bool ContainsWrappedLabel(std::string_view text, std::string_view label)
    {
        if (label.empty() || label.size() >= text.size()) return false;
        for (std::size_t open = 0; open + 1 < text.size() - label.size(); ++open) {
            const auto close = open + 1 + label.size();
            if (IsWrapperPair(text[open], text[close]) && EqualsIgnoreCase(text.substr(open + 1, label.size()), label)) {
                return true;
            }
        }
        return false;
    }
    inline bool ContainsLabel(std::string_view text, std::string_view label, RedundancyMode mode = RedundancyMode::kStructured)
    {
        label = StripOuterWrappers(label);
        if (ContainsWrappedLabel(text, label)) return true;
        const auto textWords = TokenizeWords(text);
        const auto labelWords = TokenizeWords(label);
        if (labelWords.empty() || labelWords.size() > textWords.size()) return false;
        for (std::size_t start = 0; start + labelWords.size() <= textWords.size(); ++start) {
            bool matches = true;
            for (std::size_t offset = 0; offset < labelWords.size(); ++offset) {
                if (!WordsEquivalent(textWords[start + offset].text, labelWords[offset].text)) { matches = false; break; }
            }
            if (!matches) continue;
            if (mode == RedundancyMode::kAnyOccurrence) return true;
            const auto begin = textWords[start].begin;
            const auto end = textWords[start + labelWords.size() - 1].end;
            if (HasSeparatorBefore(text, begin) && HasSeparatorAfter(text, end)) return true;
        }
        return false;
    }
    inline void AppendRenderedLabel(std::string& output, std::string_view label, Style style)
    {
        const auto wrapper = WrapperForStyle(style);
        output.push_back(wrapper.open); output.append(label); output.push_back(wrapper.close);
    }
    inline std::string RenderAllTags(std::string_view tag, Style style)
    {
        std::string output;
        for (const auto label : TagLabels(tag)) AppendRenderedLabel(output, label, style);
        return output;
    }
    inline std::string RenderMissingTags(std::string_view visibleText, std::string_view tag, Style style,
        RedundancyMode mode = RedundancyMode::kStructured)
    {
        std::string output;
        for (const auto label : TagLabels(tag)) if (!ContainsLabel(visibleText, label, mode)) AppendRenderedLabel(output, label, style);
        return output;
    }
    inline std::string PlaceRenderedTags(std::string_view text, std::string_view renderedTags, Position position)
    {
        if (renderedTags.empty()) return std::string(text);
        std::string output;
        output.reserve(text.size() + renderedTags.size() + 1);
        if (position == Position::kStart) {
            output.append(renderedTags);
            if (!text.empty() && std::isspace(static_cast<unsigned char>(text.front())) == 0) output.push_back(' ');
            output.append(text);
        } else {
            output.append(text);
            if (!text.empty() && std::isspace(static_cast<unsigned char>(text.back())) == 0) output.push_back(' ');
            output.append(renderedTags);
        }
        return output;
    }
}
