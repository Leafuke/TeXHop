#include "core/markdown/blocks.hpp"
#include "core/text.hpp"

namespace texhop::markdown {
namespace {
bool fence(Text row) {
    return row.starts_with(L"~~~") || row.starts_with(L"\x60\x60\x60");
}
bool starts_block(Text row) {
    if (fence(row) || row.starts_with(L'>')) return true;
    std::size_t n{};
    if (row.starts_with(L'#')) {
        while (n<row.size() && row[n]==L'#') ++n;
        return n<=6 && n<row.size() && text::space(row[n]);
    }
    while (n<row.size() && text::digit(row[n])) ++n;
    return n && n+1<row.size() && (row[n]==L'.' || row[n]==L')') && text::space(row[n+1]);
}

bool crosses_code(Text raw) {
    for (auto n=raw.find(L'\n');n!=Text::npos;n=raw.find(L'\n',n+1)) {
        auto line=raw.substr(n+1);
        while (!line.empty() && (line.front()==L' ' || line.front()==L'\t')) line.remove_prefix(1);
        if (fence(line) || line.starts_with(L"\n    ") || line.starts_with(L"\n\t")) return true;
    }
    return false;
}
bool alignment(Text cell) {
    cell=text::trim(cell);
    if (cell.starts_with(L':')) cell.remove_prefix(1);
    if (cell.ends_with(L':')) cell.remove_suffix(1);
    return !cell.empty() && cell.find_first_not_of(L'-')==Text::npos;
}
std::wstring unescape_pipes(Text value) {
    std::wstring result;
    result.reserve(value.size());
    for (std::size_t i=0;i<value.size();++i) {
        if (value[i]==L'\\' && i+1<value.size() && value[i+1]==L'|') ++i;
        result+=value[i];
    }
    while (!result.empty() && text::space(result.back())) result.pop_back();
    return result;
}
} // namespace

Continuation extend(Text row,Text closing,std::size_t& depth,const RenderControl& control) {
    if (starts_block(row)) return Continuation::Stop;
    const auto end=find_close(row,0,closing,depth,control);
    if (row.find(L"\\[")<end) return Continuation::Stop;
    return end==Text::npos?Continuation::Next:Continuation::Complete;
}
std::optional<std::size_t> block_end(Text raw,Text closing,const RenderControl& control) {
    std::size_t depth{};
    const auto end=find_close(raw,0,closing,depth,control);
    if (end==Text::npos || !text::trim(raw.substr(end+closing.size())).empty() || crosses_code(raw)) return {};
    return end;
}

std::optional<std::size_t> columns(Text separator,bool valid) {
    separator=text::trim(separator);
    // Also inspect a plausible separator if a pipe inside header math
    // prevented the original Markdown table rule from recognizing it.
    if (!valid && (!separator.contains(L'|') || separator.find_first_not_of(L"| \t:-")!=Text::npos))
        return {};
    const bool leading=separator.starts_with(L'|');
    const bool trailing=separator.ends_with(L'|');
    std::size_t width{};
    for (std::size_t left=0;;) {
        const auto stop=separator.find(L'|',left);
        if (!(leading && left==0) && !(trailing && left==separator.size())) {
            if (!valid && !alignment(separator.substr(left,stop==Text::npos?Text::npos:stop-left))) return {};
            ++width;
        }
        if (stop==Text::npos) break;
        left=stop+1;
    }
    if (!width) return {};
    return width;
}

std::optional<std::vector<Cell>> cells(Text row,std::size_t column,std::size_t width,const RenderControl& control) {
    while (!row.empty() && text::space(row.back())) row.remove_suffix(1);
    std::vector<Cell> result;
    std::size_t left=row.starts_with(L'|')?1:0;
    for (auto i=left;i<=row.size();++i) {
        if (i%4096==0) control.check();
        if (i<row.size() && (row[i]!=L'|' || (i && row[i-1]==L'\\'))) continue;
        if (i==row.size() && i==left) break;
        if (result.size()==width) return {};
        if (result.size()>=budget::xml_nodes) text::reject(ConvertCode::LimitExceeded);
        while (left<i && text::space(row[left])) ++left;
        const auto raw=row.substr(left,i-left);
        result.push_back({raw,column+left,unescape_pipes(raw)});
        left=i+1;
    }
    return result;
}
} // namespace texhop::markdown
