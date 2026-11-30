#include "guard/core.hpp"

#include <cstddef>
#include <cstdio>

namespace {

int g_checks = 0;
int g_failures = 0;

const char* verdict_name(guard::Verdict v) {
    switch (v) {
        case guard::Verdict::Accept: return "Accept";
        case guard::Verdict::NoPending: return "NoPending";
        case guard::Verdict::Mismatch: return "Mismatch";
        case guard::Verdict::Expired: return "Expired";
        case guard::Verdict::Replay: return "Replay";
    }
    return "?";
}

void fail(int line, const char* expr, const char* detail) {
    ++g_failures;
    if (detail != nullptr) {
        std::fprintf(stderr, "FAIL %s:%d: %s [%s]\n", __FILE__, line, expr, detail);
    } else {
        std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, line, expr);
    }
}

#define CHECK(expr)                                  \
    do {                                             \
        ++g_checks;                                  \
        if (!(expr)) fail(__LINE__, #expr, nullptr); \
    } while (0)

#define CHECK_VERDICT(actual, expected)                                        \
    do {                                                                       \
        ++g_checks;                                                            \
        const guard::Verdict v_ = (actual);                                    \
        if (v_ != (expected)) {                                                \
            fail(__LINE__, #actual " == " #expected, verdict_name(v_));        \
        }                                                                      \
    } while (0)

// -- tests -------------------------------------------------------------

void test_accept_on_match() {
    guard::PlayerGuard g;
    g.Open(42, 100.0, 0xABCDEF01u);
    CHECK(g.pending_id() == 42);
    CHECK(g.rejects() == 0);
    CHECK_VERDICT(g.Evaluate(42, 100.5, true), guard::Verdict::Accept);
    CHECK(g.rejects() == 0);
    // Pending remains readable after consumption.
    CHECK(g.pending_id() == 42);
}

void test_mismatch_keeps_pending() {
    guard::PlayerGuard g;
    g.Open(10, 5.0, 0u);
    CHECK_VERDICT(g.Evaluate(11, 6.0, true), guard::Verdict::Mismatch);
    CHECK(g.rejects() == 1);
    CHECK(g.pending_id() == 10);
    // The original dialog is still usable after a foreign response.
    CHECK_VERDICT(g.Evaluate(10, 6.0, true), guard::Verdict::Accept);
    CHECK(g.rejects() == 1);
}

void test_open_replaces_pending() {
    guard::PlayerGuard g;
    g.Open(1, 0.0, 0u);
    g.Open(2, 1.0, 0u);
    CHECK(g.pending_id() == 2);
    CHECK_VERDICT(g.Evaluate(1, 2.0, true), guard::Verdict::Mismatch);
    CHECK_VERDICT(g.Evaluate(2, 2.0, true), guard::Verdict::Accept);
}

void test_expired() {
    guard::PlayerGuard g;
    g.SetMaxAge(30.0);
    g.Open(1, 100.0, 0u);
    CHECK_VERDICT(g.Evaluate(1, 129.5, true), guard::Verdict::Accept);

    g.Open(2, 100.0, 0u);
    CHECK_VERDICT(g.Evaluate(2, 130.0, true), guard::Verdict::Expired);
    CHECK(g.rejects() == 1);
    CHECK(g.pending_id() == 2);
    // Still expired later; the stale entry is not consumed or cleared.
    CHECK_VERDICT(g.Evaluate(2, 200.0, true), guard::Verdict::Expired);
    CHECK(g.rejects() == 2);

    // Default age is 300 s.
    guard::PlayerGuard d;
    d.Open(5, 0.0, 0u);
    CHECK_VERDICT(d.Evaluate(5, 299.999, true), guard::Verdict::Accept);
    d.Open(6, 0.0, 0u);
    CHECK_VERDICT(d.Evaluate(6, 300.0, true), guard::Verdict::Expired);
}

void test_replay() {
    guard::PlayerGuard g;
    g.Open(9, 0.0, 0u);
    CHECK_VERDICT(g.Evaluate(9, 1.0, true), guard::Verdict::Accept);
    CHECK_VERDICT(g.Evaluate(9, 1.0, true), guard::Verdict::Replay);
    CHECK(g.rejects() == 1);
    CHECK_VERDICT(g.Evaluate(9, 2.0, true), guard::Verdict::Replay);
    CHECK(g.rejects() == 2);
}

void test_non_one_shot() {
    guard::PlayerGuard g;
    g.Open(3, 0.0, 0u);
    CHECK_VERDICT(g.Evaluate(3, 1.0, false), guard::Verdict::Accept);
    CHECK_VERDICT(g.Evaluate(3, 2.0, false), guard::Verdict::Accept);
    CHECK(g.rejects() == 0);
    // Switching to one-shot consumes the still-pending entry.
    CHECK_VERDICT(g.Evaluate(3, 3.0, true), guard::Verdict::Accept);
    CHECK_VERDICT(g.Evaluate(3, 4.0, false), guard::Verdict::Replay);
}

void test_allowlist() {
    guard::PlayerGuard g;
    g.Allow(7);
    CHECK(g.pending_id() == -1);
    CHECK_VERDICT(g.Evaluate(7, 1.0e9, true), guard::Verdict::Accept);
    // Allow-listed ids have no pending entry to consume.
    CHECK_VERDICT(g.Evaluate(7, 1.0e9, true), guard::Verdict::Accept);
    CHECK(g.rejects() == 0);
    CHECK(g.pending_id() == -1);

    CHECK_VERDICT(g.Evaluate(8, 1.0, true), guard::Verdict::NoPending);
    CHECK(g.rejects() == 1);

    // Allow on a pending id clears it.
    g.Open(11, 0.0, 0u);
    g.Allow(11);
    CHECK(g.pending_id() == -1);
    CHECK_VERDICT(g.Evaluate(11, 5.0, true), guard::Verdict::Accept);

    // Open re-arms a previously allow-listed id.
    g.Open(11, 10.0, 0u);
    CHECK(g.pending_id() == 11);
    CHECK_VERDICT(g.Evaluate(11, 11.0, true), guard::Verdict::Accept);
    CHECK_VERDICT(g.Evaluate(11, 12.0, true), guard::Verdict::Replay);
}

void test_players_isolated() {
    guard::GuardManager m;
    guard::PlayerGuard* a = m.Add(1);
    guard::PlayerGuard* b = m.Add(2);
    CHECK(a != nullptr);
    CHECK(b != nullptr);
    CHECK(a != b);
    CHECK(m.size() == std::size_t{2});
    CHECK(m.Add(1) == a); // Add is idempotent, never resets state
    CHECK(m.size() == std::size_t{2});

    a->Open(10, 0.0, 0u);
    b->Open(20, 0.0, 0u);
    CHECK_VERDICT(b->Evaluate(10, 1.0, true), guard::Verdict::Mismatch);
    CHECK(b->rejects() == 1);
    CHECK(a->rejects() == 0);
    CHECK_VERDICT(a->Evaluate(10, 1.0, true), guard::Verdict::Accept);

    // a's allow list must not leak: b still has pending 20, so 99 mismatches.
    a->Allow(99);
    CHECK_VERDICT(b->Evaluate(99, 1.0, true), guard::Verdict::Mismatch);
    CHECK(b->rejects() == 2);

    CHECK(m.Find(3) == nullptr);
}

void test_disconnect_reset() {
    guard::GuardManager m;
    guard::PlayerGuard* p = m.Add(7);
    p->Open(1, 0.0, 0u);
    CHECK_VERDICT(p->Evaluate(2, 0.0, true), guard::Verdict::Mismatch);
    p->Allow(5);
    CHECK(m.rejects_total() == 1);

    m.Remove(7);
    CHECK(m.Find(7) == nullptr);
    CHECK(m.size() == std::size_t{0});
    CHECK(m.rejects_total() == 0);

    guard::PlayerGuard* q = m.Add(7);
    CHECK(q != nullptr);
    CHECK(q->pending_id() == -1);
    CHECK(q->rejects() == 0);
    CHECK_VERDICT(q->Evaluate(1, 0.0, true), guard::Verdict::NoPending);
    CHECK_VERDICT(q->Evaluate(5, 0.0, true), guard::Verdict::NoPending);

    // Direct Reset clears pending, allow list, counters and age.
    guard::PlayerGuard g;
    g.SetMaxAge(1.0);
    g.Open(3, 0.0, 0u);
    g.Allow(6);
    CHECK_VERDICT(g.Evaluate(4, 0.0, true), guard::Verdict::Mismatch);
    g.Reset();
    CHECK(g.pending_id() == -1);
    CHECK(g.rejects() == 0);
    CHECK_VERDICT(g.Evaluate(3, 0.0, true), guard::Verdict::NoPending);
    CHECK_VERDICT(g.Evaluate(6, 0.0, true), guard::Verdict::NoPending);
    g.Open(8, 0.0, 0u);
    CHECK_VERDICT(g.Evaluate(8, 299.0, true), guard::Verdict::Accept);
}

void test_counters() {
    guard::GuardManager m;
    guard::PlayerGuard* a = m.Add(1);
    guard::PlayerGuard* b = m.Add(2);

    a->Open(1, 0.0, 0u);
    CHECK_VERDICT(a->Evaluate(2, 0.0, true), guard::Verdict::Mismatch);
    CHECK_VERDICT(a->Evaluate(3, 0.0, true), guard::Verdict::Mismatch);
    b->Open(4, 0.0, 0u);
    CHECK_VERDICT(b->Evaluate(4, 400.0, true), guard::Verdict::Expired);

    CHECK(a->rejects() == 2);
    CHECK(b->rejects() == 1);
    CHECK(m.rejects_total() == 3);
    CHECK(m.size() == std::size_t{2});

    m.Remove(2);
    CHECK(m.rejects_total() == 2);
    CHECK(m.size() == std::size_t{1});
}

void test_max_age_zero() {
    guard::PlayerGuard g;
    g.SetMaxAge(0.0);
    g.Open(1, 100.0, 0u);
    // Same instant is not "younger than" 0.
    CHECK_VERDICT(g.Evaluate(1, 100.0, true), guard::Verdict::Expired);
    CHECK(g.rejects() == 1);
    CHECK(g.pending_id() == 1);

    // Negative ages are clamped to 0.
    g.SetMaxAge(-5.0);
    g.Open(2, 50.0, 0u);
    CHECK_VERDICT(g.Evaluate(2, 50.0, true), guard::Verdict::Expired);
    CHECK(g.rejects() == 2);
}

void test_manager_max_age_and_pending() {
    guard::GuardManager m;
    guard::PlayerGuard* p = m.Add(1);
    p->Open(4, 0.0, 0u);
    CHECK(m.PendingId(1) == 4);
    CHECK(m.PendingId(2) == -1);

    // A manager-wide max age applies to existing and future players.
    m.SetMaxAge(10.0);
    CHECK_VERDICT(p->Evaluate(4, 10.0, true), guard::Verdict::Expired);

    guard::PlayerGuard* q = m.Add(2);
    q->Open(9, 0.0, 0u);
    CHECK_VERDICT(q->Evaluate(9, 10.0, true), guard::Verdict::Expired);
}

struct TestCase {
    const char* name;
    void (*fn)();
};

} // namespace

int main() {
    const TestCase tests[] = {
        {"accept_on_match", test_accept_on_match},
        {"mismatch_keeps_pending", test_mismatch_keeps_pending},
        {"open_replaces_pending", test_open_replaces_pending},
        {"expired", test_expired},
        {"replay", test_replay},
        {"non_one_shot", test_non_one_shot},
        {"allowlist", test_allowlist},
        {"players_isolated", test_players_isolated},
        {"disconnect_reset", test_disconnect_reset},
        {"counters", test_counters},
        {"max_age_zero", test_max_age_zero},
        {"manager_max_age", test_manager_max_age_and_pending},
    };

    for (const TestCase& t : tests) {
        const int before = g_failures;
        t.fn();
        std::printf("%-24s %s\n", t.name, g_failures == before ? "ok" : "FAIL");
    }

    std::printf("%d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
