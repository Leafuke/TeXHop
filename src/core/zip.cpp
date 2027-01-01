#include "core/zip.hpp"
#include <array>
#include <cstdint>
#include <stdexcept>

namespace texhop {
static std::uint32_t crc32(std::string_view bytes) noexcept {
    static constexpr auto table=[] {
        std::array<std::uint32_t,256> lookup{};
        std::uint32_t i{};
        for (auto& entry:lookup) {
            auto v=i++;
            for (int bit=0;bit<8;++bit) v=(v>>1)^((v&1u)?0xedb88320u:0u);
            entry=v;
        }
        return lookup;
    }();
    auto c=0xffffffffu;
    for (unsigned char byte:bytes) c=table[(c^byte)&255u]^(c>>8);
    return ~c;
}

// Only stored ZIP32 entries. Sizes and CRCs are known up front. No directory
// traversal, filesystem enumeration, subprocess, timestamps or extra fields.
template<class Part>
std::string write_zip(std::span<const Part> parts,std::stop_token stop) {
    std::string out,central;
    std::size_t needed=22;
    for (const auto& part:parts) needed+=part.data.size()+76+2*part.name.size();
    out.reserve(needed);
    const auto word=[](std::string& s,std::size_t x) {
        if (x>0xffffu) throw std::length_error("ZIP16");
        s.push_back(static_cast<char>(x&255));
        s.push_back(static_cast<char>(x>>8));
    };
    const auto dword=[&](std::string& s,std::size_t x) {
        word(s,x&65535u);
        word(s,x>>16);
    };
    for (const auto& [name,data]:parts) {
        if (stop.stop_requested()) throw std::runtime_error("Cancelled");
        std::string common;
        word(common,20);
        word(common,0x0800); // UTF-8
        word(common,0);
        word(common,0);
        word(common,0x21); // 1980-01-01
        dword(common,crc32(data));
        dword(common,data.size());
        dword(common,data.size());
        word(common,name.size());
        word(common,0);
        dword(central,0x02014b50);
        word(central,20);
        central+=common;
        central.append(10,'\0');
        dword(central,out.size());
        central+=name;
        dword(out,0x04034b50);
        out+=common;
        out+=name;
        out+=data;
    }
    const auto offset=out.size();
    out+=central;
    dword(out,0x06054b50);
    dword(out,0);
    word(out,parts.size());
    word(out,parts.size());
    dword(out,central.size());
    dword(out,offset);
    word(out,0);
    return out;
}

std::string stored_zip(std::span<const ZipPart> parts,std::stop_token stop) {
    return write_zip(parts,stop);
}
std::string zip_views(std::span<const ZipView> parts,std::stop_token stop) {
    return write_zip(parts,stop);
}
} // namespace texhop
