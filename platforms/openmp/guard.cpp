// open.mp component adapter for omp-dialog-guard.
// Decisions live in guard::GuardManager (src/core/guard.cpp); this file only
// records what the script showed, validates the response, and applies policy.

#include <sdk.hpp>

#include <Server/Components/Pawn/pawn.hpp>
#include <Server/Components/Pawn/Impl/pawn_natives.hpp>
// pawn_impl.hpp declares namespace-scope statics; include it once.
#include <Server/Components/Pawn/Impl/pawn_impl.hpp>

#include <cctype>
#include <chrono>
#include <vector>
#include <cstdlib>
#include <fstream>
#include <string>

#include "guard/core.hpp"
#include "guard/settings.hpp"

namespace {

const char* VerdictName(guard::Verdict verdict) {
  switch (verdict) {
    case guard::Verdict::Accept:    return "accept";
    case guard::Verdict::NoPending: return "no_pending";
    case guard::Verdict::Mismatch:  return "mismatch";
    case guard::Verdict::Expired:   return "expired";
    case guard::Verdict::Replay:    return "replay";
  }
  return "unknown";
}

}  // namespace

class DialogGuard final : public IComponent,
                          public PawnEventHandler,
                          public PlayerConnectEventHandler {
 public:
  PROVIDE_UID(0x44474c4f47000001ULL);

  ~DialogGuard() override {
    if (pawn_) pawn_->getEventDispatcher().removeEventHandler(this);
    if (core_) core_->getPlayers().getPlayerConnectDispatcher().removeEventHandler(this);
  }

  StringView componentName() const override { return "DialogGuard"; }

  SemanticVersion componentVersion() const override { return SemanticVersion(0, 1, 0); }

  void onLoad(ICore* core) override {
    core_ = core;
    LoadSettings();
    guards_.SetMaxAge(settings_.max_age_ms / 1000.0);
    core_->getPlayers().getPlayerConnectDispatcher().addEventHandler(this);
    setAmxLookups(core_);
    core_->printLn("[DialogGuard] loaded, max_age=%.0f ms, on_reject=%s",
                   settings_.max_age_ms, settings_.kick_on_reject ? "kick" : "log");
  }

  void onInit(IComponentList* components) override {
    pawn_ = components->queryComponent<IPawnComponent>();
    if (!pawn_) {
      if (core_) core_->printLn("[DialogGuard] Pawn component missing, natives disabled");
      return;
    }
    setAmxFunctions(pawn_->getAmxFunctions());
    setAmxLookups(components);
    pawn_->getEventDispatcher().addEventHandler(this);
  }

  void onFree(IComponent* component) override {
    if (component != pawn_) return;
    pawn_->getEventDispatcher().removeEventHandler(this);
    pawn_ = nullptr;
    setAmxFunctions();
    setAmxLookups();
  }

  void free() override { delete this; }

  void reset() override {}

  void onPlayerConnect(IPlayer& player) override { guards_.Add(player.getID()); }

  void onPlayerDisconnect(IPlayer& player, PeerDisconnectReason) override {
    guards_.Remove(player.getID());
  }

  void onAmxLoad(IPawnScript& script) override { pawn_natives::AmxLoad(script.GetAMX()); }

  void onAmxUnload(IPawnScript&) override {}

  double Now() const {
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - started_).count();
  }

  bool RecordDialog(IPlayer& player, int dialog_id) {
    guards_.Add(player.getID())->Open(dialog_id, Now(), 0u);
    return true;
  }

  bool Accept(IPlayer& player, int dialog_id, int /*response*/, int /*list_item*/,
              std::string const& /*input*/) {
    guard::PlayerGuard* state = guards_.Find(player.getID());
    if (!state) state = guards_.Add(player.getID());

    const guard::Verdict verdict = state->Evaluate(dialog_id, Now(), true);
    if (verdict == guard::Verdict::Accept) return true;

    // A dialog the script never recorded: during rollout this is usually a
    // path that still calls ShowPlayerDialog directly, not an attack.
    if (verdict == guard::Verdict::NoPending && settings_.allow_unknown) return true;

    const int count = state->rejects();
    if (settings_.log_rejects && core_) {
      core_->printLn("[DialogGuard] reject player=%d dialog=%d reason=%s count=%d",
                     player.getID(), dialog_id, VerdictName(verdict), count);
    }
    if (settings_.kick_on_reject && settings_.reject_limit > 0 &&
        count >= settings_.reject_limit) {
      player.kick();
    }
    return false;
  }

  bool Allow(IPlayer& player, int dialog_id) {
    guards_.Add(player.getID())->Allow(dialog_id);
    return true;
  }

  bool SetMaxAge(float milliseconds) {
    if (!(milliseconds >= 0.0f)) return false;  // also rejects NaN
    settings_.max_age_ms = static_cast<double>(milliseconds);
    guards_.SetMaxAge(settings_.max_age_ms / 1000.0);
    return true;
  }

  int Rejects(IPlayer& player) {
    const guard::PlayerGuard* state = guards_.Find(player.getID());
    return state ? state->rejects() : 0;
  }

  bool ResetPlayer(IPlayer& player) {
    guards_.Remove(player.getID());
    return true;
  }

  int Pending(IPlayer& player) { return guards_.PendingId(player.getID()); }

 private:
  void LoadSettings() {
    std::vector<std::string> errors;
    settings_ = guard::LoadSettings("guard.ini", &errors);
    for (const auto& error : errors) {
      if (core_) core_->printLn("[DialogGuard] guard.ini %s", error.c_str());
    }
  }

  ICore* core_ = nullptr;
  IPawnComponent* pawn_ = nullptr;
  guard::GuardManager guards_;
  guard::Settings settings_;
  const std::chrono::steady_clock::time_point started_ = std::chrono::steady_clock::now();
};

static DialogGuard* g_dialog_guard = nullptr;

COMPONENT_ENTRY_POINT() {
  g_dialog_guard = new DialogGuard();
  return g_dialog_guard;
}

// Natives. IPlayer& is resolved from playerid by pawn-natives.

SCRIPT_API(Guard_RecordDialog, bool(IPlayer& player, int dialogId)) {
  return g_dialog_guard != nullptr && g_dialog_guard->RecordDialog(player, dialogId);
}

SCRIPT_API(Guard_Accept, bool(IPlayer& player, int dialogId, int response, int listItem,
                              std::string const& input)) {
  return g_dialog_guard != nullptr &&
         g_dialog_guard->Accept(player, dialogId, response, listItem, input);
}

SCRIPT_API(Guard_Allow, bool(IPlayer& player, int dialogId)) {
  return g_dialog_guard != nullptr && g_dialog_guard->Allow(player, dialogId);
}

SCRIPT_API(Guard_SetMaxAge, bool(float milliseconds)) {
  return g_dialog_guard != nullptr && g_dialog_guard->SetMaxAge(milliseconds);
}

SCRIPT_API(Guard_GetRejects, int(IPlayer& player)) {
  return g_dialog_guard ? g_dialog_guard->Rejects(player) : 0;
}

SCRIPT_API(Guard_ResetPlayer, bool(IPlayer& player)) {
  return g_dialog_guard != nullptr && g_dialog_guard->ResetPlayer(player);
}

SCRIPT_API(Guard_GetPending, int(IPlayer& player)) {
  return g_dialog_guard ? g_dialog_guard->Pending(player) : -1;
}

SCRIPT_API(Guard_GetVersion, int()) { return 100; }
