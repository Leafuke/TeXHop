#include "test.hpp"
#include "core/scheduler.hpp"

using namespace texhop;
using namespace std::chrono_literals;

TEST(T14) {
    OnceGate gate;
    const auto t = Clock::time_point{};
    using D = OnceGate::Decision;
    CHECK(!gate.arm(0, t));
    CHECK(gate.arm(17, t));
    CHECK(gate.observe(17, false, t + 2s) == D::Ignore);
    CHECK(gate.observe(19, true, t + 3s) == D::Ignore);
    CHECK(gate.observe(20, false, t + 4s) == D::Take);
    CHECK(!gate.armed());
    CHECK(gate.observe(21, false, t + 5s) == D::Ignore);
    CHECK(gate.arm(22, t));
    CHECK(gate.observe(23, false, t + 30s) == D::Expired);
    CHECK(!gate.armed());
    CHECK(gate.arm(24, t));
    CHECK(gate.observe(0, false, t) == D::Unavailable);
    CHECK(gate.arm(25, t));
    gate.reset();
    CHECK(!gate.armed());

    Scheduler q;
    const auto one = q.submit(Mode::Once,27,{.deadline=t+30s});
    const auto req = q.take();
    CHECK(req && req->request_seq == 27);
    CHECK(!q.begin_commit(one, t + 30s));
    q.finish(one);
    const auto two = q.submit(Mode::Manual, 32);
    const auto pending = q.take();
    q.cancel();
    CHECK(pending && pending->stop.stop_requested());
    CHECK(!q.begin_commit(two, t));
    q.finish(two);
    CHECK(!q.take());
}

TEST(T30) {
    Scheduler q;
    const auto t = Clock::time_point{};
    const auto id = q.submit(Mode::Manual, 100);
    const auto delayed = q.take();
    CHECK(delayed);
    for (unsigned seq = 101; seq <= 110; ++seq) {
        CHECK(q.submit(Mode::Manual, seq) > id);
        CHECK(!q.take());
    }
    CHECK(delayed->stop.stop_requested());
    CHECK(!q.begin_commit(id, t));
    q.finish(id);
    const auto last = q.take();
    CHECK(last && last->request_seq == 110);
    CHECK(q.begin_commit(last->job_id, t));
    CHECK(!q.begin_commit(last->job_id, t));
    // Cancellation may drain the queue but must not interrupt publication.
    CHECK(q.submit(Mode::Manual, 111) > last->job_id);
    q.cancel();
    CHECK(!last->stop.stop_requested());
    q.finish(last->job_id);
    CHECK(!q.take());
}

TEST(T97) {
    Scheduler q;
    CHECK(!q.warmed() && !q.take_warmup());
    q.request_warmup();
    const auto first=q.take_warmup();
    CHECK(first && !first->stop_requested() && !q.take_warmup());
    const auto job=q.submit(Mode::Once,21);
    CHECK(job==1 && first->stop_requested());
    q.finish_warmup(false);
    CHECK(!q.take_warmup() && q.take()->job_id==job);
    q.finish(job);
    q.request_warmup();
    const auto second=q.take_warmup();
    q.cancel();
    CHECK(second && second->stop_requested());
    q.finish_warmup(false);
    q.request_warmup();
    CHECK(q.take_warmup());
    q.finish_warmup(true);
    q.request_warmup();
    CHECK(!q.take_warmup() && q.warmed());
}

TEST(T98) {
    for (auto mode:{Mode::Manual,Mode::Once}) {
        Scheduler q;
        const auto id=q.submit(mode,11);
        const auto req=q.take();
        CHECK(req && !q.cancel_stale(id,12)); // delayed rendering
        q.captured(id,12);
        CHECK(!q.cancel_stale(id,12) && !q.cancel_stale(id+1,13));
        CHECK(q.cancel_stale(id,13) && req->stop.stop_requested());
        CHECK(!q.begin_commit(id,Clock::now()));
        q.finish(id);
        const auto next=q.submit(mode,13);
        const auto active=q.take();
        q.captured(next,13);
        CHECK(q.begin_commit(next,Clock::now()));
        CHECK(!q.cancel_stale(next,14) && !active->stop.stop_requested());
        q.finish(next);
    }
}

TEST(T135) {
    AutoGate gate;
    Scheduler scheduler;
    CHECK(gate.start(10) && gate.take(11,false));
    const auto id=scheduler.submit(Mode::Auto,11);
    auto r=scheduler.take();
    CHECK(r && !scheduler.captured_version(id,12));
    scheduler.captured(id,12);
    CHECK(gate.take(12,false) && scheduler.captured_version(id,12));
    CHECK(!gate.take(12,false));
    CHECK(gate.take(13,false) && !scheduler.captured_version(id,13));
    CHECK(scheduler.submit(Mode::Auto,13)!=id);
    CHECK(r->stop.stop_requested() && !scheduler.captured_version(id,12));
}

TEST(T229) {
    using D=AutoGate::Decision;
    AutoGate automatic;
    OnceGate skip;
    const auto t=Clock::time_point{};
    CHECK(automatic.start(17) && skip.arm(17,t));
    CHECK(automatic.observe(17,false,false,skip,t)==D::Ignore);
    CHECK(automatic.observe(18,true,false,skip,t)==D::Ignore);
    CHECK(automatic.observe(18,false,false,skip,t)==D::Ignore);
    CHECK(automatic.observe(19,false,true,skip,t)==D::Ignore);
    CHECK(automatic.observe(19,false,false,skip,t)==D::Ignore && skip.armed());
    CHECK(automatic.observe(37,false,false,skip,t+29999ms)==D::Skip && !skip.armed());
    CHECK(automatic.observe(37,false,false,skip,t+29999ms)==D::Ignore);
    CHECK(automatic.observe(38,false,false,skip,t+29999ms)==D::Convert);
    // Expiry is checked even if the timer hasn't been dispatched yet.
    CHECK(skip.arm(38,t));
    CHECK(automatic.observe(39,false,false,skip,t+30s)==D::Convert && !skip.armed());
    CHECK(skip.arm(39,t));
    skip.reset();
    CHECK(automatic.observe(40,false,false,skip,t)==D::Convert);
    CHECK(skip.arm(40,t));
    CHECK(automatic.observe(0,false,false,skip,t)==D::Unavailable && !skip.armed());
    CHECK(automatic.observe(41,false,false,skip,t)==D::Convert);
    CHECK(automatic.start(UINT32_MAX) && skip.arm(UINT32_MAX,t));
    CHECK(automatic.observe(1,false,false,skip,t)==D::Skip);
    CHECK(automatic.observe(2,false,false,skip,t)==D::Convert);
}
