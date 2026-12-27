#include "test.hpp"
#include <cstdio>
#include <cstdlib>
#include "app/reader_client.hpp"
#include "fake_port.hpp"

namespace {
// This executable cannot open the real clipboard, even in child mode.
std::expected<texhop::Snapshot,texhop::ClipboardError> mock_read(const texhop::Request& r) {
    using namespace texhop;
    auto port=std::make_unique<testing::Fake>();
    if (r.job_id==9001) Sleep(8000);
    if (r.job_id==9002) ExitProcess(41);
    if (r.job_id==9003) port->extra.excluded=true;
    if (r.job_id==9004) port->extra.embedded=true;
    if (r.job_id==9005) port->after_read=[&p=*port]{ ++p.seq; };
    if (r.job_id==9009)
        port->at(ClipboardFormat::Text)=testing::unicode(
            L"电流为 \\(I\\)，距导线 d 处的磁场为\r\n\\[ B=\\frac{\\mu_0 I}{2\\pi d} \\]");
    if (r.job_id==9006 || r.job_id==9007) {
        if (r.job_id==9007) port->extra={.unknown=true,.metafile=true};
        port->at(ClipboardFormat::Html)=encode_cf_html(testing::prior).value();
        port->at(ClipboardFormat::Text)=testing::unicode(L"\\(x\\)");
    }
    if (r.job_id==9010) port->replace(L"plain sample");
    if (r.job_id==9011) port->source.clear();
    port->seq=r.request_seq;
    if (r.job_id==9008) {
        port->at(testing::F::Text)=testing::unicode(L"x");
        port->at(testing::F::Html)=encode_cf_html("<math><mi>x</mi></math>").value();
    }
    Clipboard clipboard(std::move(port));
    return clipboard.read(r);
}
}

int main(int argc, char** argv) {
    if (argc>1 && std::string_view(argv[1])=="--texhop-reader") return texhop::reader::run(false,mock_read);
    if (argc==4 && std::string_view(argv[1])=="--test-reader-parent") {
        // Simulate an abrupt host exit with the reader still alive. Share
        // its PID only with the CTest process waiting for it to exit.
        auto map=reinterpret_cast<HANDLE>(std::strtoull(argv[2],nullptr,10));
        auto event=reinterpret_cast<HANDLE>(std::strtoull(argv[3],nullptr,10));
        wil::unique_mapview_ptr<DWORD> pid(static_cast<DWORD*>(
            MapViewOfFile(map,FILE_MAP_WRITE,0,0,sizeof(DWORD))));
        if (!pid) return 2;
        texhop::reader::Client client;
        if (!client.read({1,texhop::Mode::Manual,17},texhop::Clock::now()+std::chrono::seconds(3))) return 3;
        *pid=client.pid();
        if (WaitForSingleObject(event,5000)!=WAIT_OBJECT_0) return 4;
        ExitProcess(0);
    }
    int passed = 0;
    int failed = 0;
    for (const auto& [id, run] : test::cases()) {
        if (argc > 1 && id != argv[1] && !id.starts_with(std::string(argv[1]) + "_")) continue;
        try {
            run();
            std::printf("OK   %s\n", id.data());
            ++passed;
        } catch (const std::exception& ex) {
            std::fprintf(stderr, "FAIL %s %s\n", id.data(), ex.what());
            ++failed;
        } catch (...) {
            std::fprintf(stderr, "FAIL %s unknown exception\n", id.data());
            ++failed;
        }
    }
    std::printf("%d passed, %d failed\n", passed, failed);
    return failed || !passed ? 1 : 0;
}
