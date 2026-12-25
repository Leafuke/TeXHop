#pragma once
#include "app/result.hpp"

namespace texhop {
class DetailsDialog {
public:
    DetailsDialog(const RecentConversion& recent, std::function<bool()> can_restore)
        : recent_(recent), can_restore_(std::move(can_restore)) {}
    bool show(HWND owner);
    void refresh();
    static INT_PTR CALLBACK dispatch(HWND, UINT, WPARAM, LPARAM) noexcept;
private:
    const RecentConversion& recent_;
    std::function<bool()> can_restore_;
    HWND window_{};
    bool expanded_{};
};
} // namespace texhop
