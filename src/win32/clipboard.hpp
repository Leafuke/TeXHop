#pragma once

#include "core/clipboard.hpp"

#include <windows.h>

namespace texhop {

struct ClipboardFormats;
bool classify_standard(ClipboardFormats& formats,UINT id) noexcept;

class WinClipboard final : public Clipboard {
public:
    explicit WinClipboard(HWND worker_window);
};

} // namespace texhop
