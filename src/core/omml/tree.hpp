#pragma once
#include "core/render_model.hpp"
#include <span>
#include <utility>

namespace texhop::omml {
// Populated only by the whitelist validator, never from raw clipboard XML.
struct Node {
    std::string tag;
    std::string text;
    std::vector<std::pair<std::string,std::string>> attrs;
    std::vector<Node> children;
    std::string_view attr(std::string_view key) const noexcept {
        for (const auto& [k,v]:attrs) if (k==key) return v;
        return {};
    }
};

inline void check(const RenderControl& control) {
    control.check();
}
inline void require(bool ok) {
    if (!ok) throw ConvertReason{ConvertCode::InvalidStructure,{},{}};
}
inline void budget(bool ok) {
    if (!ok) throw ConvertReason{ConvertCode::LimitExceeded,{},{}};
}

// No caller can supply a tag name via text(). Only fixed XML goes to add().
struct Buffer {
    static constexpr std::size_t capacity=texhop::budget::output_bytes;
    std::string xml;
    void add(std::string_view s) {
        budget(s.size()<=capacity-xml.size());
        xml+=s;
    }
    void text(std::string_view s) {
        while (!s.empty()) {
            const auto i=s.find_first_of("&<>\"'");
            add(s.substr(0,i));
            if (i==s.npos) break;
            switch(s[i]) {
            case '&':add("&amp;");break;
            case '<':add("&lt;");break;
            case '>':add("&gt;");break;
            case '"':add("&quot;");break;
            case '\'':add("&apos;");break;
            }
            s.remove_prefix(i+1);
        }
    }
};

// Only a known, locally unrepresentable equation permits literal fallback.
// Structural, cancellation and budget failures always abort the entire job.
struct Unsupported {};
std::string equation(const Node& math,const RenderControl& control);
struct Packages { std::string writer, presentation; };
Packages package(const Node& root,RenderOutput& output,const RenderControl& control,const Limits& limits);
}
