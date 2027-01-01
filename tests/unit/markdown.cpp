#include "test.hpp"
#include "core/markdown/blocks.hpp"
#include "core/text.hpp"

namespace {
using namespace texhop;
using namespace texhop::markdown;
using namespace std::literals;

TEST(T263) {
    const Limits limits;
    constexpr auto source=L"🧲\r\n\r\n- A $x$ B $y$\r\n| A\\|B $z$ |"sv;
    SourceMap map(source,limits);
    map.reset(true);
    map.enter({Owner::Kind::Inline,2,0,L"A $x$ B $y$"});
    map.record(2,L"x",L"$x$",false);
    map.record(8,L"y",L"$y$",false);
    map.enter({Owner::Kind::Cell,3,2,L"A\\|B $z$ "});
    map.record(4,L"z",L"$z$",false);
    for (std::size_t number:{3u,1u,2u,3u}) {
        const auto begin=source.find(L"$"s+L"xyz"[number-1]+L"$");
        CHECK(map.at(number).range==Utf16Range{begin,begin+3});
        CHECK(map.input_byte(number)==text::utf8(source.substr(0,begin)).size());
    }
    constexpr auto original=L"1. \\[\r\n   x\r\n   \\]"sv;
    SourceMap list(original,limits);
    list.reset(true);
    list.enter({Owner::Kind::Block,0});
    list.record(3,L"\nx\n",L"\\[\nx\n\\]",true);
    CHECK(list.at(1).range==Utf16Range{3,original.size()});
    Limits short_limit;
    short_limit.max_formula_bytes=4;
    SourceMap short_list(original,short_limit);
    short_list.enter({Owner::Kind::Block,0});
    bool rejected=false;
    try { short_list.record(3,L"\nx\n",L"\\[\nx\n\\]",true); }
    catch (const ConvertReason& why) {
        rejected=why.code==ConvertCode::LimitExceeded && why.formula_number==1 && why.input_byte==3;
    }
    CHECK(rejected);
}

TEST(T263_Blocks) {
    const RenderControl control{{},RenderClock::now()+budget::conversion};
    CHECK(columns(L"|:---|:---:|---:|",false)==3);
    CHECK(!columns(L"|:---| |",false) && !columns(L"| a | --- |",false));
    const auto row=cells(L"| A\\|B | $x$ | |",2,3,control);
    CHECK(row && row->size()==3 && row->at(0).expected==L"A|B" && row->at(0).column==4);
    CHECK(row->back().expected.empty() && !cells(L"| A | B | C |",0,2,control));
    std::size_t depth=1;
    CHECK(extend(L"a\\]}",L"\\]",depth,control)==Continuation::Next && depth==0);
    CHECK(extend(L"\\]",L"\\]",depth,control)==Continuation::Complete);
    CHECK(extend(L"> x\\]",L"\\]",depth,control)==Continuation::Stop);
    CHECK(!block_end(L"x\n\n    y\\]",L"\\]",control));
    CHECK(!block_end(L"x\\] tail",L"\\]",control));
    CHECK(block_end(L"x\\] ",L"\\]",control)==1);
}

TEST(T263_TabContinuation) {
    for (const auto& eol:{"\n"s,"\r\n"s,"\r"s}) {
        const auto prefix="- intro"+eol+"\t$x$ ";
        const auto source=prefix+"$x$";
        Limits limits;
        limits.compare_sources=true;
        const auto result=Converter{}.convert(source,limits);
        CHECK(result && result->inline_count()==2);
        limits.max_formulas=1;
        const auto limited=Converter{}.convert(source,limits);
        CHECK(!limited && limited.error().formula_number==2 && limited.error().input_byte==prefix.size());
    }
}
TEST(T263_ExpandedInput) {
    std::string source="- $x$ ";
    source.resize(budget::input_bytes-16*3,'A');
    for (int i=0;i<16;++i) source+="\n\tb";
    const auto ok=Converter{}.convert(source);
    CHECK(ok && ok->inline_count()==1 && ok->html().contains("<li>"));
    const auto too_long=Converter{}.convert(source+"!");
    CHECK(!too_long && too_long.error().code==ConvertCode::LimitExceeded);
}
TEST(T263_WideInput) {
    std::string source;
    for (int i=0;i<60000;++i) source+="中A$";
    const auto result=Converter{}.convert(source+" $z$");
    CHECK(result && result->inline_count()==1 && result->html().contains(source));
}
struct EdgeProbe final : Plugin {
    std::optional<std::size_t> probe(Action action,std::size_t pos,Text sample) const override {
        CHECK(action==Action::Dollar);
        if (sample.empty()) return {};
        return pos+3; // Accept the neutral boundary sample.
    }
};
TEST(T263_GroupIndex) {
    RenderControl control{{},RenderClock::now()+budget::conversion};
    const EdgeProbe probe;
    for (Text token:{L"$a{",L"$a{\\{",L"$b{\\}",L"$c{\\\\}",L"$d{{e}f",L"$3{中",L"$z{]("}) {
        std::wstring input;
        for (int i=0;i<40;++i) input+=token;
        input+=std::wstring(51,L'}')+L"$ $x$";
        Delimiters search(input);
        std::size_t matched{};
        for (const auto end:{input.size(),input.size()-5,input.size()-3,input.size()}) {
            for (std::size_t i=0;i<40;++i) {
                const auto pos=i*token.size();
                const auto expected=Delimiters(input).match(pos,end,true,probe,control);
                const auto indexed=search.match(pos,end,true,probe,control);
                CHECK(expected.has_value()==indexed.has_value());
                if (expected) {
                    CHECK(indexed->end==expected->end && indexed->width==expected->width);
                    ++matched;
                }
            }
        }
        if (token==L"$a{") CHECK(matched>20);
    }
}
TEST(T263_Balanced) {
    std::string source;
    for (int i=0;i<10000;++i) source+="$A{";
    source+=std::string(10000,'}')+std::string(200000,'B');
    for (const auto* suffix:{" $z$","]($ $z$"}) {
        const auto result=Converter{}.convert(source+suffix);
        CHECK(result && result->inline_count()==1 && result->html().contains(source));
    }
}
TEST(T263_SectionBoundary) {
    for (auto n:{253u,254u,255u,256u}) {
        const auto prefix="$"s+std::string(n,'A');
        for (auto marker:{"](","\\(","\\["}) {
            const auto input=prefix+marker+"b$ $z$";
            const auto result=Converter{}.convert(input);
            if (marker=="]("sv) CHECK(result && result->inline_count()==1);
            else CHECK(!result && result.error().code==ConvertCode::UnclosedDelimiter);
        }
    }
}
TEST(T263_Overlapping) {
    std::string source;
    for (int i=0;i<8000;++i) source+="$A{";
    source+=std::string(200000,'B')+"](";
    for (int i=0;i<8000;++i) source+="}$ ";
    const auto result=Converter{}.convert(source+" $z$");
    CHECK(result && result->inline_count()==1);
}
TEST(T263_BraceScan) {
    std::string text;
    for (int i=0;i<30000;++i) text+="$A{";
    const auto result=Converter{}.convert(text+" $z$");
    CHECK(result && result->inline_count()==1 && result->html().contains(text));
}
} // namespace
