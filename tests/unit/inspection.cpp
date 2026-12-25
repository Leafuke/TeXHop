#include "fake_port.hpp"
#include "core/inspection.hpp"
#include <memory>

namespace {
using namespace texhop;
using namespace texhop::testing;
TEST(T72) {
    Snapshot s{};
    s.original=L"x² $y$";
    s.html_backup=encode_cf_html("<math><msup><mi>x</mi><mn>2</mn></msup></math> $y$").value();
    auto r=inspection::inspect(s);
    CHECK(r && r->inlines==2 && r->preserved==1);
    s.original=L"x³ $y$";
    CHECK(inspection::inspect(s)->issue==ConvertCode::SourceMismatch);
    s.original=to_utf16(resource(IDR_LECTURE_TEXT)).value();
    s.html_backup=encode_cf_html(resource(IDR_LECTURE_HTML)).value();
    r=inspection::inspect(s);
    CHECK(r && r->route==InputPath::Rich && r->layout==inspection::Layout::List);
    CHECK(r->inlines==2 && r->displays==1);
    CHECK(inspection::synthesize(*r));
}
TEST(T73) {
    auto port=std::make_unique<Fake>();
    auto& p=*port;
    Clipboard clipboard(std::move(port));
    p.replace(L"secret $x$");
    p.at(F::Html)=encode_cf_html("<b>secret $x$</b>").value();
    p.extra.excluded=true;
    auto result=inspection::read_only(clipboard,p.seq);
    CHECK(!result && p.body_reads==0 && p.empties==0);
    p.extra.excluded=false;
    const auto before=p.contents;
    result=inspection::read_only(clipboard,p.seq);
    CHECK(result && result->layout==inspection::Layout::Bold && result->begin>0 && result->end>result->begin);
    CHECK(!inspection::describe(result).contains("secret"));
    auto example=inspection::synthesize(*result);
    CHECK(example && !example->original.contains(L"secret"));
    CHECK(!raw(example->html_backup).contains("secret"));
    CHECK(p.empties==0 && p.contents==before && p.allocations==0);
    p.audit();
}
TEST(T74) {
    Snapshot s{};
    s.original=L"private $a$ x²";
    s.html_backup=encode_cf_html("<a href='https://example.org/private'>private</a> $a$ <span data-math-source='x^3'>x²</span>").value();
    auto r=inspection::inspect(s);
    CHECK(r && r->conflict==Conflict::Exponent && r->first==2 && !r->published_candidate);
    const auto sample=inspection::synthesize(*r);
    CHECK(sample && !raw(sample->html_backup).contains("private") && !raw(sample->html_backup).contains("x^3"));
    CHECK(inspection::inspect(*sample)->conflict==Conflict::Exponent);
    s.html_backup.resize(10);
    CHECK(!inspection::inspect(s));
}
TEST(T75) {
    Snapshot s{};
    s.original=L"note $x$ $\\unknown$";
    auto r=inspection::inspect(s);
    CHECK(r && r->published_candidate && r->literal==1 && r->first==2 && inspection::synthesize(*r));
    s.original=L"note $x$ $\\unknown$ $\\bad$";
    r=inspection::inspect(s);
    CHECK(r && !inspection::synthesize(*r));
}
} // namespace
