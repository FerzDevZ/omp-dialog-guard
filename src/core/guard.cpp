#include "guard/core.hpp"

namespace guard {

void PlayerGuard::Open(int dialog_id, double now_s, unsigned body_hash) {
    // An explicit Open re-arms the id even if it was previously allow-listed.
    allow_.erase(dialog_id);
    pending_.dialog_id = dialog_id;
    pending_.shown_at_s = now_s;
    pending_.body_hash = body_hash;
    pending_.consumed = false;
    has_pending_ = true;
}

void PlayerGuard::Allow(int dialog_id) {
    allow_.insert(dialog_id);
    // An allow-listed dialog carries no pending state, so drop the slot
    // instead of leaving an entry that can never be consumed.
    if (has_pending_ && pending_.dialog_id == dialog_id) {
        pending_ = Pending{};
        has_pending_ = false;
    }
}

void PlayerGuard::SetMaxAge(double seconds) {
    // Negative values would reject every response including a fresh one;
    // clamp to zero so the strict "younger than" rule still applies.
    max_age_s_ = seconds < 0.0 ? 0.0 : seconds;
}

Verdict PlayerGuard::Evaluate(int dialog_id, double now_s, bool one_shot) {
    // Allow-listed ids bypass pending state entirely; repeated responses
    // remain valid because there is nothing to consume.
    if (allow_.find(dialog_id) != allow_.end()) {
        return Verdict::Accept;
    }

    if (!has_pending_) {
        ++rejects_;
        return Verdict::NoPending;
    }
    if (pending_.dialog_id != dialog_id) {
        ++rejects_;
        return Verdict::Mismatch;
    }
    if (pending_.consumed) {
        ++rejects_;
        return Verdict::Replay;
    }

    // Strict "younger than": age == max age is already stale. A clock that
    // stepped backwards gives a negative age and counts as fresh.
    if (now_s - pending_.shown_at_s >= max_age_s_) {
        ++rejects_;
        return Verdict::Expired;
    }

    // Non-one-shot dialogs accept repeatedly until age or re-open.
    if (one_shot) {
        pending_.consumed = true;
    }
    return Verdict::Accept;
}

int PlayerGuard::rejects() const { return rejects_; }

int PlayerGuard::pending_id() const {
    return has_pending_ ? pending_.dialog_id : -1;
}

void PlayerGuard::Reset() {
    pending_ = Pending{};
    has_pending_ = false;
    allow_.clear();
    max_age_s_ = kDefaultMaxAgeS;
    rejects_ = 0;
}

PlayerGuard* GuardManager::Add(int player_id) {
    auto it = players_.find(player_id);
    if (it != players_.end()) {
        return it->second.get();
    }
    auto entry = std::make_unique<PlayerGuard>();
    PlayerGuard* raw = entry.get();
    raw->SetMaxAge(default_max_age_s_);
    players_.emplace(player_id, std::move(entry));
    return raw;
}

void GuardManager::Remove(int player_id) { players_.erase(player_id); }

PlayerGuard* GuardManager::Find(int player_id) {
    auto it = players_.find(player_id);
    return it == players_.end() ? nullptr : it->second.get();
}

int GuardManager::rejects_total() const {
    int total = 0;
    for (const auto& entry : players_) {
        total += entry.second->rejects();
    }
    return total;
}

std::size_t GuardManager::size() const { return players_.size(); }

void GuardManager::SetMaxAge(double seconds) {
    default_max_age_s_ = seconds < 0.0 ? 0.0 : seconds;
    for (auto& entry : players_) {
        entry.second->SetMaxAge(default_max_age_s_);
    }
}

int GuardManager::PendingId(int player_id) {
    const auto it = players_.find(player_id);
    return it == players_.end() ? -1 : it->second->pending_id();
}

} // namespace guard
