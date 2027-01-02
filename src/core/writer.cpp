#include "core/document.hpp"
#include "core/math/office.hpp"
#include "core/text.hpp"
#include <algorithm>
#include <array>
#include <charconv>
#include <map>

namespace texhop {
namespace {
using View=std::string_view;
using Line=Inline::Kind;
using Group=Block::Kind;

[[noreturn]] void invalid() { text::reject(ConvertCode::InvalidStructure); }
unsigned ordinal(View value) {
    if (value.empty() || value.size()>9) invalid();
    unsigned n{};
    const auto end=value.data()+value.size();
    const auto [next,error]=std::from_chars(value.data(),end,n);
    if (error!=std::errc{} || next!=end) invalid();
    return n;
}

class Writer {
    const Document& doc;
    const Limits& limits;
    const RenderControl& control;
    const FormulaBackend& backend;
    RenderOutput out;
    std::size_t seen{},source_bytes{},anchor_bytes{};
    bool anchors;
    std::vector<std::optional<unsigned>> ordinals;
    std::array<std::map<std::wstring,std::string>,2> rendered;

    ConvertReason reason(ConvertCode code,std::size_t number) const {
        if (!number || number>doc.formulas.size()) invalid();
        const auto offset=doc.formulas[number-1].rich ? std::nullopt : backend.input_byte(number);
        return {code,offset,number};
    }
    // WPS shares the primary prefix up to the first Office-specific edit.
    void append(View data,std::size_t number=0,View original={}) {
        if (data.size()>limits.max_output_bytes-out.html.size()) {
            if (number) throw reason(ConvertCode::LimitExceeded,number);
            text::reject(ConvertCode::LimitExceeded);
        }
        if (limits.native_math() && (!original.empty() || !out.wps_html.empty())) {
            if (out.wps_html.empty()) out.wps_html=out.html;
            const auto cells=original.empty()?data:original;
            if (cells.size()>limits.max_output_bytes-out.wps_html.size()) text::reject(ConvertCode::LimitExceeded);
            out.wps_html+=cells;
        }
        out.html+=data;
    }
    void prose(View value) {
        if (value.find_first_of("&<>\"")==View::npos) append(value);
        else append(text::escape(value));
    }
    void remember(const Formula& f,bool literal) {
        if (!anchors) return;
        if (!f.range || !f.native.empty()) {
            anchors=false;
            out.occurrences.clear();
            return;
        }
        if (f.range->begin>=f.range->end ||
            (!out.occurrences.empty() && f.range->begin<out.occurrences.back().range.end)) invalid();
        auto tex=text::utf8(text::trim(text::normalize_lines(f.tex)));
        if (tex.empty() || tex.contains('\0')) invalid();
        if (tex.size()>limits.max_input_bytes-anchor_bytes || tex.size()>limits.max_formula_bytes)
            text::reject(ConvertCode::LimitExceeded);
        anchor_bytes+=tex.size();
        out.occurrences.push_back({*f.range,f.display,literal,std::move(tex)});
    }
    void retain(const Formula& f) {
        // Never substitute a hidden attribute or unverified visual assertion
        // when the selected formula cannot be parsed.
        if (f.rich && (!f.confirmed || f.evidence))
            throw ConvertReason{ConvertCode::SourceMismatch,{},seen};
        if (!out.report.first_issue) out.report.first_issue=reason(ConvertCode::ParseFailed,seen);
        ++out.report.literal;
        remember(f,true);
        const auto escaped=text::escape(f.literal);
        std::string value;
        if (f.display) value="<p>";
        for (std::size_t i=0;i<escaped.size();++i) {
            const auto c=escaped[i];
            if (c=='\r' || c=='\n') {
                if (c=='\r' && i+1<escaped.size() && escaped[i+1]=='\n') ++i;
                value+="<br />";
            } else value+=c;
        }
        if (f.display) value+="</p>";
        append(value,seen);
    }
    void verify(const Formula& f,View markup) const {
        if (!f.evidence) return;
        if (f.native.empty() || !f.evidence->has_source) {
            backend.verify(seen,f,markup,nullptr);
            return;
        }
        const auto expected=backend.typeset(f,f.evidence->visual.has_value());
        if (!expected) {
            const auto code=expected.error();
            throw reason(code==ConvertCode::ParseFailed?ConvertCode::UnsupportedRich:code,seen);
        }
        backend.verify(seen,f,markup,&*expected);
    }
    void formula(std::size_t number,bool display) {
        control.check();
        if (number!=++seen || seen>doc.formulas.size()) invalid();
        const Formula& f=doc.formulas[seen-1];
        if (f.display!=display || f.rich!=(doc.path==InputPath::Rich) ||
            (!f.evidence && !f.native.empty()) || (!f.rich && f.evidence) ||
            (f.evidence && f.evidence->visual && f.native.empty())) invalid();
        const auto bytes=utf8_length(f.tex);
        if (!bytes || !*bytes) invalid();
        if (static_cast<std::size_t>(*bytes)>limits.max_formula_bytes || f.native.size()>limits.max_formula_bytes)
            throw reason(ConvertCode::LimitExceeded,number);
        auto& cache=rendered[display?1:0];
        std::string fresh;
        View markup;
        if (!f.native.empty()) {
            ++out.report.preserved;
            markup=f.native;
        } else if (const auto it=cache.find(f.tex);it!=cache.end()) {
            markup=it->second;
        } else {
            auto result=backend.typeset(f,false);
            if (!result) {
                if (result.error()==ConvertCode::ParseFailed && !f.literal.empty()) return retain(f);
                throw reason(result.error(),number);
            }
            fresh=std::move(result->markup);
            markup=fresh;
            // Formula-local macros make successful renderings deterministic.
            // Cache small values only. Verify and charge each occurrence below.
            if (cache.size()<64 && f.tex.size()<=1024 && utf16_length(markup).value_or(8193)<=8192)
                cache.emplace(f.tex,fresh);
        }
        if (markup.empty()) invalid();
        verify(f,markup);
        remember(f,false);
        const bool has_tex=f.native.empty() || f.evidence->has_source;
        if (limits.native_math()) {
            const View literal=has_tex ? View{f.literal} : View{};
            if (literal.size()>limits.max_input_bytes-source_bytes) text::reject(ConvertCode::LimitExceeded);
            if (literal.contains('\0') || !valid_utf8(literal)) invalid();
            out.sources.push_back({number,std::string{literal}});
            source_bytes+=literal.size();
        }
        std::optional<std::string> word;
        if (has_tex) {
            if (markup.contains("<mtable "))
                word=math::for_word(math::prepare(f.tex,display),markup,control);
            const View adapted=word ? View{*word} : markup;
            if (auto grouped=math::group_for_word(adapted,control)) word=std::move(grouped);
        }
        if (word) append(*word,number,markup);
        else append(markup,number);
        ++(display?out.display_count:out.inline_count);
    }
    void line(const std::vector<Inline>& parts,bool paragraph) {
        int depth{};
        bool opened=false;
        for (std::size_t i=0;i<parts.size();++i) {
            if (i%256==0) control.check();
            const auto& t=parts[i];
            if (t.kind==Line::Display) {
                if (!paragraph || depth) throw reason(ConvertCode::InvalidStructure,t.number);
                if (opened) append("</p>");
                formula(t.number,true);
                opened=false;
                continue;
            }
            const bool left=i && parts[i-1].kind==Line::Display;
            const bool right=i+1<parts.size() && parts[i+1].kind==Line::Display;
            if (t.kind==Line::SoftBreak && (left || right)) continue;
            if (t.kind==Line::Text && (t.value.empty() ||
                (left && right && text::trim(text::wide(t.value)).empty()))) continue;
            if (paragraph && !opened) {
                append("<p>");
                opened=true;
            }
            switch (t.kind) {
            case Line::LinkOpen: ++depth; break;
            case Line::LinkClose: --depth; break;
            case Line::Text: case Line::Image: prose(t.value); break;
            case Line::Code: append("<code>"+text::escape(t.value)+"</code>"); break;
            case Line::SoftBreak: case Line::HardBreak: append("<br />"); break;
            case Line::Equation: formula(t.number,false); break;
            case Line::MarkOpen: case Line::MarkClose:
                if (t.value!="strong" && t.value!="em" && t.value!="s") invalid();
                depth+=t.kind==Line::MarkOpen?1:-1;
                append((t.kind==Line::MarkOpen?"<":"</")+t.value+">");
                break;
            default: invalid();
            }
            if (depth<0) invalid();
        }
        if (depth) invalid();
        if (opened) append("</p>");
    }
    void tag(const Block& block) {
        static constexpr auto allowed=std::to_array<View>({
            "h1","h2","h3","h4","h5","h6","ol","ul","li","blockquote","table","thead","tbody","tr","th","td"
        });
        const auto& name=block.value;
        const bool open=block.kind==Group::Open;
        if (!std::ranges::contains(allowed,name)) invalid();
        std::string attr;
        unsigned start=1;
        if (open && name=="ol" && !block.ordinal.empty()) {
            start=ordinal(block.ordinal);
            attr=" start=\""+block.ordinal+"\"";
        }
        // Checked fallbacks retain restarts. Ordinary Markdown uses the
        // renderer's automatic numbering after the first item.
        if (doc.path==InputPath::Reflow || (limits.compare_sources && !control.rich)) {
            if (name=="ol" || name=="ul") {
                if (open) ordinals.push_back(name=="ol"?std::optional{start}:std::nullopt);
                else {
                    if (ordinals.empty()) invalid();
                    ordinals.pop_back();
                }
            }
            if (open && name=="li" && !ordinals.empty() && ordinals.back()) {
                const auto actual=ordinal(block.ordinal);
                if (actual!=*ordinals.back()) attr=" value=\""+std::to_string(actual)+"\"";
                ordinals.back()=actual+1;
            }
        }
        append((open?"<":"</")+name+attr+">");
    }
public:
    Writer(const Document& d,const Limits& l,const RenderControl& c,const FormulaBackend& b)
        :doc(d),limits(l),control(c),backend(b),
         anchors(l.compare_sources || d.has_objects || d.proof==SourceProof::UnicodeOnly) {
        out.html.reserve(std::min(d.text_bytes,l.max_output_bytes));
        out.report.path=d.path;
        out.report.has_objects=d.has_objects;
        out.report.proof=d.proof;
    }

    RenderOutput render() {
        const auto& blocks=doc.blocks;
        for (std::size_t i=0;i<blocks.size();++i) {
            if (i%256==0) control.check();
            const auto& block=blocks[i];
            const bool rich=block.kind==Group::RichMarkup || block.kind==Group::RichEquation;
            if (rich!=(doc.path==InputPath::Rich)) invalid();
            if (block.kind==Group::Open && block.value=="p") {
                if (i+2>=blocks.size() || blocks[i+1].kind!=Group::Line ||
                    blocks[i+2].kind!=Group::Close || blocks[i+2].value!="p") invalid();
                line(blocks[i+1].children,true);
                i+=2;
                continue;
            }
            switch (block.kind) {
            case Group::Line: line(block.children,false); break;
            case Group::Code: append("<pre><code>"+text::escape(block.value)+"</code></pre>"); break;
            case Group::Rule: append("<hr />"); break;
            case Group::Display: formula(block.number,true); break;
            case Group::RichMarkup:
                if (doc.path!=InputPath::Rich) invalid();
                append(block.value);
                break;
            case Group::RichEquation:
                if (doc.path!=InputPath::Rich || seen>=doc.formulas.size()) invalid();
                formula(block.number,doc.formulas[seen].display);
                break;
            case Group::Open: case Group::Close: tag(block); break;
            }
        }
        const auto valid=out.inline_count+out.display_count;
        if (seen!=doc.formulas.size() || seen!=valid+out.report.literal || !ordinals.empty()) invalid();
        if (valid==out.report.preserved && !(limits.native_math() && valid) && (!doc.dual || out.report.literal)) {
            if (out.report.first_issue) throw *out.report.first_issue;
            text::reject(ConvertCode::AlreadyStructured);
        }
        return std::move(out);
    }
};
} // namespace

RenderOutput write_document(const Document& doc,const Limits& limits,const RenderControl& control,
                            const FormulaBackend& backend) {
    if (doc.formulas.empty()) text::reject(ConvertCode::NoMath);
    if (doc.formulas.size()>limits.max_formulas) text::reject(ConvertCode::LimitExceeded);
    if (doc.proof==SourceProof::UnicodeOnly && doc.path!=InputPath::Rich) invalid();
    control.found_math();
    control.check();
    return Writer(doc,limits,control,backend).render();
}
} // namespace texhop
