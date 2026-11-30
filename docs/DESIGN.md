English | [Bahasa Indonesia](DESIGN.id.md)

# Design

The guard is a small state machine in front of the gamemode's dialog handlers.
This document covers what open.mp already enforces, why the guard is Pawn-side,
which state it keeps, and what is still missing. Status and evidence are in
`README.md`; the symbol list is in `docs/API.md`.

## What open.mp already enforces

`Server/Components/Dialogs/dialog.cpp` validates every response in
`DialogsComponent::DialogResponseHandler::onReceive` before dispatching
`PlayerDialogEventHandler::onDialogResponse`.

| Client input | Check in dialog.cpp | Result |
| --- | --- | --- |
| Dialog id differs from the active id | `getActiveID()` comparison | dropped, no callback |
| Second response for the same dialog | active id cleared before dispatch | dropped, no callback |
| Response value outside 0..1 | range check | dropped, no callback |
| List item outside the body range | line count for list styles | dropped, no callback |
| List item set on a non-list style | style check | dropped, no callback |

None of these reach Pawn. Duplicating them in the guard would add code without
adding a decision, so the guard starts from the state the core does not keep:
whether a dialog was shown, when, and whether it was already answered.

## Why the guard is Pawn-side

`PlayerDialogEventHandler::onDialogResponse` returns `void`. The component
dispatcher calls every registered handler and ignores any result, so a
component cannot cancel the Pawn callback or stop a handler that already runs.
A kick from a component handler does not undo handlers that already saw the
response, and dispatch order is not guaranteed.

The only chokepoint that can block handlers is above them, in the gamemode:

```pawn
public OnDialogResponse(playerid, dialogid, response, listitem, inputtext[])
{
    if (!Guard_Accept(playerid, dialogid, response, listitem, inputtext)) return 0;
    // handlers below never see a rejected response
}
```

`Guard_Accept` is a native that returns a bool. No event cancellation is
needed. The cost is a manual line in the gamemode; the benefit is that the
early return is enforceable and visible in the script.

The core also clears the active dialog id before dispatching the callback.
By the time `OnDialogResponse` runs, `IPlayerDialogData` reports no active
dialog. The guard therefore cannot ask the server what was shown at response
time; it has to have recorded it earlier. That is the reason for the pending
record and its timestamp.

## State model

`include/guard/core.hpp`, no SDK types:

```cpp
struct Pending {
    int dialog_id = 0;
    double shown_at_s = 0.0;
    unsigned body_hash = 0;
    bool consumed = false;
};

class PlayerGuard {
    Pending pending_{};
    bool has_pending_ = false;
    double max_age_s_ = 300.0;   // kDefaultMaxAgeS
    std::set<int> allow_;
    int rejects_ = 0;
};

class GuardManager {
    std::map<int, std::unique_ptr<PlayerGuard>> players_;
};
```

One pending dialog per player, not one per dialog id. A second `Open` replaces
the first; the old id can no longer be accepted and produces a mismatch.
`GuardManager::Add` is idempotent and returns the same pointer until `Remove`,
which is safe because `std::map` keeps element addresses stable.

`now_s` is a parameter on every call that needs time. The adapter passes
`steady_clock` seconds since component start; tests pass synthetic values. The
core has no clock, no threads and no timers.

Memory is one `PlayerGuard` per connected player plus one `Policy` entry in the
adapter. Expiry is evaluated lazily on accept; nothing scans records.

## Decision order in Evaluate

`PlayerGuard::Evaluate(dialog_id, now_s, one_shot)` returns a `Verdict`. The
order is fixed and covered by `tests/main.cpp`.

1. Dialog id in the player's allow-set: `Accept`. Repeated calls stay accepted;
   nothing is consumed.
2. No pending dialog: `NoPending`.
3. Pending id differs: `Mismatch`. The pending dialog stays usable.
4. Pending already consumed: `Replay`.
5. `now_s - shown_at_s >= max_age_s_`: `Expired`. The boundary is inclusive;
   age equal to max age is already stale. A negative age from a clock step is
   treated as fresh.
6. Otherwise `Accept`; set `consumed = true` only when `one_shot` is true.

`NoPending`, `Mismatch`, `Replay` and `Expired` each increment the player's
reject count. `Accept` does not. There is no window and no decay.

## Recording

The adapter's registered `Guard_ShowDialog` native takes `(player, dialog_id,
caption, body, one_shot)`. It computes an FNV-1a 32-bit hash over
`caption + 0x1f + body`, calls `PlayerGuard::Open`, and stores the one-shot flag
in a per-player `Policy`. It does not show a dialog; the name is historical.

The include's `Guard_ShowDialog` is a Pawn stock with `(playerid, dialogid,
style, title, body, button1, button2)`. It calls `Guard_RecordDialog
(playerid, dialogid)` and then `ShowPlayerDialog`. `Guard_RecordDialog` is
registered by the adapter, so the stock records and then shows. `examples/example.pwn`
uses that stock.

The intended split is: the stock shows, the component records. The adapter
cannot see the style or buttons because its native signature has no such
parameters, so the record holds only the id, time and body hash.

The hash is stored but never compared. `Evaluate` does not read `body_hash`,
and the response carries no body to compare against. It is reserved for
diagnostics; it does not make a reused dialog id safe.

## One-shot

`one_shot = true` is the default policy and the only mode reachable from the
include's stock. The first accepted response consumes the record; the next one
for the same id returns `Replay`. `one_shot = false` accepts repeatedly until
the max age or a new `Open`. The flag is passed to the adapter native, not to
the include stock.

## Allow-list

`Guard_Allow(playerid, dialogid)` adds an id to that player's allow-set.
Allow-listed ids bypass pending state, expiry and one-shot checks and never
increment the counter. Allowing an id that is currently pending clears the
pending slot. `Open` on an allowed id removes it from the allow-set, so an
explicit open re-arms the id.

The list is per player. It is not persisted and is cleared by `Guard_ResetPlayer`
or disconnect.

## Counters and policy

Each player has one reject counter since connect. `Guard_GetRejects` returns it;
disconnect and `Guard_ResetPlayer` clear it. `GuardManager::rejects_total` sums
across players for tests.

Rejects are logged, one line each, and `guard.ini` decides whether reaching
`reject_limit` also kicks. `allow_unknown` controls whether a response with no
record is accepted, which keeps a partially migrated gamemode working during
rollout.

## Rejected alternatives

- Enforce inside `onDialogResponse` and kick there. Cannot cancel the Pawn
  event; handlers run first. Also makes the guard dependent on dispatch order.
- Embed a nonce in the dialog and require it in the response. The response
  protocol has no field for it. Would require client changes.
- Record automatically by hooking the outgoing show RPC. Couples the component
  to RakNet field layout and to registration order, and misses dialogs shown
  through other paths.
- Keep a record per dialog id. A player has one active dialog at a time, so a
  single slot is enough and makes replacement behaviour explicit.

## Resource bounds

One pending record, one allow-set and one counter per connected player; one
policy entry per player in the adapter. No per-response allocation beyond the
Pawn argument copies. No timer thread. State is removed on disconnect and on
component unload.

## Limits

The authoritative list is in `README.md`. The design-relevant ones:

- Bypass is possible by calling handlers before `Guard_Accept`.
- A second dialog opened before a response invalidates the first id.
- The body hash is not checked, so two shows with one id are indistinguishable.
- Expiry depends on a steady clock; a backwards step counts as fresh.
- The policy keys exist only in the example file, not in the running component.
