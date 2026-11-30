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
#include <cstdlib>
#include <fstream>
#include <string>

#include "guard/core.hpp"

namespace {

struct Settings {
  double max_age_ms = 300000.0;
  bool allow_unknown = true;
  int reject_limit = 5;
  bool kick_on_reject = false;
  bool log_rejects = true;
};

std::string Trim(std::string text) {
  std::size_t begin = 0;
  std::size_t end = text.size();
  while (begin < end && std::isspace(static_cast<unsigned char>(text[begin]))) ++begin;
  while (end > begin && std::isspace(static_cast<unsigned char>(text[end - 1]))) --end;
  return text.substr(begin, end - begin);
}

bool ParseBool(const std::string& value, bool* out) {
  if (value == "1" || value == "true" || value == "yes" || value == "on") { *out = true; return true; }
  if (value == "0" || value == "false" || value == "no" || value == "off") { *out = false; return true; }
  return false;
}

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
    std::ifstream file("guard.ini");
    if (!file) {
      if (core_) core_->printLn("[DialogGuard] guard.ini not found, using defaults");
      return;
    }

    std::string line;
    std::string section;
    int line_no = 0;
    while (std::getline(file, line)) {
      ++line_no;
      line = Trim(line);
      if (line.empty() || line[0] == '#' || line[0] == ';') continue;
      if (line.front() == '[') {
        const std::size_t close = line.find(']');
        section = close == std::string::npos ? line.substr(1) : line.substr(1, close - 1);
        continue;
      }

      const std::size_t eq = line.find('=');
      if (eq == std::string::npos || section != "guard") continue;
      const std::string key = Trim(line.substr(0, eq));
      const std::string value = Trim(line.substr(eq + 1));

      if (key == "max_age_ms") {
        char* end = nullptr;
        const double parsed = std::strtod(value.c_str(), &end);
        if (end == value.c_str() || *end != '\0' || parsed < 0.0) {
          if (core_) core_->printLn("[DialogGuard] guard.ini:%d max_age_ms is invalid", line_no);
          continue;
        }
        settings_.max_age_ms = parsed;
      } else if (key == "allow_unknown") {
        if (!ParseBool(value, &settings_.allow_unknown))
          if (core_) core_->printLn("[DialogGuard] guard.ini:%d allow_unknown is invalid", line_no);
      } else if (key == "reject_limit") {
        char* end = nullptr;
        const long parsed = std::strtol(value.c_str(), &end, 10);
        if (end == value.c_str() || *end != '\0' || parsed < 0) {
          if (core_) core_->printLn("[DialogGuard] guard.ini:%d reject_limit is invalid", line_no);
          continue;
        }
        settings_.reject_limit = static_cast<int>(parsed);
      } else if (key == "on_reject") {
        if (value == "kick") settings_.kick_on_reject = true;
        else if (value == "log") settings_.kick_on_reject = false;
        else if (core_) core_->printLn("[DialogGuard] guard.ini:%d on_reject must be log|kick", line_no);
      } else {
        if (core_) core_->printLn("[DialogGuard] guard.ini:%d unknown key %s", line_no, key.c_str());
      }
    }
  }

  ICore* core_ = nullptr;
  IPawnComponent* pawn_ = nullptr;
  guard::GuardManager guards_;
  Settings settings_;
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
