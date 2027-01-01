#pragma once
#include "test.hpp"
#include "core/clipboard_port.hpp"
#include "core/converter.hpp"
#include "core/resource.hpp"
#include "core/unicode.hpp"
#include "ids.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstring>
#include <set>
#include <utility>

namespace texhop::testing {
using namespace texhop;
using F = ClipboardFormat;
using Error = ClipboardError;
using State = CommitState;
using Bytes = std::vector<std::byte>;
using View = std::string_view;

constexpr auto input = L"磁场、μ、𝑩、🧲\r\n\\(x\\)\n\n  \t";
constexpr auto fragment =
    "<p>磁场、μ、𝑩、🧲 <math xmlns=\"http://www.w3.org/1998/Math/MathML\"><mi>x</mi></math></p>";
constexpr auto prior = "<p>\\(x\\)</p>";

inline Bytes bytes(View text) {
    auto data = std::as_bytes(std::span{text.data(), text.size()});
    return {data.begin(), data.end()};
}

inline Bytes unicode(std::wstring text) {
    auto data = std::as_bytes(std::span{text.c_str(), text.size() + 1});
    return {data.begin(), data.end()};
}

inline View raw(const Bytes& data) { return {reinterpret_cast<const char*>(data.data()), data.size()}; }

struct Fake final : ClipboardPort {
    std::array<Bytes, std::size_t(F::Wpp)+1> contents;
    std::uint32_t seq{17};
    ClipboardFormats extra;
    bool opened{}, owner{}, invalid_access{}, refuse_empty{}, fail_enum{};
    int opens{}, closes{}, empties{}, reads{}, body_reads{}, flags{}, attempts{}, inventories{};
    int allocations{}, created{}, freed{}, transferred{}, lock_calls{}, locked{}, unlocked{};
    std::array<F, 16> order{};
    std::set<int> busy, fail_close, fail_copy, fail_alloc, fail_lock, fail_set;
    std::function<void()> after_open, after_read, after_empty;

    Fake() { at(F::Text) = unicode(input); }
    Bytes& at(F format) { return contents[static_cast<std::size_t>(format)]; }
    void replace(std::wstring text) {
        CHECK(!opened);
        contents = {};
        at(F::Text) = unicode(text);
        seq += 13;
        owner = false;
    }
    void audit() const {
        CHECK(!opened && !invalid_access);
        CHECK(locked == unlocked);
        CHECK(created == freed + transferred);
        CHECK(opens == closes + static_cast<int>(busy.size()));
    }
    ClipboardError open() noexcept override {
        if (opened) invalid_access = true;
        if (busy.contains(++opens)) return Error::Busy;
        opened = true;
        if (after_open) after_open();
        return Error::None;
    }
    unsigned synthesized_on_close{};
    bool close() noexcept override {
        if (!opened) invalid_access = true;
        opened = false;
        if (owner) seq += std::exchange(synthesized_on_close, 0u);
        return !fail_close.contains(++closes);
    }
    std::uint32_t sequence() noexcept override {
        if (!opened) invalid_access = true;
        return seq;
    }
    std::uint32_t published_sequence(std::uint32_t previous) noexcept override {
        if (opened) invalid_access = true;
        return owner ? seq : previous;
    }
    bool own_window() noexcept override { return owner; }
    std::uintptr_t identity{123};
    std::uintptr_t owner_id() noexcept override { return identity; }
    std::wstring source{L"ChatGPT.exe"};
    std::wstring source_name() override { return source; }
    std::expected<ClipboardFormats, ClipboardError> formats(FormatNames* names=nullptr) noexcept override {
        if (!opened) invalid_access = true;
        if (fail_enum) return std::unexpected(Error::ReadFailed);
        auto result = extra;
        result.text = !at(F::Text).empty();
        result.html = !at(F::Html).empty();
        result.history = !at(F::History).empty();
        result.cloud = !at(F::Cloud).empty();
        result.marker=!at(F::Marker).empty();
        result.dedicated_math |= result.marker;
        if (names) {
            ++inventories;
            if (result.text) names->append(L"CF_UNICODETEXT");
            if (result.html) names->append(L"HTML Format");
            if (result.unknown) names->append(L"Test \"attachment\"");
        }
        result.unknown |= !at(F::Wps).empty() || !at(F::Wpp).empty();
        return result;
    }
    std::expected<Bytes, ClipboardError> copy(F format, std::size_t max_bytes) override {
        if (!opened) invalid_access = true;
        if (format == F::Text || format == F::Html) ++body_reads;
        else ++flags;
        if (fail_copy.contains(++reads)) return std::unexpected(Error::ReadFailed);
        if (at(format).size() > max_bytes) return std::unexpected(Error::TooLarge);
        if (fail_lock.contains(++lock_calls)) return std::unexpected(Error::ReadFailed);
        ++locked;
        auto payload = clipboard_payload(format, at(format));
        Bytes result(payload.begin(), payload.end());
        ++unlocked;
        if (after_read) after_read();
        return result;
    }
    bool empty() noexcept override {
        if (!opened) invalid_access = true;
        ++empties;
        if (refuse_empty) return false;
        contents = {};
        ++seq;
        owner = true;
        if (after_empty) after_empty();
        return true;
    }

    struct Block final : ClipboardBlock {
        Fake& port;
        F format;
        Bytes data;
        bool attempted{}, sent{};
        Block(Fake& p, F f, std::span<const std::byte> b)
            : port(p), format(f), data(b.begin(), b.end()) { ++port.created; }
        ~Block() override { if (!sent) ++port.freed; }
        bool publish() noexcept override {
            if (!port.opened || !port.owner || attempted) port.invalid_access = true;
            attempted=true;
            if (port.attempts < static_cast<int>(port.order.size())) port.order[port.attempts] = format;
            ++port.attempts;
            if (port.fail_set.contains(port.attempts)) return false;
            port.at(format) = std::move(data);
            sent = true;
            ++port.seq;
            ++port.transferred;
            return true;
        }
    };
    std::unique_ptr<ClipboardBlock> prepare(F format, std::span<const std::byte> data) noexcept override {
        if (opened) invalid_access = true;
        if (fail_alloc.contains(++allocations)) return {};
        auto block = std::make_unique<Block>(*this, format, data);
        if (fail_lock.contains(++lock_calls)) return {};
        ++locked;
        ++unlocked;
        return block;
    }
};

} // namespace texhop::testing
