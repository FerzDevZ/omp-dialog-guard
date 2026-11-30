// Legacy SA-MP plugin backend for omp-dialog-guard.
//
// This is the supported deployment on open.mp 1.6.7.3218: the C++ component
// built with a newer toolchain crashes inside the release binary (see
// docs/ABI.md), while the plugin ABI loads. Natives are identical to the
// component; all state lives in guard::GuardManager.

#include <amx/amx.h>
#include <plugincommon.h>

#include <chrono>
#include <cstdio>
#include <string>
#include <unordered_map>
#include <vector>

#include "guard/core.hpp"
#include "guard/settings.hpp"

// Provided by amxplugin.cpp; filled from the host at Load time so the
// amx_* wrappers can reach the server's function table.
extern void* pAMXFunctions;

namespace {

guard::Settings g_settings;
guard::GuardManager g_manager;
std::unordered_map<int, AMX*> g_amx_by_player;
std::unordered_map<AMX*, int> g_kick_index;
std::chrono::steady_clock::time_point g_started;

double Now() {
  return std::chrono::duration<double>(std::chrono::steady_clock::now() - g_started).count();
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

// Calls the Pawn native Kick(playerid) through the AMX that invoked us. The
// index is resolved once per script.
void KickPlayer(AMX* amx, int player_id) {
  int index = -1;
  const auto cached = g_kick_index.find(amx);
  if (cached != g_kick_index.end()) {
    index = cached->second;
  } else {
    if (amx_FindNative(amx, "Kick", &index) != AMX_ERR_NONE) index = -1;
    g_kick_index[amx] = index;
  }

  if (index < 0) {
    std::fprintf(stderr, "[DialogGuard] kick requested but Kick is not available\n");
    return;
  }

  cell params[2] = {1, static_cast<cell>(player_id)};
  cell result = 0;
  amx_Callback(amx, index, &result, params);
}

}  // namespace

static cell AMX_NATIVE_CALL n_RecordDialog(AMX* amx, cell* params) {
  const int player_id = static_cast<int>(params[1]);
  const int dialog_id = static_cast<int>(params[2]);
  g_amx_by_player[player_id] = amx;
  g_manager.Add(player_id)->Open(dialog_id, Now(), 0u);
  return 1;
}

static cell AMX_NATIVE_CALL n_Accept(AMX* amx, cell* params) {
  const int player_id = static_cast<int>(params[1]);
  const int dialog_id = static_cast<int>(params[2]);

  g_amx_by_player[player_id] = amx;
  guard::PlayerGuard* state = g_manager.Find(player_id);
  if (!state) state = g_manager.Add(player_id);

  const guard::Verdict verdict = state->Evaluate(dialog_id, Now(), true);
  if (verdict == guard::Verdict::Accept) return 1;
  if (verdict == guard::Verdict::NoPending && g_settings.allow_unknown) return 1;

  const int count = state->rejects();
  if (g_settings.log_rejects) {
    std::fprintf(stderr, "[DialogGuard] reject player=%d dialog=%d reason=%s count=%d\n",
                 player_id, dialog_id, VerdictName(verdict), count);
  }
  if (g_settings.kick_on_reject && g_settings.reject_limit > 0 &&
      count >= g_settings.reject_limit) {
    KickPlayer(amx, player_id);
  }
  return 0;
}

static cell AMX_NATIVE_CALL n_Allow(AMX* amx, cell* params) {
  const int player_id = static_cast<int>(params[1]);
  const int dialog_id = static_cast<int>(params[2]);
  g_amx_by_player[player_id] = amx;
  g_manager.Add(player_id)->Allow(dialog_id);
  return 1;
}

static cell AMX_NATIVE_CALL n_SetMaxAge(AMX*, cell* params) {
  const float milliseconds = amx_ctof(params[1]);
  if (!(milliseconds >= 0.0f)) return 0;
  g_settings.max_age_ms = static_cast<double>(milliseconds);
  g_manager.SetMaxAge(g_settings.max_age_ms / 1000.0);
  return 1;
}

static cell AMX_NATIVE_CALL n_GetRejects(AMX* amx, cell* params) {
  const int player_id = static_cast<int>(params[1]);
  g_amx_by_player[player_id] = amx;
  const guard::PlayerGuard* state = g_manager.Find(player_id);
  return state ? static_cast<cell>(state->rejects()) : 0;
}

static cell AMX_NATIVE_CALL n_ResetPlayer(AMX*, cell* params) {
  const int player_id = static_cast<int>(params[1]);
  g_manager.Remove(player_id);
  g_amx_by_player.erase(player_id);
  return 1;
}

static cell AMX_NATIVE_CALL n_GetPending(AMX* amx, cell* params) {
  const int player_id = static_cast<int>(params[1]);
  g_amx_by_player[player_id] = amx;
  return static_cast<cell>(g_manager.PendingId(player_id));
}

static cell AMX_NATIVE_CALL n_GetVersion(AMX*, cell*) { return 100; }

static AMX_NATIVE_INFO g_natives[] = {
    {"Guard_RecordDialog", n_RecordDialog}, {"Guard_Accept", n_Accept},
    {"Guard_Allow", n_Allow},               {"Guard_SetMaxAge", n_SetMaxAge},
    {"Guard_GetRejects", n_GetRejects},     {"Guard_ResetPlayer", n_ResetPlayer},
    {"Guard_GetPending", n_GetPending},     {"Guard_GetVersion", n_GetVersion},
    {nullptr, nullptr},
};

PLUGIN_EXPORT unsigned int PLUGIN_CALL Supports() {
  return SUPPORTS_VERSION | SUPPORTS_AMX_NATIVES;
}

PLUGIN_EXPORT bool PLUGIN_CALL Load(void** ppPluginData) {
  pAMXFunctions = ppPluginData[PLUGIN_DATA_AMX_EXPORTS];
  g_started = std::chrono::steady_clock::now();
  std::vector<std::string> errors;
  g_settings = guard::LoadSettings("guard.ini", &errors);
  g_manager.SetMaxAge(g_settings.max_age_ms / 1000.0);
  for (const auto& error : errors) {
    std::fprintf(stderr, "[DialogGuard] guard.ini %s\n", error.c_str());
  }
  std::fprintf(stderr, "[DialogGuard] plugin loaded, max_age=%.0f ms, on_reject=%s\n",
               g_settings.max_age_ms, g_settings.kick_on_reject ? "kick" : "log");
  return true;
}

PLUGIN_EXPORT void PLUGIN_CALL Unload() {
  g_amx_by_player.clear();
  g_kick_index.clear();
}

PLUGIN_EXPORT int PLUGIN_CALL AmxLoad(AMX* amx) {
  return amx_Register(amx, g_natives, -1);
}

PLUGIN_EXPORT int PLUGIN_CALL AmxUnload(AMX* amx) {
  g_kick_index.erase(amx);
  return AMX_ERR_NONE;
}
