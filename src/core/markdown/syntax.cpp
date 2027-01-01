#include "core/markdown/syntax.hpp"
#include "core/text.hpp"
#include <algorithm>

namespace texhop::markdown {
// A TeX control symbol consumes the next character, including an escaped
// brace or slash. The input is always clipped to the active link or block.
std::size_t find_close(Text input,std::size_t from,Text closing,std::size_t& depth,const RenderControl& control) {
    for (auto i=from;i<input.size();++i) {
        if (i%4096==0) control.check();
        const auto c=input[i];
        if (!depth && c==closing.front() && input.substr(i).starts_with(closing)) return i;
        if (c==L'\\') ++i;
        else if (c==L'{') ++depth;
        else if (c==L'}' && depth) --depth;
    }
    return Text::npos;
}
using Action=Plugin::Action;

// Most formulas need only a short forward scan. After one source-length of
// work, index the next unpaired closing brace for every suffix. This keeps
// malformed nested dollar candidates from rescanning the rest of the line.
std::size_t Delimiters::grouped_dollar(std::size_t from,std::size_t limit,const RenderControl& control) {
    if (scanned<source.size()) {
        std::size_t depth{};
        const auto end=find_close(source.substr(0,limit),from,L"$",depth,control);
        scanned+=(end==Text::npos?limit:end)-from;
        return end;
    }
    if (next_dollar.empty()) {
        if (source.size()>budget::output_bytes) text::reject(ConvertCode::LimitExceeded);
        auto& braces=next_dollar;
        braces.resize(source.size()+2,static_cast<std::uint32_t>(source.size()));
        for (auto i=source.size();i--;) {
            if (i%4096==0) control.check();
            switch (source[i]) {
            case L'}': braces[i]=static_cast<std::uint32_t>(i); break;
            case L'{': braces[i]=braces[braces[i+1]+1]; break;
            case L'\\': braces[i]=braces[i+2]; break;
            default: braces[i]=braces[i+1];
            }
        }
        // Reuse that storage. The old value at i+1 skips a whole group,
        // and all entries beyond i already hold dollar endpoints.
        auto close=static_cast<std::uint32_t>(source.size());
        for (auto i=source.size();i--;) {
            if (i%4096==0) control.check();
            const auto saved=braces[i];
            switch (source[i]) {
            case L'$': next_dollar[i]=static_cast<std::uint32_t>(i); break;
            case L'{': next_dollar[i]=next_dollar[close+1]; break;
            case L'\\': next_dollar[i]=next_dollar[i+2]; break;
            default: next_dollar[i]=next_dollar[i+1];
            }
            close=saved;
        }
    }
    const auto next=next_dollar[from];
    return next<limit?next:Text::npos;
}

std::size_t Delimiters::dollar_end(std::size_t pos,std::size_t limit,const Plugin& plugin,
                                   const RenderControl& control) {
    const auto input=source.substr(0,limit);
    const auto next=input.find(L'$',pos+1);
    if (next==Text::npos) return Text::npos;
    if (input.substr(pos+1,next-pos-1).contains(L'{')) {
        const auto end=grouped_dollar(pos+1,limit,control);
        if (end!=Text::npos && end>next) {
            // Preserve one character on each side, including the character
            // after the closing marker when the vendor probe can see it.
            const auto first=pos?pos-1:0;
            std::wstring sample{source.substr(first,pos+2-first)};
            sample+=L'x';
            sample+=source.substr(end-1,3);
            return plugin.probe(Action::Dollar,pos-first,sample)?end:Text::npos;
        }
    }
    const auto after=plugin.probe(Action::Dollar,pos);
    if (!after || *after<=pos+1 || *after>limit) return Text::npos;
    return *after-1;
}

// Windows of nested candidates overlap but need not share either boundary.
// Each block is summarized once. A query scans at most one partial block.
Delimiters::Prefix Delimiters::before(std::size_t end,const RenderControl& control) {
    constexpr std::size_t stride=256;
    const auto advance=[&](Prefix& seen,std::size_t i) {
        const auto c=source[i];
        const auto after=static_cast<std::uint32_t>(i+1);
        if (c==L'\n' || c==L'\x60') seen.markup=after;
        if (c==L'\\') seen.slash=after;
        if (c==L'$') seen.dollar=after;
        // Recognize two-unit markers at their second character. A marker
        // straddling the start or end of the queried interval doesn't count.
        if (i && ((source[i-1]==L'\\' && (c==L'(' || c==L'[')) || (source[i-1]==L']' && c==L'(')))
            seen.markup=after-1;
        if ((c>=0x3000 && c<=0x303f) || (c>=0x3400 && c<=0x9fff) || (c>=0xff01 && c<=0xff65))
            seen.cjk=after;
    };
    const auto blocks=end/stride;
    while (prefixes.size()<blocks) {
        if (prefixes.size()%16==0) control.check();
        auto seen=prefixes.empty()?Prefix{}:prefixes.back();
        const auto start=prefixes.size()*stride;
        for (auto i=start;i<start+stride;++i) advance(seen,i);
        prefixes.push_back(seen);
    }
    auto result=blocks?prefixes[blocks-1]:Prefix{};
    for (auto i=blocks*stride;i<end;++i) advance(result,i);
    return result;
}

bool Delimiters::currency_or_markup(std::size_t begin,std::size_t end,std::size_t limit,const RenderControl& control) {
    if (begin==end) return false;
    const auto facts=before(end,control);
    if (facts.markup>begin) return true;
    // A price followed by Chinese prose may touch the next formula's '$'.
    return text::digit(source[begin]) && facts.cjk>begin && facts.slash<=begin &&
        end+1<limit && !text::space(source[end+1]) && before(limit,control).dollar>end+1;
}
namespace {
bool closes_in_markup(Text source,std::size_t from,std::size_t end,const Plugin& plugin,
                       const RenderControl& control) {
    if (source.substr(from,end-from).find_first_of(L"\x60[")==Text::npos) return false;
    for (auto i=from;i<end;++i) {
        const auto c=source[i];
        if (c==L'\\') ++i;
        else if (c==L'\x60' || c==L'[') {
            control.check();
            const auto next=plugin.probe(Action::SkipToken,i);
            if (!next || *next<=i) text::reject(ConvertCode::InvalidStructure);
            if (*next>end) return true;
            i=*next-1;
        }
    }
    return false;
}
} // namespace

std::optional<Match> Delimiters::match(std::size_t pos,std::size_t limit,bool single_dollar,
                           const Plugin& plugin,const RenderControl& control) {
    if (limit>source.size() || pos>=limit) return {};
    control.check();
    const auto input=source.substr(0,limit);
    const auto marker=input.substr(pos,2);
    const bool display=marker==L"$$" || marker==L"\\[";
    const bool single=!display && source[pos]==L'$';
    Match result{Text::npos,single?1u:2u,display};
    if (display) {
        const auto close=marker==L"$$"?L"$$":L"\\]";
        result.end=find_close(input,pos+2,close,result.depth,control);
        result.continuation=result.end==Text::npos && limit==source.size();
    } else if (single && single_dollar) {
        result.end=dollar_end(pos,limit,plugin,control);
        if (result.end==Text::npos || currency_or_markup(pos+1,result.end,limit,control)) return {};
    } else if (marker==L"\\(") {
        const auto after=plugin.probe(Action::Bracket,pos);
        if (after && *after>=pos+4 && *after<=limit) {
            const auto contents=input.substr(pos+2,*after-pos-4);
            result.end=contents.contains(L'{')?find_close(input,pos+2,L"\\)",result.depth,control):*after-2;
        }
    } else return {};
    if (!single && result.end!=Text::npos && closes_in_markup(input,pos+2,result.end,plugin,control))
        result.end=Text::npos;
    return result;
}
} // namespace texhop::markdown
