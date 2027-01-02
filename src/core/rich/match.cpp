#include "core/rich/match.hpp"
#include <utility>

namespace texhop::rich {
namespace {
bool same_wrapped(Text source,Text printed,Breaks breaks={}) {
    if (source==printed) return true;
    if (source.size()!=printed.size() || printed.contains(L'%')) return false;
    for (std::size_t i=0;i<source.size();++i) {
        if (source[i]==printed[i]) continue;
        if (source[i]!=L' ') return false;
        if (printed[i]==0xa0) continue;
        if (printed[i]!=L'\n' || std::ranges::binary_search(breaks,i)) return false;
    }
    return true;
}
bool matches_indent(Text source,Text literal,std::size_t indent) {
    std::size_t i{};
    for (auto c:literal) {
        if (i==source.size() || source[i++]!=c) return false;
        if (c==L'\n') for (std::size_t j=0;j<indent;++j)
            if (i==source.size() || source[i++]!=L' ') return false;
    }
    return i==source.size();
}
bool newline(Text value) { return value.find_first_of(L"\r\n")!=Text::npos; }
} // namespace

std::size_t Correspondence::offset(std::size_t to) {
    if (to>input.size()) mismatch();
    if (to<mapped) { raw=0; mapped=0; }
    while (mapped<to && raw<source.size()) {
        if (!blank(source[raw])) ++mapped;
        ++raw;
    }
    return raw;
}
// Empty items and explicit breaks may all point at the same long stretch
// of whitespace. Classify it once, without advancing the visible cursor.
const Gap& Correspondence::gap(std::size_t position) {
    const auto begin=offset(position);
    if (cached.begin==begin) return cached;
    cached=Gap{begin,begin};
    while (cached.end<source.size() && blank(source[cached.end])) {
        const auto c=source[cached.end];
        if (c==L'\r' || c==L'\n') cached.line=cached.end;
        if (c==L'\t' && cached.tab==Text::npos) cached.tab=cached.end;
        ++cached.end;
    }
    if (cached.line==Text::npos) return cached;
    auto i=begin;
    const auto spaces=[&] { while (i<cached.end && one_of(source[i],L' ',L'\t')) ++i; };
    spaces();
    if (i<cached.end && one_of(source[i],L'\r',L'\n')) {
        i+=source.substr(i).starts_with(L"\r\n")?2:1;
        spaces();
        cached.one_break=i==source.size() || !text::space(source[i]);
    }
    return cached;
}
void Correspondence::match(Text value) {
    auto end=pos;
    for (auto c:value) {
        if (blank(c)) continue;
        if (end==input.size() || input[end]!=c) mismatch();
        ++end;
    }
    pos=end;
}
void Correspondence::boundary(EdgeKind mark) {
    if (!grid || mark==EdgeKind::None) return;
    if (edge==grid->size()) mismatch();
    const auto& expected=(*grid)[edge++];
    if (expected.kind!=mark || expected.pos!=pos) mismatch();
}
void Correspondence::finish() const {
    if (pos!=input.size() || (grid && edge!=grid->size())) mismatch();
}

// A list marker must belong to this item, not to a sign, decimal or the
// beginning of its literal body. Compact CJK numbering needs no space.
Text Correspondence::bullet(const Node& item,std::optional<unsigned> number) {
    const auto tail=source.substr(gap(pos).end,12);
    if (tail.empty()) return {};
    std::size_t length=1;
    unsigned ordinal{};
    const bool ordered=text::digit(tail.front());
    if (ordered) {
        std::size_t i{};
        while (i<tail.size() && i<9 && text::digit(tail[i])) {
            ordinal=ordinal*10+(tail[i]-L'0');
            ++i;
        }
        if (i==tail.size() || !one_of(tail[i],L'.',L')') ||
            (i+1<tail.size() && text::digit(tail[i+1]))) return {};
        length=i+1;
    } else if (!Text{L"•◦▪"}.contains(tail.front()) &&
               !(Text{L"*+-"}.contains(tail.front()) && tail.size()>1 && text::space(tail[1]))) return {};
    const auto mark=tail.substr(0,length);
    const auto contents=folded(visible_text(item));
    if (contents.starts_with(mark) && Text{input}.substr(pos).starts_with(contents)) return {};
    if (!item.parent || (ordered?(item.parent->name!="ol" || number!=ordinal):item.parent->name!="ul"))
        mismatch();
    return mark;
}
std::size_t Correspondence::list_indent(Text mark,View parent) {
    if (mark.empty()) return 0;
    const bool ordered=parent=="ol" && text::digit(mark.front());
    if (!ordered && !(parent=="ul" && (mark==L"-" || mark==L"*"))) return 0;
    const auto end=offset(pos);
    if (end<mark.size()) return 0;
    const auto start=end-mark.size();
    if (source.substr(start,mark.size())!=mark) return 0;
    auto line=start,body=end;
    while (line && source[line-1]==L' ') --line;
    while (body<source.size() && source[body]==L' ') ++body;
    if ((line && !one_of(source[line-1],L'\r',L'\n')) || start-line>3 || body==end ||
        body-end>4 || body==source.size() || text::space(source[body])) return 0;
    return body-line;
}

Correspondence::Match Correspondence::longest_match(Atom& atom) {
    auto& f=atom.formula;
    const auto tail=Text{input}.substr(pos);
    f.display=atom.mode.value_or(tail.starts_with(L"\\[") || tail.starts_with(L"$$") ||
        (!tail.starts_with(L"\\(") && !tail.starts_with(L"$") && atom.block_element));
    // All variants are anchored at the same offset. Never search past
    // another expression, even when the two expressions have identical TeX.
    Match longest;
    const auto consider=[&](Text value,Spelling spelling=Spelling::Visible) {
        const auto key=folded(value);
        if (key.empty() || key.size()<longest.length || !tail.starts_with(key)) return;
        if (key.size()>longest.length || spelling>longest.spelling) longest={key.size(),spelling};
    };
    if (f.native.empty() || !f.literal.empty() ||
        (f.tex.size()==1 && (text::alpha(f.tex.front()) || text::digit(f.tex.front())))) {
        const auto tex=normalized(f.tex);
        if (f.display) { consider(L"\\["+tex+L"\\]",Spelling::Delimited); consider(L"$$"+tex+L"$$",Spelling::Delimited); }
        else { consider(L"\\("+tex+L"\\)",Spelling::Delimited); consider(L"$"+tex+L"$",Spelling::Delimited); }
    }
    if (!f.native.empty()) {
        can_reflow=false;
        if (f.native.size()>budget::formula_bytes) limit();
        if (!f.evidence) fail();
        f.evidence->native_shape=markup_shape(f.native,parser);
    }
    if (f.evidence && (f.evidence->native_shape || f.evidence->scripted)) {
        const auto& e=*f.evidence;
        auto projection=unicode_projection(e.native_shape?*e.native_shape:e.visible_shape);
        consider(projection);
        std::ranges::replace(projection,L'-',L'−');
        consider(projection);
    }
    const bool bare=atom.visible && !atom.visible->empty() && !unpack(*atom.visible).display;
    if (bare) consider(*atom.visible);
    if (f.evidence && !f.evidence->annotation.empty()) {
        const auto& e=*f.evidence;
        consider(e.annotation,unpack(e.annotation).display?Spelling::Delimited:Spelling::Source);
        if (!e.flat.empty() && atom.visible && !atom.visible->empty() && folded(e.flat)!=folded(e.annotation))
            consider(e.flat+e.annotation+*atom.visible);
    }
    if (f.native.empty() && bare) consider(f.tex,Spelling::Source);
    if (!longest.length) mismatch();
    return longest;
}

void Correspondence::confirm(Atom& atom,std::size_t indent,Breaks breaks,bool joined,Utf16Range range,Spelling spelling) {
    auto& f=atom.formula;
    const auto left=range.begin,right=range.end;
    while (range.begin<right && blank(source[range.begin])) ++range.begin;
    const auto selected=source.substr(range.begin,right-range.begin);
    if (joined) {
        if (left && !newline(source.substr(left,range.begin-left))) mismatch();
        auto after=right;
        while (after<source.size() && one_of(source[after],L' ',L'\t')) ++after;
        if (after<source.size() && !one_of(source[after],L'\r',L'\n')) mismatch();
    }
    // List continuations may include the exact content column removed by
    // Markdown. Reconstruct it only for the comparison; preserve the original.
    const auto literal=text::wide(f.literal);
    Text comparison=selected;
    if (indent && f.display && !literal.empty() && !f.evidence && !selected.contains(L'%') &&
        newline(selected) && matches_indent(normalized(selected),normalized(literal),indent)) {
        const auto bytes=utf8_length(selected);
        if (!bytes || static_cast<std::size_t>(*bytes)>limits.max_formula_bytes+4) limit();
        comparison=literal;
    }
    auto raw_source=unpack(comparison);
    // Folding locates a candidate, but cannot create delimiters out of
    // separate characters or authorize a change inside TeX text.
    if (!raw_source.display) {
        if (spelling==Spelling::Delimited ||
            (spelling==Spelling::Source && raw_source.tex!=normalized(f.tex))) mismatch();
        can_reflow=false;
        return;
    }
    if (*raw_source.display!=f.display) mismatch();
    if (!literal.empty() || spelling==Spelling::Delimited) {
        const auto html_tex=normalized(f.tex);
        if (!breaks.empty()) {
            if (!same_wrapped(normalized(comparison),literal,breaks)) mismatch();
        } else if (raw_source.tex!=html_tex && (atom.visible || !same_wrapped(raw_source.tex,html_tex))) mismatch();
        if (raw_source.tex!=html_tex) f.tex=std::move(raw_source.tex);
    }
    f.confirmed=true;
    f.range=range;
    if (f.native.empty()) f.literal=text::utf8(selected);
}
void Correspondence::formula(Atom& atom,std::size_t indent,Breaks breaks,bool joined) {
    boundary(EdgeKind::Math);
    const auto [length,spelling]=longest_match(atom);
    const auto left=offset(pos);
    pos+=length;
    confirm(atom,indent,breaks,joined,{left,offset(pos)},spelling);
    boundary(EdgeKind::MathEnd);
}
} // namespace texhop::rich
