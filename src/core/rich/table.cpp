#include "core/rich/match.hpp"

namespace texhop::rich {
EdgeKind table_edge(View tag) {
    if (tag=="table") return EdgeKind::Table;
    if (tag=="/table") return EdgeKind::TableEnd;
    if (tag=="tr") return EdgeKind::Row;
    if (tag=="/tr") return EdgeKind::RowEnd;
    if (tag=="td" || tag=="th") return EdgeKind::Cell;
    if (tag=="/td" || tag=="/th") return EdgeKind::CellEnd;
    return EdgeKind::None;
}

void TableText::boundary(View tag,Span span,std::optional<std::size_t> cursor) {
    const auto pos=cursor.value_or(seen.position());
    if (tag=="table") {
        if (depth++) { complex=true; return; }
        start=seen.offset(pos);
        initial=pos;
        row=cell=complex=uncertain=false;
        columns=1;
        edges.clear();
    } else if (tag=="/table") {
        if (!depth) mismatch();
        if (!--depth) check(seen.gap(pos));
    } else if (depth==1) {
        if (tag=="tr") {
            if (row) edges.push_back({L'\n',pos});
            row=true;
            cell=false;
        } else if (tag=="td" || tag=="th") {
            if (cell) edges.push_back({L'\t',pos});
            cell=true;
            if (span.rows!=1) complex=true;
            columns=span.columns;
        } else if (tag=="/td" || tag=="/th") {
            // A merged cell is uncertain only if all the covered columns
            // beyond the first appear as explicit empty fields in the text.
            if (columns>1) {
                if (edges.size()+columns>budget::html_nodes) limit();
                for (unsigned i=1;i<columns;++i) edges.push_back({L'\t',pos});
                uncertain=true;
            }
        } else if (tag=="br") {
            edges.push_back({L'\n',pos});
            uncertain=true;
        }
    }
}

void TableText::check(const Gap& trailing) {
    const auto end=trailing.begin;
    const auto input=seen.original();
    bool left=!start;
    if (start && start<end) {
        auto i=start;
        while (i<end && one_of(input[i],L' ',L'\t')) ++i;
        if (i<input.size() && one_of(input[i],L'\r',L'\n')) {
            start=i+(input.substr(i).starts_with(L"\r\n")?2:1);
            left=true;
        }
    }
    const auto tail=trailing.end,last_break=trailing.line;
    const bool right=tail==input.size() || last_break!=Text::npos;
    const auto stop=tail!=input.size() && last_break!=Text::npos?last_break:tail;
    if (stop<=start || (start==end && trailing.tab>=stop)) return;
    // Adjacent tables may have different leading/trailing empty cells.
    // A tab already consumed by a table cannot authorize another empty one.
    if (last_tab && start<=*last_tab && *last_tab<stop) mismatch();
    const auto original=input.substr(start,stop-start);
    if (!original.contains(L'\t')) return;
    if (!left || !right || complex) mismatch();
    const auto normalized=text::normalize_lines(original);
    Text body=normalized;
    while (!body.empty() && one_of(body.front(),L' ',L'\n')) body.remove_prefix(1);
    while (!body.empty() && one_of(body.back(),L' ',L'\n')) body.remove_suffix(1);
    std::size_t i{},pos=initial;
    for (auto c:body) {
        if (c==L'\n' || c==L'\t') {
            if (i>=edges.size() || edges[i].value!=c || edges[i].position!=pos) mismatch();
            ++i;
        } else if (!blank(c)) ++pos;
    }
    if (i!=edges.size()) mismatch();
    last_tab=start+original.rfind(L'\t');
    if (uncertain) seen.unverified=true;
}
} // namespace texhop::rich
