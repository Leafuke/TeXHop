#pragma once
#include "app/result.hpp"

namespace texhop {
class DetailsDialog {
public:
    DetailsDialog(const RecentConversion& recent, std::function<bool()> can_restore, std::function<void()> restore={},
                  std::function<void()> retry={})
        : recent_(recent), can_restore_(std::move(can_restore)), restore_(std::move(restore)), retry_(std::move(retry)) {}

    void refresh();
    static INT_PTR CALLBACK dispatch(HWND, UINT, WPARAM, LPARAM) noexcept;
private:
    const RecentConversion& recent_;
    std::function<bool()> can_restore_;
    std::function<void()> restore_,retry_;
    HWND window_{};
    bool expanded_{};
};
} // namespace texhop
