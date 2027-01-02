#include "core/rich/runs.hpp"
#include <map>
#include <set>

namespace texhop::rich {
namespace {
bool transparent(View tag) {
    return one_of(tag,"span","strong","b","i","em","u","ins","del","s","strike","sub","sup","small","big",
                  "mark","font","a","abbr","cite","time","var","label","kbd","samp","wbr");
}
bool container(View tag) {
    return one_of(tag,"html","body","div","main","header","footer","article","section","nav","aside",
                  "figure","figcaption","center","address","p");
}
bool optional_end(View tag) {
    return one_of(tag,"html","head","body","p","li","tr","td","th","thead","tbody","tfoot","colgroup");
}
unsigned decimal(Text field,std::size_t width) {
    if (field.empty() || field.size()>width) fail();
    unsigned value{};
    for (auto c:field) {
        if (!text::digit(c)) fail();
        value=value*10+(c-L'0');
    }
    return value;
}

// A OneNote display can span complete sibling paragraphs. Probe only inert
// text, spans and explicit breaks. No partial spans or hidden descendants.
struct Piece { Text value; bool br{}; }; // Borrows DOM text or a literal line break.
bool collect(const Node& n,Utf16Range range,std::vector<Piece>& parts) {
    if (n.is_text()) {
        if (!n.value.empty()) parts.push_back({n.value});
        return true;
    }
    if (!n.location || !n.location->inside(range) || n.space!=Namespace::Html ||
        n.math() || n.has("role") || has_url(n.attr("style"))) return false;
    const Css css(n);
    if (hidden(n,css) || css.get(L"mso-hide")==L"all" || script(n,css)!=Script::None) return false;
    if (n.name=="br") { parts.push_back({L"\n",true}); return true; }
    if (!one_of(n.name,"span","p") || !n.location->close) return false;
    for (const auto* child:n.children) if (!collect(*child,range,parts)) return false;
    return true;
}

class Walker {
    const Page& page;
    const Selection& input;
    Utf16Range range;
    Correspondence seen;
    bool check_table,original,can_join;
    std::optional<TableText> tabs;
    Layout output;
    Runs pending;
    std::size_t last{},visited{};
    bool fallback{},code{};
    std::map<const Node*,unsigned> ordinals;
    std::set<const Node*> paragraphs;

    void text_node(const Node& node,const Style& style) {
        if (!node.location) fail();
        const auto [begin,end]=node.location->range;
        const auto left=std::max(begin,range.begin),right=std::min(end,range.end);
        if (left>=right) return;
        if (left<last) mismatch();
        last=right;
        if (left==begin && right==end) return pending.push(node.value,style);
        const auto decode=[&](std::size_t a,std::size_t b) {
            return input.parser.decode(input.html.substr(a,b-a));
        };
        auto selected=decode(left,right);
        if (decode(begin,left)+selected+decode(right,end)!=node.value || decode(begin,end)!=node.value) fail();
        pending.push(selected,style);
    }
    void boundary(View tag={},View attrs={},Span span={}) {
        pending.flush();
        if (check_table) seen.boundary(table_edge(tag));
        if (tabs) tabs->boundary(tag,span);
        output.boundary(tag,attrs);
    }
    std::string list_start(const Node& list) {
        if (list.has("reversed")) fail();
        const auto* start=list.find("start");
        unsigned value=start?decimal(*start,9):1;
        std::optional<unsigned> first;
        for (const auto* item:list.children) {
            if (item->name!="li") continue;
            if (!item->location || item->location->range.begin>=range.end) break;
            if (hidden(*item,Css(*item))) continue;
            if (const auto* reset=item->find("value")) value=decimal(*reset,9);
            if (value>999999999) limit();
            if (item->location->range.end>range.begin) {
                if (!first) first=value;
                ordinals.emplace(item,value);
            }
            ++value;
        }
        value=first.value_or(value);
        return value==1 && !start?"":" start=\""+std::to_string(value)+"\"";
    }
    void list_item(const Node& n,const Style& style,Style& next) {
        pending.flush();
        const auto found=ordinals.find(&n);
        const auto marker=seen.bullet(n,found==ordinals.end()?std::nullopt:std::optional{found->second});
        next.indent=0;
        if (!marker.empty()) {
            seen.match(marker);
            if (original && !style.cell && n.parent) next.indent=seen.list_indent(marker,n.parent->name);
        }
    }
    Span cell(const Node& node,Style& next,std::string& attrs) {
        next.indent=0;
        next.cell=&node;
        Span span;
        for (View key:{"rowspan","colspan"}) {
            const auto* field=node.find(key);
            if (!field) continue;
            const auto value=decimal(*field,3);
            if (field->front()==L'0' || (node.location && !node.location->inside(range))) fail();
            if (check_table && value!=1) mismatch();
            if (key=="rowspan") span.rows=value;
            else span.columns=value;
            attrs+=" "+std::string{key}+"=\""+std::to_string(value)+"\"";
        }
        return span;
    }
    void math_atom(const Node& n,const Style& style,const Css& css) {
        pending.flush();
        const auto& loc=n.location;
        if (!loc || !loc->close || !loc->inside(range) || loc->range.begin<last) fail();
        last=loc->range.end;
        Atom atom;
        try {
            atom=read_atom(n,input.limits);
            seen.formula(atom,style.indent);
            if (atom.formula.evidence) seen.can_reflow=false;
        } catch (const ConvertReason& error) {
            if (error.code==ConvertCode::SourceMismatch) conflict(output.document.formulas.size()+1,Conflict::Value);
            throw;
        }
        output.equation(std::move(atom.formula),style.inherit(n,css));
    }
    std::optional<std::size_t> aligned(const Node& parent,std::size_t first,const Style& style) {
        std::vector<Piece> parts;
        std::size_t previous=last,size{};
        for (std::size_t i=first;i<parent.children.size();++i) {
            const auto& n=*parent.children[i];
            if (n.is_text() && n.value.find_first_not_of(L" \t\r\n")==Text::npos) continue;
            if (n.name!="p" || !n.location || n.location->range.begin<previous) return {};
            const auto start=parts.size();
            if (!collect(n,range,parts)) return {};
            std::wstring line;
            for (auto j=start;j<parts.size();++j) line+=parts[j].value;
            if (text::trim(line).empty()) return {};
            if (i==first) {
                if (line!=L"\\[") return {};
                for (auto* ancestor=n.parent;ancestor && ancestor->element();ancestor=ancestor->parent)
                    if (!container(ancestor->name) || ancestor->name=="p") return {};
            } else if (line==L"\\]") {
                boundary();
                for (const auto& part:parts) pending.push(part.value,style,part.br);
                pending.flush(true);
                boundary();
                last=n.location->range.end;
                seen.can_reflow=false;
                return i;
            } else if (line==L"\\[") return {};
            previous=n.location->range.end;
            size+=line.size()+1;
            if (size>input.limits.max_formula_bytes+4) limit();
            parts.push_back({L"\n",true});
        }
        return {};
    }

    void children(const Node& parent,const Style& style) {
        for (std::size_t i=0;i<parent.children.size();++i) {
            const auto& child=*parent.children[i];
            if (can_join && child.name=="p" && !style.code && style.link.empty() && !style.cell &&
                !style.heading && style.script==Script::None) {
                if (const auto close=aligned(parent,i,style)) { i=*close; continue; }
            }
            walk(child,style);
        }
    }

    void group(const Node& n,const Style& style,const Css& css) {
        auto next=style.inherit(n,css);
        auto name=n.name;
        const auto level=n.attr("aria-level");
        if (!one_of(name,"code","pre") && n.attr("role")==L"heading" && level.size()==1 && level[0]>=L'1' && level[0]<=L'6') {
            name="h"+text::utf8(level);
            next.heading=true;
        }
        if (style.code) {
            for (const auto* child:n.children) walk(*child,style);
            return;
        }
        if (name=="code" || name=="pre") {
            pending.flush();
            seen.can_reflow=false;
            code=true;
            next.code=true;
            if (name=="pre") boundary("pre");
            for (const auto* child:n.children) walk(*child,next);
            pending.flush();
            if (name=="pre") boundary("/pre");
            return;
        }
        if (name=="li") list_item(n,style,next);
        std::string attrs;
        if (name=="ol") attrs=list_start(n);
        if (name=="li" && n.has("value")) {
            if (!n.parent || n.parent->name!="ol") fail();
            attrs=" value=\""+std::to_string(decimal(n.attr("value"),9))+"\"";
        }
        if (next.heading && heading(name)) attrs=css.spacing();
        if (name=="p" && style.cell && n.parent==style.cell) {
            pending.flush();
            if (!paragraphs.insert(style.cell).second) {
                if (tabs) tabs->boundary("br");
                output.line_break();
            }
        }
        Span span;
        if (name=="td" || name=="th") span=cell(n,next,attrs);
        if (name=="table") {
            if (check_table && (!n.location || !n.location->close || !n.location->inside(range))) mismatch();
            seen.can_reflow=false;
        }
        if (structural(name)) boundary(name,attrs,span);
        else if (container(name)) boundary("",name=="p"?css.spacing():"");
        else if (!transparent(name)) {
            fallback=true;
            boundary();
        }
        if (name=="a") pending.flush();
        children(n,next);
        if (name=="a") pending.flush();
        if (structural(name)) boundary("/"+name);
        else if (container(name) || !transparent(name)) boundary();
    }

    void walk(const Node& n,const Style& style) {
        if (visited++%128==0) input.control.check();
        const auto& loc=n.location;
        if (loc && !loc->overlaps(range)) return;
        if (n.is_text()) return text_node(n,style);
        if (!n.element()) return;
        const auto& tag=n.name;
        if (one_of(tag,"head","meta","title","style","script","template","link","base"))
            return pending.flush();
        const Css css(n);
        if (hidden(n,css)) return pending.flush();
        // Word inserts an empty paragraph marker at ordinary selection ends.
        if (tag=="o:p" && loc && loc->close && std::ranges::all_of(n.children,[](const Node* child) {
            return child->is_text() && text::trim(child->value).empty();
        })) return;
        if (tag=="embed" || (tag=="object" && loc && loc->close && n.children.empty())) {
            if (!loc || !loc->inside(range)) fail();
            pending.flush();
            if (seen.next()==0xfffc) seen.match(L"\ufffc");
            seen.can_reflow=false;
            return;
        }
        if (blocked(tag) || tag.contains(':')) fail();
        if (!style.code && n.math()) return math_atom(n,style,css);
        if (n.space!=Namespace::Html || tag=="annotation") fail();
        if (tag=="img") {
            pending.flush();
            const auto alt=seen.next()==0xfffc?Text{L"\ufffc"}:n.attr("alt");
            if (!text::trim(alt).empty()) { seen.match(alt); output.prose(alt,style); }
            seen.can_reflow=false;
            return;
        }
        if (tag=="br") return pending.push(L"\n",style,true);
        if (tag=="hr") return boundary("hr");
        if (one_of(tag,"wbr","col")) return;
        if (tag=="colgroup") {
            for (auto* child:meaningful(n)) if (child->name!="col") fail();
            return;
        }
        if (loc && loc->open && !loc->close && !optional_end(tag)) fail();
        group(n,style,css);
    }
    Document reflow() {
        if (!seen.can_reflow || code) fail();
        const auto& expected=output.document;
        auto doc=input.markdown.parse(true);
        if (!same_formulas(expected,doc)) mismatch();
        for (std::size_t i=0;i<doc.formulas.size();++i) {
            const auto& original_range=expected.formulas[i].range;
            if (!original_range || original_range!=doc.formulas[i].range) mismatch();
        }
        doc.path=InputPath::Reflow;
        doc.has_objects=page.features.objects;
        return doc;
    }
public:
    Walker(const Page& source,Text value,const std::vector<Edge>* grid)
        :page(source),input(source.input),range(input.range),seen(value,grid,input.limits,input.parser),
         check_table(grid && std::ranges::any_of(*grid,[](Edge e){return e.kind==EdgeKind::Table;})),
         original(value==input.source),
         can_join(original && value.contains(L"\\[") && value.contains(L"\\begin{aligned}")),
         tabs(!check_table && source.features.table && value.contains(L'\t') ?
             std::optional<TableText>{std::in_place,seen}:std::nullopt),
         output(input.limits,input.control,page.features.objects),
         pending(input,seen,output,tabs?&*tabs:nullptr) {}
    Document run() {
        children(page.root,{});
        pending.flush();
        seen.finish();
        if (fallback) return reflow();
        if (seen.unverified) output.document.proof=SourceProof::UnicodeOnly;
        return output.emit();
    }
};
} // namespace

Document match_selection(const Page& page,Text value,const std::vector<Edge>* grid) {
    if (!valid_text(value)) fail();
    return Walker(page,value,grid).run();
}
} // namespace texhop::rich
