#pragma once

#include "core/clipboard.hpp"

namespace texhop {

enum class ClipboardFormat { Text, Html, History, Cloud, Marker, QQ, WeChat, Rtf };

struct ClipboardFormats {
    bool text{}, html{}, history{}, cloud{};
    bool excluded{}, dedicated_math{}, unsupported{};
    // Presence only. No provenance value is read, logged or republished.
    bool chromium_token{}, chromium_url{};
    bool ole{}, enterprise{}, legacy_text{}, rtf{}, qq{}, wechat{}, chat_metadata{};
    bool embedded{}, office{}, files{}, chat_object{};
    [[nodiscard]] std::uint32_t mask() const noexcept;
    bool operator==(const ClipboardFormats&) const noexcept = default;
};

// A movable allocation can outlive the logical string stored in it. Only the
// bytes through the first terminator belong to that string. Ignore padding
// instead of copying it into a backup or republishing unrelated memory.
std::span<const std::byte> clipboard_payload(ClipboardFormat format,
                                             std::span<const std::byte> memory) noexcept;

// A single prepared allocation. Destruction must free it unless publish()
// successfully transferred ownership. No allocation is needed after empty().
class ClipboardBlock {
public:
    virtual ~ClipboardBlock() = default;
    virtual bool publish() noexcept = 0;
};

// Each copy checks the source size before locking and returns owned bytes.
// Never pass borrowed objects from the OS to the policy or conversion layers.
class ClipboardPort {
public:
    virtual ~ClipboardPort() = default;
    virtual ClipboardError open() noexcept = 0;
    virtual bool close() noexcept = 0;
    virtual std::uint32_t sequence() noexcept = 0;
    // Windows may synthesize locale and legacy text while closing. Only
    // accept a later sequence if this window still owns the publication.
    virtual std::uint32_t published_sequence(std::uint32_t before_close) noexcept {
        return before_close;
    }
    virtual bool own_window() noexcept = 0;
    virtual std::uintptr_t owner_id() noexcept { return 0; }
    virtual bool personal() noexcept { return false; }
    virtual std::wstring source_name() = 0;
    virtual std::expected<ClipboardFormats, ClipboardError> formats() noexcept = 0;
    virtual std::expected<std::vector<std::byte>, ClipboardError>
        copy(ClipboardFormat format, std::size_t max_bytes) = 0;
    virtual std::unique_ptr<ClipboardBlock> prepare(ClipboardFormat format,
                                                    std::span<const std::byte> bytes) noexcept = 0;
    virtual bool empty() noexcept = 0;
};

} // namespace texhop
