// Offline input exported by site/scripts/examples.mjs. This target links
// only to the converter. It never launches the application or an Office host.
#include "core/converter.hpp"
#include <algorithm>
#include <charconv>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
void require(bool valid) {
    if (!valid) throw std::runtime_error("Invalid example manifest or source");
}
std::string decode(std::string_view hex) {
    require(!hex.empty() && hex.size()<=2*texhop::Limits{}.max_input_bytes && hex.size()%2==0);
    std::string source;
    source.reserve(hex.size()/2);
    while (!hex.empty()) {
        unsigned value{};
        auto [end,error]=std::from_chars(hex.data(),hex.data()+2,value,16);
        require(error==std::errc{} && end==hex.data()+2);
        source.push_back(static_cast<char>(value));
        hex.remove_prefix(2);
    }
    return source;
}
std::size_t count_roots(std::string_view html) {
    std::size_t count{};
    while (true) {
        const auto start=html.find("<math ");
        if (start==html.npos) return count;
        ++count;
        html.remove_prefix(start+6);
    }
}
} // namespace

int main(int argc,char** argv) try {
    if (argc!=3) return 2;
    const std::string_view expected=argv[2];
    require(expected.size()==40 && expected.find_first_not_of("0123456789abcdef")==expected.npos);
    require(std::filesystem::file_size(argv[1])<=(4u<<20));
    std::ifstream input(argv[1],std::ios::binary);
    std::string header,schema,commit,tag,extra;
    std::size_t n{};
    require(bool(std::getline(input,header)));
    std::istringstream fields(header);
    require((fields>>schema>>commit>>tag>>n) && !(fields>>extra) && schema=="texhop-examples-v1" &&
            commit==expected && tag=="v" TEXHOP_VERSION && n>0 && n<=256 && n%2==0);
    std::vector<std::string> names;
    std::set<std::string> unique;
    std::size_t total{};
    for (std::size_t i=0;i<n;++i) {
        std::string line,lang,id,hex;
        std::size_t inlines{},displays{};
        require(bool(std::getline(input,line)));
        std::istringstream row(line);
        require((row>>lang>>id>>inlines>>displays>>hex) && !(row>>extra));
        require(lang==(i<n/2 ? "zh":"en") && id.size()<=64 && !id.empty() &&
                id.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789-")==id.npos);
        if (i<n/2) {
            require(unique.insert(id).second);
            names.push_back(id);
        } else require(id==names.at(i-n/2));
        require(inlines<=500 && displays<=500 && inlines+displays>0 && inlines+displays<=500);
        const auto result=texhop::Converter{}.convert(decode(hex));
        if (!result || result->inline_count()!=inlines || result->display_count()!=displays ||
            result->report().literal || result->report().preserved || count_roots(result->html())!=inlines+displays) {
            std::fprintf(stderr,"Unexpected conversion of %s/%s\n",lang.c_str(),id.c_str());
            return 1;
        }
        total+=inlines+displays;
    }
    require(!(input>>extra) && input.eof());
    std::printf("Verified %zu examples and %zu equations at %s (%s).\n",n,total,tag.c_str(),commit.c_str());
    return 0;
} catch (const std::exception&) {
    std::fputs("Invalid or incomplete example manifest.\n",stderr);
    return 2;
}
