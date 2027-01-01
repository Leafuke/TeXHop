#include "core/omml/presentation.hpp"
#include <algorithm>
#include <array>
#include <charconv>
#include <windows.h>
#include <shlwapi.h>
#include <xmllite.h>
#include <wrl/client.h>

namespace texhop::omml {
namespace {
using View=std::string_view;
constexpr View types=R"(<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types"><Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/><Override PartName="/word/document.xml" ContentType="application/vnd.openxmlformats-officedocument.wordprocessingml.document.main+xml"/>)";
constexpr View rels=R"(<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">)";
constexpr View main_rel=R"(<Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument" Target="word/document.xml"/>)";
constexpr View start=R"(<w:document xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main" xmlns:m="http://schemas.openxmlformats.org/officeDocument/2006/math" xmlns:r="http://schemas.openxmlformats.org/officeDocument/2006/relationships"><w:body>)";

// Parse generated parts a second time independently of the source tree.
// All names are fixed by the writers. Values from the tree are XML escaped.
std::size_t inspect_xml(View xml,const engine::Context& control) {
    using Microsoft::WRL::ComPtr;
    ComPtr<IStream> stream;
    stream.Attach(SHCreateMemStream(reinterpret_cast<const BYTE*>(xml.data()),static_cast<UINT>(xml.size())));
    ComPtr<IXmlReader> reader;
    require(stream && SUCCEEDED(CreateXmlReader(IID_PPV_ARGS(&reader),nullptr)) &&
        SUCCEEDED(reader->SetProperty(XmlReaderProperty_DtdProcessing,DtdProcessing_Prohibit)) &&
        SUCCEEDED(reader->SetProperty(XmlReaderProperty_MaxElementDepth,512)) &&
        SUCCEEDED(reader->SetInput(stream.Get())));
    HRESULT hr{};
    XmlNodeType type{};
    std::size_t count{};
    while ((hr=reader->Read(&type))==S_OK) {
        check(control);
        if (type!=XmlNodeType_Element) continue;
        const wchar_t* name{};
        if (FAILED(reader->GetQualifiedName(&name,nullptr)) || !name)
            throw ConvertReason{ConvertCode::InvalidStructure,{},{}};
        if (std::wstring_view(name)==L"m:oMath") ++count;
    }
    require(hr==S_FALSE);
    return count;
}

} // namespace

std::string checked_zip(std::span<const ZipPart> parts,std::string_view main_part,
                        std::size_t count,const engine::Context& control,std::size_t limit) {
    budget(limit>=22 && limit<=Buffer::capacity);
    std::size_t remaining=limit-22;
    for (const auto& part:parts) {
        const auto bytes=part.data.size()+76+2*part.name.size();
        budget(bytes<=remaining);
        remaining-=bytes;
        require(inspect_xml(part.data,control)==(part.name==main_part?count:0));
    }
    check(control);
    auto archive=stored_zip(parts,control.stop);
    require(archive.size()==limit-remaining);
    return archive;
}

namespace {
// These values have already passed the XHTML allowlist.
unsigned number(View digits,unsigned fallback=1) {
    if (digits.empty()) return fallback;
    unsigned n{};
    const auto [end,ec]=std::from_chars(digits.data(),digits.data()+digits.size(),n);
    require(ec==std::errc{} && end==digits.data()+digits.size());
    return n;
}
View css(View declarations,View key) {
    while (!declarations.empty()) {
        auto semi=declarations.find(';');
        const auto item=declarations.substr(0,semi);
        if (item.starts_with(key)) return item.substr(key.size());
        if (semi==View::npos) break;
        declarations.remove_prefix(semi+1);
    }
    return {};
}

class Document : public Buffer {
    engine::Output& output;
    const engine::Context& control;
    const Limits& limits;
    bool writer;
    std::optional<Presentation> slides;
    bool open{};
    std::size_t last_properties{},next{};
    Buffer relationships,definitions,numbers;
    unsigned links{},lists{},pending_number{},depth{},quote{};
    std::optional<unsigned> ordinal;
    void start_paragraph(View spacing={},bool rule=false) {
        if (open) return;
        open=true;
        if (slides) slides->start_paragraph(quote+depth,rule,pending_number!=0,ordinal);
        if (writer) start_word_paragraph(spacing,rule);
        pending_number=0;
    }
    void start_word_paragraph(View spacing={},bool rule=false) {
        add("<w:p><w:pPr>");
        if (pending_number) {
            add("<w:numPr><w:ilvl w:val=\"0\"/><w:numId w:val=\"");
            add(std::to_string(pending_number));add("\"/></w:numPr>");
        }
        if (rule) add("<w:pBdr><w:bottom w:val=\"single\" w:sz=\"4\" w:color=\"auto\"/></w:pBdr>");
        if (!spacing.empty()) {
            add("<w:spacing");
            for (bool before:{true,false}) {
                auto value=css(spacing,before?"margin-top:":"margin-bottom:");
                if (value.empty()) continue;
                add(before?" w:before=\"":" w:after=\"");
                add(std::to_string(number(value.substr(0,value.size()-2))*20));add("\"");
            }
            add("/>");
        }
        if (quote || depth) {
            add("<w:ind w:left=\"");add(std::to_string((quote+depth)*360));add("\"/>");
        }
        last_properties=xml.size();
        add("</w:pPr>");
    }
    void finish_paragraph() {
        if (!open) return;
        if (slides) slides->finish_paragraph();
        if (writer) add("</w:p>");
        open=false;
    }
    void run(View s,const Style& style) {
        start_paragraph();
        if (slides) slides->run(s,style);
        if (!writer) return;
        if (style.link) {add("<w:hyperlink r:id=\"link");add(std::to_string(style.link));add("\">");}
        add("<w:r><w:rPr>");
        if (style.bold) add("<w:b/>");
        if (style.italic) add("<w:i/>");
        if (style.strike) add("<w:strike/>");
        if (style.underline) add("<w:u w:val=\"single\"/>");
        if (style.code) add("<w:rFonts w:ascii=\"Consolas\" w:hAnsi=\"Consolas\"/>");
        if (!style.color.empty()) {add("<w:color w:val=\"");text(style.color);add("\"/>");}
        if (!style.fill.empty()) {add("<w:shd w:val=\"clear\" w:fill=\"");text(style.fill);add("\"/>");}
        if (style.size) {add("<w:sz w:val=\"");add(std::to_string(style.size));add("\"/>");}
        if (!style.script.empty()) {
            add(style.script=="sup"?"<w:vertAlign w:val=\"superscript\"/>":"<w:vertAlign w:val=\"subscript\"/>");
        }
        add("</w:rPr>");
        while (!s.empty()) {
            const auto end=s.find_first_of("\n\t");
            if (end) {add("<w:t xml:space=\"preserve\">");text(s.substr(0,end));add("</w:t>");}
            if (end==View::npos) break;
            add(s[end]=='\t'?"<w:tab/>":"<w:br/>");
            s.remove_prefix(end+1);
        }
        add("</w:r>");
        if (style.link) add("</w:hyperlink>");
    }
    void formula(const Node& n,const Style& style) {
        require(next<output.sources.size());
        const auto& source=output.sources[next++];
        auto& r=output.report;
        const bool display=n.attr("display")=="block";
        if (display) finish_paragraph();
        start_paragraph();
        try {
            const auto math=equation(n,control);
            if (writer) add(math);
            if (slides) slides->formula(math);
            ++r.wps_count;
        } catch (const Unsupported&) {
            if (source.literal.empty()) throw ConvertReason{ConvertCode::WpsUnsupported,{},source.number};
            if (!r.wps_literal++) r.first_wps_issue=source.number;
            // Text nodes already passed XML newline normalization. A literal
            // comes straight from the original Unicode source and may use CRLF.
            if (!source.literal.contains('\r')) run(source.literal,style);
            else {
                std::string normalized;
                normalized.reserve(source.literal.size());
                char last{};
                for (auto c:source.literal) {
                    if (last!='\r' || c!='\n') normalized+=c=='\r' ? '\n' : c;
                    last=c;
                }
                run(normalized,style);
            }
        }
        if (display) finish_paragraph();
    }
    // Give each independent list its own numbering stream. A value override
    // starts a new one so subsequent siblings continue at the right number.
    unsigned numbering(bool ordered,unsigned first) {
        if (!writer) return ++lists;
        const auto id=std::to_string(++lists);
        definitions.add("<w:abstractNum w:abstractNumId=\""+id+"\"><w:multiLevelType w:val=\"singleLevel\"/>"
                        "<w:lvl w:ilvl=\"0\"><w:start w:val=\""+std::to_string(first)+"\"/>");
        definitions.add(ordered?"<w:numFmt w:val=\"decimal\"/><w:lvlText w:val=\"%1.\"/>":
                                "<w:numFmt w:val=\"bullet\"/><w:lvlText w:val=\"•\"/>");
        definitions.add("<w:lvlJc w:val=\"left\"/><w:pPr><w:ind w:left=\""+
                        std::to_string((quote+depth)*360)+"\" w:hanging=\"360\"/></w:pPr></w:lvl></w:abstractNum>");
        numbers.add("<w:num w:numId=\""+id+"\"><w:abstractNumId w:val=\""+id+"\"/></w:num>");
        return lists;
    }
    void list(const Node& n,Style style) {
        finish_paragraph();
        ++depth;
        const bool ordered=n.tag=="ol";
        unsigned id{},position=number(n.attr("start"));
        for (const auto& item:n.children) {
            require(item.tag=="li");
            const auto value=item.attr("value");
            if (!value.empty()) position=number(value);
            if (!id || !value.empty()) id=numbering(ordered,position);
            ordinal=ordered ? std::optional{position++} : std::nullopt;
            pending_number=id;
            for (const auto& child:item.children) {
                if (pending_number && (child.tag=="ol" || child.tag=="ul" || child.tag=="table")) start_paragraph();
                visit(child,style);
            }
            if (pending_number) start_paragraph();
            finish_paragraph();
        }
        --depth;
    }
    void table(const Node& n,Style style) {
        finish_paragraph();
        struct Cell {const Node* node; unsigned width;};
        struct Span {unsigned left{},width{};};
        std::array<Span,63> carry{};
        std::vector<std::vector<Cell>> grid;
        unsigned columns{};
        const auto row=[&](const Node& tr) {
            check(control);
            require(tr.tag=="tr");
            auto& cells=grid.emplace_back();
            unsigned at{};
            auto advance=[&] {
                while (at<carry.size() && carry[at].left) {
                    auto& span=carry[at];
                    require(span.width>0);
                    cells.push_back({nullptr,span.width});
                    for (unsigned i=0;i<span.width;++i) --carry[at+i].left;
                    at+=span.width;
                }
            };
            for (const auto& td:tr.children) {
                require(td.tag=="td" || td.tag=="th");
                advance();
                const auto width=number(td.attr("colspan")),height=number(td.attr("rowspan"));
                require(width && height && width<=carry.size()-at);
                for (unsigned i=0;i<width;++i) {
                    require(!carry[at+i].left);
                    carry[at+i]={height-1,i?0:width};
                }
                cells.push_back({&td,width});
                at+=width;
            }
            advance();
            require(at && (!columns || at==columns));
            columns=at;
            budget(columns*grid.size()<=32768);
        };
        for (const auto& group:n.children) {
            if (group.tag=="tr") row(group);
            else {
                require(group.tag=="thead" || group.tag=="tbody" || group.tag=="tfoot");
                for (const auto& tr:group.children) row(tr);
            }
        }
        require(columns && std::ranges::none_of(carry,[](const Span& s){return s.left!=0;}));
        if (writer) {
            add("<w:tbl><w:tblPr><w:tblW w:type=\"pct\" w:w=\"5000\"/><w:tblBorders>");
            for (auto edge:{"top","left","bottom","right","insideH","insideV"}) {
                add("<w:");add(edge);add(" w:val=\"single\" w:sz=\"4\" w:color=\"auto\"/>");
            }
            add("</w:tblBorders></w:tblPr><w:tblGrid>");
            for (unsigned i=0;i<columns;++i) {
                add("<w:gridCol w:w=\"");add(std::to_string(8400/columns));add("\"/>");
            }
            add("</w:tblGrid>");
        }
        for (const auto& line:grid) {
            check(control);
            if (writer) add("<w:tr>");
            if (slides) slides->begin_row();
            for (const auto& [td,width]:line) {
                if (writer) {
                    add("<w:tc><w:tcPr>");
                    if (width>1) {add("<w:gridSpan w:val=\"");add(std::to_string(width));add("\"/>");}
                    if (!td) add("<w:vMerge/>");
                    else if (number(td->attr("rowspan"))>1) add("<w:vMerge w:val=\"restart\"/>");
                    add("</w:tcPr>");
                }
                if (slides) slides->cell(width);
                last_properties=0;
                if (td) {
                    auto cell=style;
                    if (td->tag=="th") cell.bold=true;
                    for (const auto& child:td->children) visit(child,cell);
                }
                if (writer && !last_properties) start_paragraph();
                finish_paragraph();
                if (writer) add("</w:tc>");
            }
            if (writer) add("</w:tr>");
            if (slides) slides->end_row();
        }
        if (writer) add("</w:tbl>");
        last_properties=0;
    }
    void visit(const Node& n,Style style) {
        check(control);
        const auto& tag=n.tag;
        if (tag.empty()) { run(n.text,style); return; }
        if (tag=="math") {formula(n,style);return;}
        if (tag=="br") {
            start_paragraph();
            if (writer) add("<w:r><w:br/></w:r>");
            if (slides) slides->line_break();
            return;
        }
        const bool heading=tag.size()==2 && tag[0]=='h' && tag[1]>='1' && tag[1]<='6';
        const bool block=heading || tag=="p" || tag=="pre" || tag=="blockquote";
        if (block) finish_paragraph();
        if (heading) {style.bold=true;style.size=40-3*(tag[1]-'0');}
        if (tag=="strong") style.bold=true;
        if (tag=="em") style.italic=true;
        if (tag=="u") style.underline=true;
        if (tag=="s") style.strike=true;
        if (tag=="code" || tag=="pre") style.code=true;
        if (tag=="sup" || tag=="sub") style.script=tag;
        if (tag=="ol" || tag=="ul") {list(n,style);return;}
        if (tag=="table") {table(n,style);return;}
        if (tag=="hr") {finish_paragraph();start_paragraph({},true);finish_paragraph();return;}
        if (tag=="a") {
            // href has passed the same absolute HTTPS policy as Word.
            style.link=++links;
            style.underline=true;
            relationships.add("<Relationship Id=\"link"+std::to_string(links)+
                "\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/hyperlink\" Target=\"");
            relationships.text(n.attr("href"));
            relationships.add("\" TargetMode=\"External\"/>");
        }
        const auto decl=n.attr("style");
        if (tag=="span") {
            if (auto value=css(decl,"color:#");!value.empty()) style.color=value;
            if (auto value=css(decl,"background-color:#");!value.empty()) style.fill=value;
            if (auto value=css(decl,"font-size:");!value.empty()) style.size=value=="85%"?19:26;
        }
        if (tag=="blockquote") ++quote;
        if (tag=="p" || heading) start_paragraph(decl);
        for (const auto& c:n.children) visit(c,style);
        if (tag=="blockquote") --quote;
        if (block) finish_paragraph();
    }
public:
    Document(engine::Output& o,const engine::Context& ctx,const Limits& flags)
        :output(o),control(ctx),limits(flags),writer(flags.wps) {
        if (flags.wpp) slides.emplace();
    }
    Packages build(const Node& root) {
        if (writer) add(start);
        for (const auto& c:root.children) visit(c,{});
        finish_paragraph();
        const auto& report=output.report;
        if (!report.wps_count) throw ConvertReason{ConvertCode::WpsUnsupported,{},report.first_wps_issue};
        require(next==output.sources.size() && next==report.wps_count+report.wps_literal);
        Packages result;
        // The drawing shares hyperlink IDs only, never Word numbering parts.
        if (slides) result.presentation=slides->build(relationships.xml,report.wps_count,control,limits.max_output_bytes);
        if (writer) result.writer=docx(report.wps_count);
        return result;
    }
private:
    std::string docx(std::size_t count) {
        // A terminal Word table needs a closing paragraph. Do not add a
        // corresponding empty line to the presentation text.
        if (!last_properties) {
            start_word_paragraph();
            add("</w:p>");
        }
        // WPS treats a full document's final paragraph mark as pasted text.
        xml.insert(last_properties,"<w:doNotImportParagraphEnd/>");
        budget(xml.size()<=capacity);
        add("</w:body></w:document>");
        std::vector<ZipPart> parts;
        std::string declarations(types);
        if (lists) {
            declarations+=R"(<Override PartName="/word/numbering.xml" ContentType="application/vnd.openxmlformats-officedocument.wordprocessingml.numbering+xml"/>)";
            relationships.add(R"(<Relationship Id="numbering" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/numbering" Target="numbering.xml"/>)");
            parts.push_back({"word/numbering.xml",
                R"(<w:numbering xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main">)"+
                definitions.xml+numbers.xml+"</w:numbering>"});
        }
        if (links || lists) {
            declarations+=R"(<Default Extension="xml" ContentType="application/xml"/>)";
            parts.push_back({"word/_rels/document.xml.rels",std::string(rels)+relationships.xml+"</Relationships>"});
        }
        parts.push_back({"[Content_Types].xml",declarations+"</Types>"});
        parts.push_back({"_rels/.rels",std::string(rels)+std::string(main_rel)+"</Relationships>"});
        parts.push_back({"word/document.xml",std::move(xml)});
        return checked_zip(parts,"word/document.xml",count,control,limits.max_output_bytes);
    }
};
} // namespace

Packages package(const Node& root,engine::Output& output,const engine::Context& control,const Limits& limits) {
    require(root.children.size()==1 && root.children.front().tag=="texhop-root");
    return Document(output,control,limits).build(root.children.front());
}
} // namespace texhop::omml
