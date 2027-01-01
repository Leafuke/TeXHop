#include "core/markdown/source.hpp"
#include "core/text.hpp"
#include <algorithm>

namespace texhop::markdown {
namespace {
[[noreturn]] void invalid() { text::reject(ConvertCode::InvalidStructure); }

// A continuation can be shorter only by the exact Markdown list content
// column, never by arbitrary whitespace, a tab or an assumed indentation.
std::size_t list_indent(Text line) {
    std::size_t i{};
    while (i<line.size() && line[i]==L' ') ++i;
    if (i>3 || i==line.size()) return 0;
    if (text::digit(line[i])) {
        const auto begin=i;
        while (i<line.size() && text::digit(line[i])) ++i;
        if (i-begin>9 || i==line.size() || (line[i]!=L'.' && line[i]!=L')')) return 0;
    } else if (!Text{L"-*+"}.contains(line[i])) return 0;
    const auto end=++i;
    while (i<line.size() && line[i]==L' ') ++i;
    if (i==line.size() || i==end || i-end>4 || text::space(line[i])) return 0;
    return i;
}
} // namespace

void SourceMap::reset(bool need_ranges) {
    ranges=need_ranges;
    positions.clear();
    // The original text is immutable. A Markdown retry may reuse the line map.
}
std::size_t SourceMap::line_start(std::size_t line) {
    while (!complete && starts.size()<=line) {
        auto next=source.find_first_of(L"\r\n",starts.back());
        if (next==Text::npos) { complete=true; break; }
        next+=source.substr(next).starts_with(L"\r\n")?2:1;
        starts.push_back(static_cast<std::uint32_t>(next));
    }
    return line<starts.size()?starts[line]:source.size();
}
void SourceMap::enter(Owner next) {
    owner=std::move(next);
    row=owner.line;
    left=cell_index=cell_offset=0;
    right=owner.content.find(L'\n');
    offset.reset();
}
std::size_t SourceMap::locate(std::size_t index) {
    if (owner.kind==Owner::Kind::Block) return line_start(row)+index;
    const Text content=owner.content;
    if (index>content.size()) invalid();
    if (owner.kind==Owner::Kind::Cell) {
        if (index<cell_index) cell_index=cell_offset=0;
        while (cell_index<index) {
            if (cell_offset>=content.size()) invalid();
            if (content.substr(cell_offset).starts_with(L"\\|")) ++cell_offset;
            ++cell_offset;
            ++cell_index;
        }
        return line_start(row)+owner.column+cell_offset;
    }
    if (index<left) invalid();
    while (right!=Text::npos && index>right) {
        ++row;
        left=right+1;
        right=content.find(L'\n',left);
        offset.reset();
    }
    const auto begin=line_start(row);
    const auto original=source.substr(begin,line_start(row+1)-begin);
    const auto value=content.substr(left,right==Text::npos?Text::npos:right-left);
    if (!offset) {
        padding=0;
        offset=original.find(value);
        if (*offset==Text::npos && original.contains(L'\t')) {
            // A tab straddling the container indent may become spaces.
            // Anchor the whole non-indented suffix once, not the remainder
            // from each expression (which may also match an earlier one).
            padding=value.find_first_not_of(L" \t");
            if (padding!=Text::npos) offset=original.find(value.substr(padding));
        }
    }
    if (*offset==Text::npos || index-left<padding) invalid();
    return begin+*offset+(index-left-padding);
}

std::optional<Utf16Range> SourceMap::span(std::size_t begin,Text literal,bool display) const {
    if (literal.empty() || begin>=source.size()) return {};
    const auto match=[&](std::size_t indent)->std::optional<Utf16Range> {
        auto end=begin;
        for (auto c:literal) {
            if (end==source.size()) return {};
            const auto at=source[end++];
            if (c==L'\n' && at==L'\r') {
                if (end<source.size() && source[end]==L'\n') ++end;
            } else if (c!=at) return {};
            if (c==L'\n') for (std::size_t i=0;i<indent;++i)
                if (end==source.size() || source[end++]!=L' ') return {};
        }
        return Utf16Range{begin,end};
    };
    if (const auto exact=match(0)) return exact;
    if (!display || !literal.contains(L'\n') || literal.contains(L'%')) return {};
    const auto previous=source.substr(0,begin).find_last_of(L"\r\n");
    const auto start=previous==Text::npos?0:previous+1;
    const auto indent=list_indent(source.substr(start,begin-start+1));
    if (!indent) return {};
    const auto result=match(indent);
    if (result) {
        const auto size=utf8_length(source.substr(begin,result->end-begin));
        if (!size || static_cast<std::size_t>(*size)>limits.max_formula_bytes+4) return {};
    }
    return result;
}
std::size_t SourceMap::byte(std::size_t index) const {
    const auto bytes=utf8_length(source.substr(0,index));
    if (!bytes) invalid();
    return static_cast<std::size_t>(*bytes);
}
void SourceMap::record(std::size_t index,std::optional<Text> content,Text literal,bool display) {
    const auto begin=locate(index);
    if (begin>source.size()) invalid();
    const auto reject=[&](ConvertCode code) {
        throw ConvertReason{code,byte(begin),positions.size()+1};
    };
    if (!content) reject(ConvertCode::UnclosedDelimiter);
    const auto bytes=utf8_length(*content);
    if (!bytes) invalid();
    auto size=static_cast<std::size_t>(*bytes);
    if (crlf) {
        auto cursor=begin;
        for (auto line=content->find(L'\n');line!=Text::npos;line=content->find(L'\n',line+1)) {
            const auto end=source.find_first_of(L"\r\n",cursor);
            if (end==Text::npos) break;
            const bool pair=source.substr(end).starts_with(L"\r\n");
            if (pair) ++size;
            cursor=end+(pair?2:1);
        }
    }
    if (size>limits.max_formula_bytes || positions.size()>=limits.max_formulas) reject(ConvertCode::LimitExceeded);
    if (text::trim(*content).empty()) reject(ConvertCode::InvalidStructure);
    positions.push_back({begin,ranges?span(begin,literal,display):std::nullopt});
}
void SourceMap::ambiguous(std::size_t line) {
    throw ConvertReason{ConvertCode::AmbiguousTable,byte(line_start(line)),{}};
}
Position SourceMap::at(std::size_t number) const {
    if (!number || number>positions.size()) invalid();
    return positions[number-1];
}
} // namespace texhop::markdown
