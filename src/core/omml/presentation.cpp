#include "core/omml/presentation.hpp"

namespace texhop::omml {
namespace {
constexpr auto types=R"(<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types"><Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/><Default Extension="xml" ContentType="application/xml"/><Override PartName="/clipboard/drawings/drawing1.xml" ContentType="application/vnd.openxmlformats-officedocument.drawing+xml"/></Types>)";
constexpr auto root_rels=R"(<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships"><Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/drawing" Target="clipboard/drawings/drawing1.xml"/></Relationships>)";
constexpr auto drawing="clipboard/drawings/drawing1.xml";
constexpr auto zero=R"(<a:off x="0" y="0"/><a:ext cx="0" cy="0"/>)";
}

Presentation::Presentation() {
    add(R"(<a:graphic xmlns:a="http://schemas.openxmlformats.org/drawingml/2006/main" xmlns:r="http://schemas.openxmlformats.org/officeDocument/2006/relationships" xmlns:lc="http://schemas.openxmlformats.org/drawingml/2006/lockedCanvas" xmlns:a14="http://schemas.microsoft.com/office/drawing/2010/main" xmlns:m="http://schemas.openxmlformats.org/officeDocument/2006/math">)"
        R"(<a:graphicData uri="http://schemas.openxmlformats.org/drawingml/2006/lockedCanvas"><lc:lockedCanvas>)"
        R"(<a:nvGrpSpPr><a:cNvPr id="0" name=""/><a:cNvGrpSpPr/></a:nvGrpSpPr><a:grpSpPr><a:xfrm>)");
    add(zero);
    add(R"(<a:chOff x="0" y="0"/><a:chExt cx="0" cy="0"/></a:xfrm></a:grpSpPr>)"
        R"(<a:sp><a:nvSpPr><a:cNvPr id="1" name="TeXHop"/><a:cNvSpPr/></a:nvSpPr><a:spPr><a:xfrm>)");
    add(zero);
    add(R"(</a:xfrm><a:prstGeom prst="rect"><a:avLst/></a:prstGeom></a:spPr>)"
        R"(<a:txSp><a:txBody><a:bodyPr wrap="square"><a:spAutoFit/></a:bodyPr><a:lstStyle/>)");
}

void Presentation::start_paragraph(unsigned indent,bool rule,bool item,std::optional<unsigned> ordinal) {
    if (in_row) {
        if (new_line) line_break();
        new_line=false;
        if (item && !ordinal) run("• ",{});
    } else {
        add("<a:p><a:pPr");
        if (indent) {
            add(" marL=\"");add(std::to_string(indent*228600));add("\"");
            if (item) add(" indent=\"-171450\"");
        }
        add(item && !ordinal ? "><a:buChar char=\"•\"/>" : "><a:buNone/>");
        add("</a:pPr>");
    }
    // Explicit numbering keeps nested lists and value overrides when the
    // receiving placeholder has its own numbering defaults.
    if (item && ordinal) run(std::to_string(*ordinal)+". ",{});
    if (rule) run("────────",{});
}
void Presentation::finish_paragraph() {
    if (in_row) new_line=true;
    else add("<a:endParaRPr lang=\"zh-CN\"/></a:p>");
}
void Presentation::line_break() { add("<a:br/>"); }

void Presentation::run(std::string_view value,const Style& style) {
    while (!value.empty()) {
        const auto pos=value.find('\n');
        if (pos) {
            add("<a:r><a:rPr lang=\"zh-CN\"");
            if (style.size) {add(" sz=\"");add(std::to_string(style.size*50));add("\"");}
            if (style.bold) add(" b=\"1\"");
            if (style.italic) add(" i=\"1\"");
            if (style.underline) add(" u=\"sng\"");
            if (style.strike) add(" strike=\"sngStrike\"");
            if (!style.script.empty()) add(style.script=="sup"?" baseline=\"30000\"":" baseline=\"-25000\"");
            add(">");
            if (!style.color.empty()) {
                add("<a:solidFill><a:srgbClr val=\"");text(style.color);add("\"/></a:solidFill>");
            }
            if (!style.fill.empty()) {
                add("<a:highlight><a:srgbClr val=\"");text(style.fill);add("\"/></a:highlight>");
            }
            if (style.code) add("<a:latin typeface=\"Consolas\"/>");
            if (style.link) {
                add("<a:hlinkClick r:id=\"link");add(std::to_string(style.link));add("\"/>");
            }
            add("</a:rPr><a:t>");text(value.substr(0,pos));add("</a:t></a:r>");
        }
        if (pos==value.npos) break;
        line_break();
        value.remove_prefix(pos+1);
    }
}
void Presentation::formula(std::string_view math) {
    add("<a14:m>");add(math);add("</a14:m>");
}

// A native table would require inserting another shape. Preserve cell order
// and merged positions as tab stops within the single editable text object.
void Presentation::begin_row() {
    require(!in_row);
    start_paragraph(0,false,false,std::nullopt);
    in_row=true;
    columns=0;
}
void Presentation::cell(unsigned width) {
    if (columns) run(std::string(columns,'\t'),{});
    columns=width;
    new_line=false;
}
void Presentation::end_row() {
    in_row=false;
    new_line=false;
    finish_paragraph();
}

std::string Presentation::build(std::string_view links,std::size_t count,const engine::Context& control,std::size_t limit) {
    require(!in_row);
    add("</a:txBody><a:xfrm>");add(zero);
    add("</a:xfrm></a:txSp></a:sp></lc:lockedCanvas></a:graphicData></a:graphic>");
    std::vector<ZipPart> parts;
    parts.push_back({"[Content_Types].xml",types});
    parts.push_back({"_rels/.rels",root_rels});
    parts.push_back({drawing,std::move(xml)});
    if (!links.empty()) {
        parts.push_back({"clipboard/drawings/_rels/drawing1.xml.rels",
            std::string(R"(<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">)")+
            std::string(links)+"</Relationships>"});
    }
    return checked_zip(parts,drawing,count,control,limit);
}
} // namespace texhop::omml
