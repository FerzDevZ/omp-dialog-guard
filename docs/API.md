English | [Bahasa Indonesia](API.id.md)

# API

Symbols exposed by `pawn/guard.inc` and `include/guard/core.hpp`.

```pawn
#include <guard>
```

`guard.inc` includes `<a_samp>` unless `_INC_open_mp` is defined. Define
`GUARD_OPTIONAL` before the include to replace every native with a no-op stock.

## Pawn surface

All eight natives are registered by the component.

| Symbol | Kind | Behaviour |
| --- | --- | --- |
| `Guard_RecordDialog(playerid, dialogid)` | native | Remembers `dialogid` as the pending dialog, replacing any previous one. |
| `Guard_ShowDialog(playerid, dialogid, style, title, body, button1, button2)` | stock | Calls `Guard_RecordDialog`, then `ShowPlayerDialog`. Returns the show result. |
| `Guard_Accept(playerid, dialogid, response, listitem, inputtext[])` | native | `true` when the pending dialog matches, is younger than max age and is not consumed. Uses `playerid` and `dialogid`; the other arguments are validated by the core before this point. |
| `Guard_Allow(playerid, dialogid)` | native | Adds the id to that player's allow-list and clears it from the pending slot if present. |
| `Guard_SetMaxAge(ms)` | native | Sets the max age for all players, current and future. Milliseconds. Negative or NaN returns `false`. |
| `Guard_GetRejects(playerid)` | native | Rejects since connect. |
| `Guard_ResetPlayer(playerid)` | native | Drops pending, allow-list, counter and max age for that player. |
| `Guard_GetPending(playerid)` | native | Pending dialog id, or `-1`. |
| `Guard_GetVersion()` | native | `major*10000 + minor*100 + patch`; `100` for 0.1.0. |

`GUARD_VERSION` is `10000` (patch excluded by this macro; the native is
authoritative).

## Semantics

```
pending: { dialog_id, shown_at_s, consumed } or none
allow:   set of dialog ids for this player
rejects: integer since connect
max_age: milliseconds from guard.ini, global
```

`Guard_Accept` decision order:

1. Id in the allow-set: accept, and repeats stay accepted.
2. No pending dialog: reject, unless `allow_unknown=1`.
3. Pending id differs: reject; the pending dialog stays usable.
4. Pending consumed: reject.
5. `now - shown_at >= max_age`: reject; equal age is stale.
6. Accept and consume.

A reject increments the counter and produces one log line. With
`on_reject=kick`, reaching `reject_limit` kicks the player.

Opening a second dialog before the first is answered replaces the record, so a
response for the old id is a mismatch. Opening an allow-listed id re-arms it as
pending.

## C++ core

`guard::PlayerGuard`:

| Method | Contract |
| --- | --- |
| `Open(id, now_s, body_hash)` | Replace pending, clear consumed, remove from allow-set. |
| `Allow(id)` | Insert into allow-set; clear pending if it was that id. |
| `SetMaxAge(seconds)` | Clamp negative to 0. |
| `Evaluate(id, now_s, one_shot)` | Return `Verdict`; increment rejects on every non-accept; consume when one-shot. |
| `rejects()`, `pending_id()` | Counter; pending id or `-1`. |
| `Reset()` | Clear pending, allow-set, counter; restore 300 s. |

`guard::GuardManager`: `Add(id)` idempotent with stable pointer, `Remove(id)`,
`Find(id)`, `rejects_total()`, `size()`, `SetMaxAge(seconds)` for current and
future guards, `PendingId(id)`.

`guard::Verdict`: `Accept`, `NoPending`, `Mismatch`, `Expired`, `Replay`.

The core has no locking; all calls are expected on the server thread.

## Configuration

`guard.ini`, section `[guard]`, read once at load.

| Key | Default | Effect |
| --- | --- | --- |
| `max_age_ms` | `300000` | Responses older than this are rejected |
| `allow_unknown` | `1` | A response with no record is accepted (rollout safety) |
| `on_reject` | `log` | `log` writes a line per reject; `kick` also kicks at the limit |
| `reject_limit` | `5` | Rejects before a kick when `on_reject=kick` |

Unknown keys and invalid values are logged and ignored; the component keeps the
default for that key.

## Examples

```pawn
Guard_ShowDialog(playerid, DIALOG_SHOP, DIALOG_STYLE_LIST,
    "Shop", body, "Buy", "Close");

public OnDialogResponse(playerid, dialogid, response, listitem, inputtext[])
{
    if (!Guard_Accept(playerid, dialogid, response, listitem, inputtext))
    {
        return 0;
    }

    if (dialogid == DIALOG_SHOP)
    {
        // buy logic
        return 1;
    }
    return 0;
}
```

```pawn
Guard_Allow(playerid, DIALOG_FOOTER);   // shown outside the wrapper
Guard_SetMaxAge(120000.0);              // 120 s for everyone
```

No-op mode:

```pawn
#define GUARD_OPTIONAL
#include <guard>
```

`Guard_Accept` returns `true`, `Guard_GetRejects` returns `0`, `Guard_GetPending`
returns `0`, `Guard_GetVersion` returns `0`.

## Errors

| Condition | Result |
| --- | --- |
| Unknown `playerid` | Pawn error from pawn-natives |
| `Guard_SetMaxAge` negative or NaN | `false`, nothing changed |
| `Guard_Accept`, no pending, `allow_unknown=0` | `false`, counter +1 |
| `Guard_Accept`, different pending id | `false`, counter +1, pending kept |
| `Guard_Accept`, already consumed | `false`, counter +1 |
| `Guard_Accept` at or after max age | `false`, counter +1 |
