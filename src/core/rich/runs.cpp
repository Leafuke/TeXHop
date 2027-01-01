#include "core/rich/runs.hpp"
#include <utility>

namespace texhop::rich {
namespace {
bool command(Text value,Text word) {
    for (auto i=value.find(word);i!=Text::npos;i=value.find(word,i+1)) {
        const auto next=i+word.size();
        if (next==value.size()) return true;
        if (const auto c=value[next]; !text::alpha(c) && !text::digit(c) && c!=L'_') return true;
    }
    return false;
}
bool simple_aligned(Text content) {
    constexpr Text begin=L"\\begin{aligned}",end=L"\\end{aligned}";
    content=text::trim(content);
    if (!content.starts_with(begin) || !content.ends_with(end) || content.size()<=begin.size()+end.size())
        return false;
    content.remove_prefix(begin.size());
    content.remove_suffix(end.size());
    return !text::trim(content).empty() && !content.contains(L'%') &&
           !command(content,L"\\begin") && !command(content,L"\\end");
}
} // namespace

void Runs::push(std::wstring value,const Style& style,bool br) {
    if (value.empty()) return;
    if (value.size()>max_cf_html_bytes-units || pending.size()>=budget::html_nodes) limit();
    units+=value.size();
    pending.push_back({std::move(value),style,br});
}
void Runs::aligned(std::vector<Segment> segments) {
    if (!pending.empty()) fail();
    pending=std::move(segments);
    flush(true);
}
void Runs::flush(bool joined) {
    if (pending.empty()) return;
    input.control.check();
    auto segments=std::exchange(pending,{});
    std::wstring run;
    run.reserve(std::exchange(units,0));
    for (const auto& segment:segments) run+=segment.value;
    const bool decorated=run.contains(L"\n\n");
    std::size_t cursor{},index{},offset{};
    const auto take=[&](std::size_t length,bool prose) {
        if (length>run.size()-cursor) fail();
        const auto initial=index<segments.size()?segments[index].style.script:Script::None;
        const auto start=cursor,until=start+length;
        std::vector<std::size_t> breaks;
        auto position=seen.position();
        while (cursor<until) {
            if (index>=segments.size()) fail();
            if (index%128==0) input.control.check();
            const auto& segment=segments[index];
            const auto& style=segment.style;
            const auto size=std::min(segment.value.size()-offset,until-cursor);
            const auto part=Text{segment.value}.substr(offset,size);
            if (tabs && style.cell && segment.br) tabs->boundary("br",{},position);
            if (prose) {
                if (segment.br) output.line_break();
                else {
                    // Ignore a formatting LF after an explicit break only
                    // when the original contains exactly one line break here.
                    const bool skip=decorated && !style.code && output.after_break() &&
                                    part.starts_with(L'\n') && seen.gap(position).one_break;
                    output.prose(skip?part.substr(1):part,style);
                }
            } else if (segment.br) breaks.push_back(cursor-start);
            else if (style.script!=initial && !text::trim(part).empty()) {
                const auto role=style.script==Script::None?initial:style.script;
                conflict(output.document.formulas.size()+1,role==Script::Sup?Conflict::Exponent:Conflict::Subscript);
            }
            if ((decorated || tabs) && !segment.br)
                for (auto c:part) if (!blank(c)) ++position;
            cursor+=size;
            offset+=size;
            if (offset==segment.value.size()) { ++index; offset=0; }
        }
        return breaks;
    };
    const auto match=[&](Text value) {
        if (value.empty()) return;
        take(value.size(),true);
        seen.match(value);
    };
    if (segments.front().style.code || run.find_first_of(L"$\\")==Text::npos) return match(run);
    const auto parsed=input.markdown.delimiters(run);
    for (const auto& [range,width,display]:parsed.items) {
        if (range.begin<cursor || range.end>run.size() || range.end<=range.begin ||
            (width!=1 && width!=2) || range.end-range.begin<2*width) fail();
        match(Text{run}.substr(cursor,range.begin-cursor));
        const auto literal=Text{run}.substr(range.begin,range.end-range.begin);
        const auto body=literal.substr(width,literal.size()-2*width);
        if (joined && (!display || literal!=run || !simple_aligned(body))) text::reject(ConvertCode::UnclosedDelimiter);
        if (index>=segments.size()) fail();
        const auto& style=segments[index].style;
        Atom atom;
        atom.mode=display;
        auto& f=atom.formula;
        f.tex=body;
        f.literal=text::utf8(literal);
        const auto breaks=take(literal.size(),false);
        seen.formula(atom,style.indent,breaks,joined);
        if (!breaks.empty() && !f.confirmed) mismatch();
        if (joined && f.literal.size()>input.limits.max_formula_bytes+4) limit();
        output.equation(std::move(f),style);
    }
    if (parsed.failure) text::reject(*parsed.failure);
    match(Text{run}.substr(cursor));
    if (cursor!=run.size()) fail();
}
} // namespace texhop::rich
