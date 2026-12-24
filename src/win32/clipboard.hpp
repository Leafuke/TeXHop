#pragma once

#include "core/clipboard.hpp"

#include <windows.h>

namespace texhop {

class WinClipboard final : public Clipboard {
public:
    explicit WinClipboard(HWND worker_window);

    // Explicitly invoked by the isolated, fixed-input Office probe only.
    // Destructive: never reads the user's clipboard or publishes a marker.
    using Clipboard::publish_fixture;
};

} // namespace texhop
