#include "app/preferences.hpp"
#include <objbase.h>
#include <memory>
#include <winrt/Windows.ApplicationModel.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Storage.h>
#include <wil/resource.h>

namespace texhop::store {
namespace {
using namespace winrt::Windows::ApplicationModel;

// Keep StartupTask calls on the UI apartment. The completion callback can
// outlive a timed-out request, so it owns a reference to the event.
template<class T>
T result(const winrt::Windows::Foundation::IAsyncOperation<T>& op) {
    auto done=std::make_shared<wil::unique_handle>(CreateEventW(nullptr,TRUE,FALSE,nullptr));
    if (!*done) winrt::throw_last_error();
    op.Completed([done](auto const&, auto) noexcept { SetEvent(done->get()); });
    HANDLE event=done->get();
    DWORD index{};
    const auto hr=CoWaitForMultipleHandles(0,3000,1,&event,&index);
    if (FAILED(hr)) {
        op.Cancel();
        winrt::throw_hresult(hr);
    }
    return op.GetResults();
}
StartupTask task() { return result(StartupTask::GetAsync(L"TexHopLogin")); }
}

std::filesystem::path config() noexcept try {
    const auto path=winrt::Windows::Storage::ApplicationData::Current().LocalFolder().Path();
    if (path.empty()) return {};
    return std::filesystem::path(path.c_str()) / L"settings.v1";
} catch (...) { return {}; }

Login startup() noexcept try {
    switch (task().State()) {
    case StartupTaskState::Disabled: return Login::Disabled;
    case StartupTaskState::Enabled: return Login::Enabled;
    case StartupTaskState::DisabledByUser:
    case StartupTaskState::DisabledByPolicy: return Login::Blocked;
    case StartupTaskState::EnabledByPolicy: return Login::Enforced;
    default: return Login::Unavailable;
    }
} catch (...) { return Login::Unavailable; }

bool set_startup(bool enabled) noexcept try {
    const auto item=task();
    const auto state=item.State();
    if (enabled) {
        if (state==StartupTaskState::Enabled) return true;
        return state==StartupTaskState::Disabled &&
               result(item.RequestEnableAsync())==StartupTaskState::Enabled;
    }
    if (state==StartupTaskState::Enabled) item.Disable();
    return item.State()==StartupTaskState::Disabled;
} catch (...) { return false; }
}
