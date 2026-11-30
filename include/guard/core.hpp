#ifndef GUARD_CORE_HPP
#define GUARD_CORE_HPP

#include <cstddef>
#include <map>
#include <memory>
#include <set>

namespace guard {

enum class Verdict { Accept, NoPending, Mismatch, Expired, Replay };

struct Pending {
    int dialog_id = 0;
    double shown_at_s = 0.0;
    unsigned body_hash = 0;
    bool consumed = false;
};

class PlayerGuard {
public:
    static constexpr double kDefaultMaxAgeS = 300.0;

    void Open(int dialog_id, double now_s, unsigned body_hash);
    void Allow(int dialog_id);
    void SetMaxAge(double seconds);
    Verdict Evaluate(int dialog_id, double now_s, bool one_shot);
    int rejects() const;
    int pending_id() const;
    void Reset();

private:
    Pending pending_{};
    bool has_pending_ = false;
    double max_age_s_ = kDefaultMaxAgeS;
    std::set<int> allow_;
    int rejects_ = 0;
};

class GuardManager {
public:
    PlayerGuard* Add(int player_id);
    void Remove(int player_id);
    PlayerGuard* Find(int player_id);
    int rejects_total() const;
    std::size_t size() const;

    // Applies to every current and future guard.
    void SetMaxAge(double seconds);
    // Pending dialog id, or -1 when none / unknown player.
    int PendingId(int player_id);

private:
    // std::map keeps element addresses stable across inserts; Add hands out
    // raw pointers that callers may cache until Remove.
    std::map<int, std::unique_ptr<PlayerGuard>> players_;
    double default_max_age_s_ = PlayerGuard::kDefaultMaxAgeS;
};

} // namespace guard

#endif // GUARD_CORE_HPP
