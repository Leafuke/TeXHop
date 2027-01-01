#pragma once
#include "core/markdown/source.hpp"

namespace texhop::markdown {
class Plugin {
public:
    // The installed TeX plugin decides its normal inline boundaries. A
    // neutral sample asks only about the edges of a brace-protected dollar.
    enum class Action { Dollar, Bracket, SkipToken };
    virtual std::optional<std::size_t> probe(Action action,std::size_t pos,Text sample={}) const=0;
protected:
    ~Plugin()=default;
};
struct Match {
    std::size_t end; // Offset before the closing marker, or npos for an unclosed opener.
    unsigned width;
    bool display;
    std::size_t depth{};
    bool continuation{}; // A display can span a paragraph boundary.
};
class Delimiters {
    Text source;
    std::vector<std::uint32_t> next_dollar;
    struct Prefix {
        // One past the last relevant position. Zero means absent.
        std::uint32_t markup{},slash{},cjk{},dollar{};
    };
    std::vector<Prefix> prefixes;
    Prefix before(std::size_t end,const RenderControl& control);
    bool currency_or_markup(std::size_t begin,std::size_t end,std::size_t limit,const RenderControl& control);
    std::size_t scanned{};
    std::size_t grouped_dollar(std::size_t from,std::size_t limit,const RenderControl& control);
    std::size_t dollar_end(std::size_t pos,std::size_t limit,const Plugin& plugin,const RenderControl& control);
public:
    explicit Delimiters(Text input):source(input) {}
    std::optional<Match> match(std::size_t pos,std::size_t limit,bool single_dollar,
                               const Plugin& plugin,const RenderControl& control);
};
std::size_t find_close(Text input,std::size_t from,Text closing,std::size_t& depth,const RenderControl& control);
} // namespace texhop::markdown
