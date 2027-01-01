#include "app/preferences.hpp"
#include <memory>
#include <winrt/Windows.ApplicationModel.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Storage.h>
#include <wil/resource.h>

namespace texhop::store {
namespace {
using namespace winrt::Windows::ApplicationModel;
using namespace winrt::Windows::Foundation;

Login classify(StartupTaskState state) noexcept {
    switch (state) {
    case StartupTaskState::Disabled: return Login::Disabled;
    case StartupTaskState::Enabled: return Login::Enabled;
    case StartupTaskState::DisabledByUser:
    case StartupTaskState::DisabledByPolicy: return Login::Blocked;
    case StartupTaskState::EnabledByPolicy: return Login::Enforced;
    default: return Login::Unavailable;
    }
}

// Owned by the tray's factory on its STA. Cancel is best effort. Never start
// another change while a previously submitted enable is still in flight.
struct StartupState {
    IAsyncOperation<StartupTaskState> enabling{nullptr};
    bool submitting{};
};

class Operation final : public LoginOperation {
public:
    Operation(std::shared_ptr<StartupState> state, std::optional<bool> change)
        : state_(std::move(state)), change_(change) {}

    std::optional<Login> advance(const Wake& wake,std::chrono::steady_clock::time_point until) noexcept override try {
        if (cancelled_) return Login::Unavailable;
        if (enabling_) {
            if (enabling_.Status()!=AsyncStatus::Completed) return Login::Unavailable;
            const auto result=enabling_.GetResults();
            if (state_->enabling==enabling_) state_->enabling=nullptr;
            return classify(result);
        }
        if (!lookup_) {
            auto& previous=state_->enabling;
            if (state_->submitting || (previous && previous.Status()==AsyncStatus::Started))
                return Login::Unavailable;
            previous=nullptr;
            lookup_=StartupTask::GetAsync(TEXHOP_STARTUP_TASK);
            lookup_.Completed([wake](auto const&,auto) noexcept { wake(); });
            return {};
        }
        if (lookup_.Status()!=AsyncStatus::Completed) return Login::Unavailable;
        const auto task=lookup_.GetResults();
        const auto state=task.State();
        if (!change_ || cancelled_ || std::chrono::steady_clock::now()>=until) return classify(state);
        if (state_->submitting || state_->enabling) return Login::Unavailable;
        state_->submitting=true;
        auto release=wil::scope_exit([&]{state_->submitting=false;});
        if (*change_ && state==StartupTaskState::Disabled) {
            enabling_=task.RequestEnableAsync();
            state_->enabling=enabling_;
            if (cancelled_) { enabling_.Cancel(); return Login::Unavailable; }
            enabling_.Completed([wake](auto const&,auto) noexcept { wake(); });
            return {};
        }
        if (!*change_ && state==StartupTaskState::Enabled) {
            task.Disable();
            return classify(task.State());
        }
        return classify(state);
    } catch (...) { return Login::Unavailable; }

    void cancel() noexcept override {
        cancelled_=true;
        try {
            if (enabling_) enabling_.Cancel();
            else if (lookup_) lookup_.Cancel();
        } catch (...) {}
    }
private:
    std::shared_ptr<StartupState> state_;
    std::optional<bool> change_;
    bool cancelled_{};
    IAsyncOperation<StartupTask> lookup_{nullptr};
    IAsyncOperation<StartupTaskState> enabling_{nullptr};
};
}

std::filesystem::path config() noexcept try {
    const auto path=winrt::Windows::Storage::ApplicationData::Current().LocalFolder().Path();
    if (path.empty()) return {};
    return std::filesystem::path(path.c_str()) / L"settings.v1";
} catch (...) { return {}; }

BeginLogin startup() {
    return [state=std::make_shared<StartupState>()](std::optional<bool> change) {
        return std::make_shared<Operation>(state,change);
    };
}
} // namespace texhop::store
