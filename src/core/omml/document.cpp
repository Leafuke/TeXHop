#include "core/omml/tree.hpp"
#include "core/zip.hpp"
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
        require(SUCCEEDED(reader->GetQualifiedName(&name,nullptr)) && name);
        if (std::wstring_view(name)==L"m:oMath") ++count;
    }
    require(hr==S_FALSE);
    return count;
}

struct Style {
    bool bold{}, italic{}, strike{}, underline{}, code{};
    View script{};
    int size{};
};

class Document : public Buffer {
    engine::Output& output;
    const engine::Context& control;
    bool open{};
    std::size_t last_properties{},next{};
    void start_paragraph() {
        if (open) return;
        open=true;
        add("<w:p><w:pPr>");
        last_properties=xml.size();
        add("</w:pPr>");
    }
    void finish_paragraph() {
        if (open) add("</w:p>");
        open=false;
    }
    void run(View s,const Style& style) {
        start_paragraph();
        add("<w:r><w:rPr>");
        if (style.bold) add("<w:b/>");
        if (style.italic) add("<w:i/>");
        if (style.strike) add("<w:strike/>");
        if (style.underline) add("<w:u w:val=\"single\"/>");
        if (style.code) add("<w:rFonts w:ascii=\"Consolas\" w:hAnsi=\"Consolas\"/>");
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
    }
    void formula(const Node& n,const Style& style) {
        require(next<output.sources.size());
        const auto& source=output.sources[next++];
        auto& r=output.report;
        const bool display=n.attr("display")=="block";
        if (display) finish_paragraph();
        start_paragraph();
        try {
            add(equation(n,control));
            ++r.wps_count;
        } catch (const Unsupported&) {
            if (source.literal.empty()) throw ConvertReason{ConvertCode::WpsUnsupported,{},source.number};
            if (!r.wps_literal++) r.first_wps_issue=source.number;
            run(source.literal,style);
        }
        if (display) finish_paragraph();
    }
    void visit(const Node& n,Style style) {
        check(control);
        const auto& tag=n.tag;
        if (tag.empty()) { run(n.text,style); return; }
        if (tag=="math") {formula(n,style);return;}
        if (tag=="br") {start_paragraph();add("<w:r><w:br/></w:r>");return;}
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
        if (tag=="ol" || tag=="ul" || tag=="table") throw ConvertReason{ConvertCode::WpsUnsupported,{},{}};
        if (tag=="p" || heading) start_paragraph();
        for (const auto& c:n.children) visit(c,style);
        if (block) finish_paragraph();
    }
public:
    Document(engine::Output& o,const engine::Context& ctx):output(o),control(ctx) {}
    std::string build(const Node& root) {
        add(start);
        for (const auto& c:root.children) visit(c,{});
        finish_paragraph();
        const auto& report=output.report;
        if (!report.wps_count) throw ConvertReason{ConvertCode::WpsUnsupported,{},report.first_wps_issue};
        require(next==output.sources.size() && next==report.wps_count+report.wps_literal && last_properties);
        // WPS treats a full document's final paragraph mark as pasted text.
        xml.insert(last_properties,"<w:doNotImportParagraphEnd/>");
        budget(xml.size()<=capacity);
        add("</w:body></w:document>");
        std::vector<ZipPart> parts;
        parts.push_back({"[Content_Types].xml",std::string(types)+"</Types>"});
        parts.push_back({"_rels/.rels",std::string(rels)+std::string(main_rel)+"</Relationships>"});
        parts.push_back({"word/document.xml",std::move(xml)});
        std::size_t remaining=capacity-22;
        for (const auto& part:parts) {
            auto bytes=part.data.size()+76+2*part.name.size();
            budget(bytes<=remaining);
            remaining-=bytes;
            require(inspect_xml(part.data,control)==(part.name=="word/document.xml"?report.wps_count:0));
        }
        check(control);
        auto archive=stored_zip(parts,control.stop);
        require(archive.size()==capacity-remaining);
        return archive;
    }
};
} // namespace

std::string package(const Node& root,engine::Output& output,const engine::Context& control) {
    require(root.children.size()==1 && root.children.front().tag=="texhop-root");
    return Document(output,control).build(root.children.front());
}
} // namespace texhop::omml
