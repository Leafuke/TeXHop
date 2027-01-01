#include "app/preferences.hpp"
#include "app/interaction.hpp"
#include "app/window_manager.hpp"
#include "app/result.hpp"
#include "fake_port.hpp"
#include <ctime>
#include <fstream>
#include <wil/resource.h>
#include <set>
#include <map>
#include <utility>

namespace {
using namespace texhop;
using namespace texhop::testing;

TEST(T40) {
    const auto folder = std::filesystem::temp_directory_path() /
        (L"TeXHop-QA-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64()));
    CHECK(std::filesystem::create_directory(folder));
    const auto path = folder / L"settings.v1";
    CHECK(load_config(path) == Preferences{});
    Preferences prefs{true, Scope::Exclude, {L"Code.exe", L"测试 笔记.exe"}, {L"ChatGPT.exe"}, recommended};
    CHECK(save_config(path, prefs));
    const auto loaded = load_config(path);
    CHECK(loaded && *loaded == prefs && loaded->automatic);
    CHECK(!loaded->policy().allows(L"cOdE.Exe"));
    CHECK(loaded->policy().allows(L"chatgpt.exe"));
    auto bad = prefs;
    bad.excluded.push_back(L"CODE.EXE");
    CHECK(!save_config(path, bad));
    CHECK(load_config(path) == prefs);
    bad.excluded.back() = L"app.exe\nother.exe";
    CHECK(!save_config(path, bad));
    prefs.automatic = false;
    prefs.scope = Scope::Include;
    CHECK(save_config(path, prefs) && load_config(path) == prefs);
    CHECK(!load_config(path)->policy().allows(L"abc.exe"));
    for (auto data : {"", "TeXHop-1\n1 1 0 0 0 0\n1\nx.exe\n", "TeXHop-1\n1 2 0 0 0 0\n700\nend\n",
                      "TeXHop-1\n1 0 0 0 0 0\n0\n0\nend\ntrailing", "\xff"}) {
        { std::ofstream out(path, std::ios::binary); out << data; }
        CHECK(!load_config(path));
        CHECK(!load_config(path).value_or(Preferences{}).automatic);
    }
    CHECK(std::filesystem::remove(folder/L"skip-key.v1"));
    CHECK(std::filesystem::remove(path));
    CHECK(std::filesystem::remove(folder));
}

TEST(T41) {
    for (auto mode : {Mode::Auto, Mode::Once, Mode::Manual}) {
        for (auto scope : {Scope::Global, Scope::Include, Scope::Exclude}) {
            auto policy = std::make_shared<SourcePolicy>(scope, std::vector<std::wstring>{L"code.EXE"});
            for (const auto& name : {L"", L"Code.exe", L"Other.exe"}) {
                auto backend = std::make_unique<Fake>();
                auto& port = *backend;
                Clipboard service(std::move(backend), {});
                port.source = name;
                Request request{1, mode, port.seq, {}, {}, policy};
                auto read = service.read(request);
                const bool match = port.source == L"Code.exe";
                const bool expected = mode == Mode::Manual || (!port.source.empty() &&
                    (scope == Scope::Global || (scope == Scope::Include) == match));
                CHECK(read.has_value() == expected);
                CHECK(port.body_reads == (expected ? 1 : 0) && !port.empties);
                if (!read) CHECK(read.error() == Error::SourceDenied);
                port.extra.excluded = true;
                port.body_reads = 0;
                CHECK(!service.read(request) && !port.body_reads && !port.empties);
                port.audit();
            }
        }
    }
    CHECK(!valid_app(L"C:\\a.exe") && !valid_app(L"*.exe") && !valid_app(L"app"));
    CHECK(valid_app(L"笔记 1.EXE"));
    CHECK(!SourcePolicy{Scope::Include, {}}.allows(L"Other.exe"));
}

TEST(T42) {
    CHECK(valid_keys({}) && valid_keys(recommended));
    for (auto key : {chord('C', HOTKEYF_CONTROL), chord('V', HOTKEYF_CONTROL),
         chord('V', HOTKEYF_CONTROL | HOTKEYF_ALT), chord(VK_F12), chord('B', 0)})
        CHECK(!valid_keys(Keys{key}));
    CHECK(!valid_keys(Keys{recommended[0], recommended[0]}));
    std::map<int, WORD> held;
    bool duplicate{};
    {
        Hotkeys hotkeys([&](int id, WORD key){
            return key != chord('Z') && held.try_emplace(id, key).second;
        }, [&](int id) { if (!held.erase(id)) duplicate = true; });
        CHECK(hotkeys.apply({}) && held.empty());
        CHECK(hotkeys.apply(recommended) && held.size() == shortcut_count);
        const auto first = held;
        const auto [skip_id,skip]=*held.rbegin();
        const auto trigger=MAKELPARAM(Hotkeys::modifiers(skip), LOBYTE(skip));
        CHECK(skip==chord('S') && hotkeys.action(skip_id,trigger)==skip_shortcut);
        auto changed=recommended;
        changed[skip_shortcut]=recommended[0];
        CHECK(!hotkeys.apply(changed) && held==first);
        changed[skip_shortcut]=chord('Z');
        CHECK(!hotkeys.apply(changed) && held==first);
        CHECK(hotkeys.action(skip_id,trigger)==skip_shortcut);
        auto failed = recommended;
        failed[0] = chord('T');
        failed[1] = chord('Z');
        CHECK(!hotkeys.apply(failed) && held == first);
        const auto [id, key] = *held.begin();
        const auto msg = MAKELPARAM(Hotkeys::modifiers(key), LOBYTE(key));
        CHECK(hotkeys.action(id, msg) == 0);
        CHECK(hotkeys.action(id, MAKELPARAM(0, LOBYTE(key))) == -1);
        auto swap = recommended;
        std::swap(swap[0], swap[2]);
        swap[3] = 0;
        CHECK(hotkeys.apply(swap) && hotkeys.action(id, msg) == 2 && held.size() == shortcut_count-1);
        CHECK(hotkeys.action(skip_id,trigger)==skip_shortcut);
        swap[skip_shortcut]=chord(VK_F9,HOTKEYF_ALT);
        CHECK(hotkeys.apply(swap) && hotkeys.action(skip_id,trigger)==-1);
        CHECK(hotkeys.apply({}) && held.empty() && hotkeys.action(id, msg) == -1);
        CHECK(hotkeys.apply(recommended));
    }
    CHECK(!duplicate && held.empty());
}

TEST(T42_startup_conflicts) {
    std::map<int,WORD> held;
    bool conflict=true;
    Hotkeys keys([&](int id,WORD key) {
        if (conflict && (key==recommended[1] || key==recommended[skip_shortcut])) return false;
        return held.emplace(id,key).second;
    },[&](int id){ held.erase(id); });
    CHECK(!keys.register_available(recommended));
    auto available=recommended;
    available[1]=available[skip_shortcut]=0;
    CHECK(keys.active_keys()==available && held.size()==3);
    const auto original=held;
    CHECK(!keys.apply(recommended) && held==original && keys.active_keys()==available);
    conflict=false;
    CHECK(keys.apply(recommended) && keys.active_keys()==recommended && held.size()==shortcut_count);
}

TEST(T43) {
    const auto target = login_command(LR"(D:\学习 工具\TeXHop.exe)");
    CHECK(target == LR"("D:\学习 工具\TeXHop.exe" --quiet)");
    CHECK(classify_login({}, target) == Login::Disabled);
    CHECK(classify_login(target, target) == Login::Enabled);
    CHECK(classify_login(login_command(LR"(D:\old\TeXHop.exe)"), target) == Login::Moved);
    CHECK(classify_login(L"foreign.exe", target) == Login::Unavailable);
    CHECK(classify_login({}, std::wstring(300, L'a')) == Login::Unavailable);
    CHECK(login_command(L"x\" -extra").empty());
    CHECK(classify_login({}, {}) == Login::Unavailable);
}

TEST(T76) {
    const auto dir=std::filesystem::temp_directory_path() /
        (L"TeXHop-Locale-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetTickCount64()));
    CHECK(std::filesystem::create_directory(dir));
    auto file=dir/L"settings.v1";
    const auto side=dir/L"language.v1";
    const Preferences old{true,Scope::Include,{L"Editor.exe"},{L"Test.exe"},recommended};
    CHECK(save_config(file,old));
    const auto stamp=std::filesystem::last_write_time(file);
    CHECK(load_language(file)==Language::System);
    for (auto choice : {Language::English,Language::Chinese,Language::System}) {
        CHECK(save_language(file,choice) && load_language(file)==choice);
        CHECK(load_config(file)==old && std::filesystem::last_write_time(file)==stamp);
    }
    { std::ofstream invalid(side); invalid<<"zh-CN-extra"; }
    CHECK(load_language(file)==Language::System && load_config(file)==old);
    CHECK(std::filesystem::remove(side) && std::filesystem::create_directory(side));
    CHECK(!save_language(file,Language::English) && load_config(file)==old);
    CHECK(std::filesystem::remove(side));
    CHECK(std::filesystem::remove(dir/L"skip-key.v1"));
    CHECK(std::filesystem::remove(file));
    CHECK(std::filesystem::remove(dir));
}
TEST(T237) {
    CHECK(confirmation_warning(FormatRisk::Object)==Msg::LossObject);
    CHECK(confirmation_warning(FormatRisk::Additional)==Msg::LossAdditional);
    CHECK(confirmation_warning(FormatRisk::Formatting)==Msg::LossFormatting);
    CHECK(confirmation_warning(FormatRisk::Chat)==Msg::LossChat);
    std::tm local{};
    local.tm_year=126;
    local.tm_mon=4;
    local.tm_mday=12;
    local.tm_hour=12;
    local.tm_min=59;
    local.tm_sec=42;
    local.tm_isdst=-1;
    const auto deadline=std::chrono::system_clock::from_time_t(std::mktime(&local))+OnceGate::timeout;
    for (auto lang:{Language::Chinese,Language::English}) {
        select_language(lang);
        CHECK(pending_copy_text(true,deadline)==message_text(Msg::SkipUntil,L"13:00:12"));
        CHECK(pending_copy_text(false,deadline)==message_text(Msg::OnceUntil,L"13:00:12"));
        CHECK(pending_copy_text(true,deadline)!=pending_copy_text(false,deadline));
    }
}
TEST(T77) {
    CHECK(resolve_language(Language::System,0x0804)==Language::Chinese);
    CHECK(resolve_language(Language::System,0x0404)==Language::Chinese);
    CHECK(resolve_language(Language::System,0x0409)==Language::English);
    CHECK(resolve_language(Language::System,0x040c)==Language::English);
    CHECK(resolve_language(Language::Chinese,0x0409)==Language::Chinese);
    auto placeholders=[](std::wstring_view value) {
        std::multiset<std::wstring> result;
        for(auto i=value.find(L'{');i!=value.npos;i=value.find(L'{',i+1)) {
            auto end=value.find(L'}',i);
            CHECK(end!=value.npos && end==i+2);
            result.emplace(value.substr(i,end-i+1));
        }
        return result;
    };
    for(const auto& t:translations) {
        CHECK(*t.zh && *t.en);
        CHECK(placeholders(t.zh)==placeholders(t.en));
        if (placeholders(t.zh).empty()) continue;
        for (auto fmt:{t.zh,t.en}) {
            int n=1;
            CHECK(!std::vformat(fmt,std::make_wformat_args(n,n,n,n,n,n,n,n)).empty());
        }
    }
    select_language(Language::English);
    CHECK(quantity(1,Msg::ConvertedOne,Msg::ConvertedMany)==L"Converted 1 equation");
    CHECK(quantity(2,Msg::ConvertedOne,Msg::ConvertedMany)==L"Converted 2 equations");
    CHECK(problem_text({ConvertCode::SourceMismatch,{},8,Conflict::Sign})==L"Equation 8 · Signs disagree");
    select_language(Language::Chinese);
    CHECK(problem_text({ConvertCode::SourceMismatch,{},8,Conflict::Sign})==L"第 8 式 · 正负号不一致");
    select_language(Language::System);
}

TEST(T103) {
    namespace fs=std::filesystem;
    const auto dir=fs::temp_directory_path()/std::format(L"TeXHop-theme-{}-{}",GetCurrentProcessId(),GetTickCount64());
    CHECK(fs::create_directory(dir));
    const auto path=dir/L"settings.v1",appearance=dir/L"appearance.v1";
    const auto cleanup=wil::scope_exit([&]{
        std::error_code ec;
        for (auto file:{path,appearance,dir/L"language.v1",dir/L"skip-key.v1",dir}) fs::remove(file,ec);
    });
    CHECK(load_appearance(path)==Appearance{} && should_introduce(path,false));
    CHECK(!should_introduce(path,true) && !should_introduce({},false));
    CHECK(save_language(path,Language::System) && !should_introduce(path,false));
    Preferences p;
    p.automatic=true;
    p.keys=recommended;
    CHECK(save_config(path,p));
    const auto stamp=fs::last_write_time(path);
    for (auto t:{Theme::System,Theme::Light,Theme::Dark})
        for (auto n:{Notice::Smart,Notice::Each,Notice::Issues}) {
            const Appearance value{t,n,true};
            CHECK(save_appearance(path,value) && load_appearance(path)==value);
        }
    CHECK(!save_appearance(path,{Theme(42)}) && !save_appearance({},{}));
    for (auto s:{"","TH1230","TH1202","TH11110","TH121","abc010"}) {
        std::ofstream(appearance,std::ios::binary)<<s;
        CHECK(load_appearance(path)==Appearance{} && !should_introduce(path,false));
        CHECK(load_config(path)==p && fs::last_write_time(path)==stamp);
    }
}
// Use fixed v0.9.0 bytes, independent of the current writer.
TEST(T107) {
    namespace fs = std::filesystem;
    const auto dir = fs::temp_directory_path() /
        std::format(L"TeXHop-upgrade-{}-{}", GetCurrentProcessId(), GetTickCount64());
    CHECK(fs::create_directory(dir));
    const auto config = dir/L"settings.v1", appearance = dir/L"appearance.v1", languagePath = dir/L"language.v1";
    const auto cleanup = wil::scope_exit([&] {
        std::error_code ec;
        for (const auto& file : {config, appearance, languagePath, dir}) fs::remove(file,ec);
    });
    std::ofstream(config,std::ios::binary) << "TeXHop-1\n1 1 1869 1874 1872 1857\n1\nCode.exe\n1\nNotes.exe\nend\n";
    std::ofstream(languagePath,std::ios::binary) << "en";
    std::ofstream(appearance,std::ios::binary) << "TH1211";
    const Preferences saved{true, Scope::Exclude, {L"Code.exe"}, {L"Notes.exe"},
        {chord('M'),chord('R'),chord('P'),chord('A')}};
    const Appearance style{Theme::Dark, Notice::Each, true};
    CHECK(load_config(config) == saved);
    CHECK(load_language(config) == Language::English);
    CHECK(load_appearance(config) == style);
    CHECK(!should_introduce(config,false));
    CHECK(save_appearance(config,{Theme::Light,Notice::Smart,true}));
    CHECK(load_config(config) == saved && load_language(config) == Language::English);
}

TEST(T106) {
    CHECK(shortcut_name(0).empty());
    CHECK(shortcut_name(recommended[0])==L"Ctrl+Alt+Shift+M");
    CHECK(shortcut_name(recommended[skip_shortcut])==L"Ctrl+Alt+Shift+S");
    CHECK(shortcut_name(chord(VK_F11,HOTKEYF_CONTROL))==L"Ctrl+F11");
    CHECK(shortcut_name(chord('8',HOTKEYF_ALT))==L"Alt+8");
}
TEST(T105) {
    wil::unique_hwnd window(CreateWindowExW(0,L"STATIC",L"test",0,0,0,0,0,HWND_MESSAGE,nullptr,nullptr,nullptr));
    CHECK(window);
    ui::shortcut_owner=window.get();
    const auto cleanup=wil::scope_exit([&]{ui::shortcut_owner=nullptr;ui::editing_key=nullptr;});
    CHECK(!ui::allowed(-1) && !ui::allowed(shortcut_count));
    for (int i=0;i<shortcut_count;++i) CHECK(!ui::allowed(i,true));
    for(int i=0;i<shortcut_count;++i) CHECK(ui::allowed(i));
    {
        ui::ShortcutScope settings(ui::Access::Settings);
        for(int i=0;i<shortcut_count;++i) CHECK(ui::allowed(i));
        ui::editing_key=window.get();
        for(int i=0;i<shortcut_count;++i) CHECK(!ui::allowed(i));
        ui::editing_key=nullptr;
        {
            ui::ShortcutScope blocked;
            for(int i=0;i<shortcut_count;++i) CHECK(!ui::allowed(i));
            CHECK(PostMessageW(window.get(),WM_HOTKEY,101,0));
            CHECK(PostMessageW(window.get(),WM_APP,0,0));
        }
        MSG message{};
        CHECK(!PeekMessageW(&message,window.get(),WM_HOTKEY,WM_HOTKEY,PM_REMOVE));
        CHECK(PeekMessageW(&message,window.get(),WM_APP,WM_APP,PM_REMOVE));
        CHECK(ui::allowed(skip_shortcut) && ui::allowed(3) && ui::allowed(0));
    }
    CHECK(ui::allowed(3));
}
} // namespace

TEST(T123) {
    using namespace texhop::ui;
    for (bool open:{false,true}) {
        const auto normal=open?TrayAction::Activate:TrayAction::Menu;
        CHECK(tray_action(NIN_SELECT,true,open)==normal);
        CHECK(tray_action(NIN_KEYSELECT,true,open)==normal);
        CHECK(tray_action(WM_CONTEXTMENU,true,open)==TrayAction::Menu);
        CHECK(tray_action(WM_LBUTTONUP,false,open)==normal);
        CHECK(tray_action(WM_RBUTTONUP,false,open)==TrayAction::Menu);
        CHECK(tray_action(WM_LBUTTONUP,true,open)==TrayAction::Ignore);
        CHECK(tray_action(WM_RBUTTONUP,true,open)==TrayAction::Ignore);
        CHECK(tray_action(WM_MOUSEMOVE,true,open)==TrayAction::Ignore);
    }
}

TEST(T176) {
    const auto dir=std::filesystem::temp_directory_path()/
        (L"TeXHop-wps-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetTickCount64()));
    const auto legacy=dir/L"settings.v1",flag=dir/L"wps.v1";
    CHECK(!load_wps({}) && !save_wps({},true) && !load_wps(legacy));
    Preferences p;
    p.automatic=true;
    CHECK(save_config(legacy,p));
    auto contents=[&] {
        std::ifstream f(legacy,std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(f),{});
    };
    const auto original=contents();
    CHECK(!load_wps(legacy) && save_wps(legacy,true) && load_wps(legacy));
    p.wps=true;
    CHECK(save_config(legacy,p) && contents()==original && !load_config(legacy)->wps);
    CHECK(save_wps(legacy,false) && !load_wps(legacy));
    for (auto data:{"THW","THW1x","THW2",""}) {
        { std::ofstream out(flag,std::ios::binary); out<<data; }
        CHECK(!load_wps(legacy));
    }
    CHECK(std::filesystem::remove(legacy) && std::filesystem::remove(flag) && std::filesystem::remove(dir));
}

TEST(T216) {
    const auto dir=std::filesystem::temp_directory_path()/
        (L"TeXHop-wpp-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetTickCount64()));
    const auto path=dir/L"settings.v1",slides=dir/L"wpp.v1";
    CHECK(!load_wpp({}) && !save_wpp({},true) && !load_wpp(path));
    CHECK(save_wpp(path,true) && load_wpp(path) && !load_wps(path) && !should_introduce(path,false));
    CHECK(save_wps(path,true) && load_wps(path) && load_wpp(path));
    CHECK(save_wpp(path,false) && !load_wpp(path) && load_wps(path));
    for (auto data:{"THW1","THP","THP1x","THP2",""}) {
        {std::ofstream out(slides,std::ios::binary);out<<data;}
        CHECK(!load_wpp(path) && load_wps(path));
    }
    CHECK(std::filesystem::remove(slides) && std::filesystem::remove(dir/L"wps.v1") && std::filesystem::remove(dir));
}

TEST(T232) {
    namespace fs=std::filesystem;
    const auto dir=fs::temp_directory_path()/std::format(L"TeXHop-skip-{}-{}",GetCurrentProcessId(),GetTickCount64());
    CHECK(fs::create_directory(dir));
    const auto path=dir/L"settings.v1", side=dir/L"skip-key.v1";
    const auto cleanup=wil::scope_exit([&]{
        std::error_code ec;
        for (const auto& file:{path,side,dir}) fs::remove(file,ec);
    });
    const Preferences old{true,Scope::Exclude,{L"Code.exe"},{},{chord('M'),chord('R'),chord('P'),chord('A')}};
    CHECK(save_config(path,old) && !fs::exists(side));
    auto expected=old;
    expected.keys[skip_shortcut]=chord(VK_F9,HOTKEYF_ALT);
    CHECK(save_config(path,expected) && load_config(path)==expected);
    Preferences draft;
    draft.wpp=true;
    {
        wil::unique_hfile lock(CreateFileW(path.c_str(),GENERIC_READ,0,nullptr,
                                          OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr));
        CHECK(lock && !load_config(path));
        CHECK(review_profile(path,draft)==ProfileReview::Rebuild && !draft.automatic);
    }
    CHECK(review_profile(path,draft)==ProfileReview::Reloaded && draft.wpp);
    CHECK(draft.automatic && !draft.policy().allows(L"Code.exe") &&
          draft.keys==expected.keys && load_config(path)==expected);
    {
        std::ifstream f(path,std::ios::binary);
        const std::string bytes(std::istreambuf_iterator<char>(f),{});
        CHECK(bytes=="TeXHop-1\n1 1 1869 1874 1872 1857\n1\nCode.exe\n0\nend\n");
    }
    auto bad=expected;
    bad.keys[skip_shortcut]=chord('C',HOTKEYF_CONTROL);
    CHECK(!save_config(path,bad) && load_config(path)==expected);
    bad.keys[skip_shortcut]=old.keys[0];
    CHECK(!save_config(path,bad) && load_config(path)==expected);
    auto unreadable=old;
    unreadable.skip_known=false;
    {
        wil::unique_hfile lock(CreateFileW(side.c_str(),GENERIC_READ,0,nullptr,
                                          OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr));
        CHECK(lock && load_config(path)==unreadable);
        CHECK(save_main_config(path,unreadable));
        CHECK(!save_config(path,old)); // Do not claim that the locked key was cleared.
    }
    CHECK(load_config(path)==expected);
    // The lock can be gone by the time a different change is applied.
    const auto stamp=fs::last_write_time(side);
    unreadable.automatic=false;
    auto toggled=expected;
    toggled.automatic=false;
    CHECK(save_config(path,unreadable) && load_config(path)==toggled);
    CHECK(fs::last_write_time(side)==stamp);
    CHECK(save_main_config(path,old) && load_config(path)==expected);
    // Denying replacement of the main file must roll back the fifth chord.
    {
        wil::unique_hfile lock(CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,
                                          OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr));
        CHECK(lock && !save_config(path,old) && load_config(path)==expected);
    }
    CHECK(save_config(path,old) && load_config(path)==old);
    { std::ofstream out(side,std::ios::binary); out<<"THK1M\x07"; }
    auto conflict=load_config(path).value();
    CHECK(!conflict.skip_known && !conflict.keys[skip_shortcut]);
    conflict.keys[0]=chord('N');
    conflict.skip_known=true; // explicit Clear while the conflicting chord is inactive
    CHECK(save_config(path,conflict) && load_config(path)==conflict);
    CHECK(save_config(path,expected) && fs::remove(path));
    auto orphan=load_config(path).value();
    CHECK(!orphan.skip_known && !orphan.keys[skip_shortcut]);
    CHECK(save_config(path,old) && load_config(path)==old);
    for (auto bytes:{"","THK1","THK2S\x07","THK1S\x07!","THK1C\x02","THK1S\xff"}) {
        { std::ofstream out(side,std::ios::binary); out<<bytes; }
        CHECK(load_config(path)==old);
    }
    CHECK(fs::remove(side) && fs::create_directory(side));
    unreadable.automatic=true;
    CHECK(!save_config(path,expected) && load_config(path)==unreadable);
}
