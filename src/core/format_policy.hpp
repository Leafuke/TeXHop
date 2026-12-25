#pragma once
#include "core/clipboard_port.hpp"

namespace texhop {
ClipboardError preflight(const ClipboardFormats& formats,Mode mode) noexcept;
// Additional formats can restrict publication but never supply formula source.
FormatRisk assess_formats(ClipboardPort& port,const ClipboardFormats& formats,
                          std::wstring_view original);
void classify_registered(ClipboardFormats& formats,std::wstring_view name) noexcept;
}
