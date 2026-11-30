# omp-dialog-guard

English | [Bahasa Indonesia](README.id.md)

Per-player dialog record and response gate for open.mp 1.6.x.

## Purpose

The component remembers which dialog each player was shown. `Guard_Accept`
rejects a response that has no record, names a different dialog id, arrives
after the configured max age, or repeats a one-shot dialog already answered.

One line at the top of `OnDialogResponse` gates every handler below it, so the
hundreds of dialog ids in a gamemode do not each need their own check.

What open.mp already does without this component: a response whose id is not the
active dialog is dropped, a second response for that dialog is dropped, and a
list item outside the body range or of the wrong style is dropped
(`Server/Components/Dialogs/dialog.cpp`). The guard adds the state the core does
not keep: a per-player record with its open time, max-age expiry, one-shot
consumption, an allow-list, and a reject counter that can log or kick.

## Status

Verified on 2026-11-30 in this repository.

| Part | State | Evidence |
| --- | --- | --- |
| Portable core | built and tested | `./scripts/test.sh` -> `90 checks, 0 failures` |
| open.mp component | built and load tested | `./scripts/build-openmp.sh` -> `name=DialogGuard version=0.1.0 uid=4919985021302865921` |
| Pawn include and example | built and tested | `pawncc 3.10.11` -> exit 0, 0 errors |
| `guard.ini` policy | built and tested | read at load; invalid values are logged and ignored |
| Behaviour on a running server | not started | needs a server and a stock 0.3.7 client |

Eight natives are registered: `Guard_RecordDialog`, `Guard_Accept`, `Guard_Allow`,
`Guard_SetMaxAge`, `Guard_GetRejects`, `Guard_ResetPlayer`, `Guard_GetPending`,
`Guard_GetVersion`. `Guard_ShowDialog` is a Pawn stock that records and then calls
`ShowPlayerDialog`, not a native.

## Install

```sh
./scripts/build-openmp.sh          # 64-bit; add --32 for the deployed build
cp build/DialogGuard.so /path/to/server/components/
cp pawn/guard.inc       /path/to/pawncc/includes/
cp examples/guard.ini   /path/to/server/
```

The server log contains `[DialogGuard] loaded, max_age=300000 ms, on_reject=log`.

## Usage

For an existing gamemode with many dialog call sites, follow
`docs/INTEGRATION.md`: it covers staged migration, the rollout switch and the
tests to run before enforcing.

```pawn
#include <guard>

Guard_ShowDialog(playerid, DIALOG_SHOP, DIALOG_STYLE_LIST,
                 "Shop", body, "Buy", "Close");

public OnDialogResponse(playerid, dialogid, response, listitem, inputtext[])
{
    if (!Guard_Accept(playerid, dialogid, response, listitem, inputtext))
    {
        return 0;   // forged, stale or repeated: no handler runs
    }

    switch (dialogid)
    {
        case DIALOG_SHOP: { /* ... */ }
    }
    return 1;
}
```

A dialog shown outside the wrapper can be declared safe for that session:

```pawn
Guard_Allow(playerid, DIALOG_FOOTER);
```

A script that must also run without the component:

```pawn
#define GUARD_OPTIONAL
#include <guard>
```

Every native becomes a no-op stock; `Guard_Accept` returns true and behaviour is
unchanged.

## Configuration

`guard.ini`, section `[guard]`:

| Key | Default | Meaning |
| --- | --- | --- |
| `max_age_ms` | 300000 | A response older than this is rejected |
| `allow_unknown` | 1 | Accept a response with no record (rollout safety) |
| `on_reject` | log | `log` writes one line per reject, `kick` also kicks at the limit |
| `reject_limit` | 5 | Rejects before a kick, when `on_reject=kick` |

Set `allow_unknown=0` once every dialog goes through `Guard_ShowDialog`. With 1,
a path that still calls `ShowPlayerDialog` directly keeps working and is simply
not guarded.

## Build and test

```sh
./scripts/test.sh              # core and 90 checks
./scripts/build-openmp.sh      # x86_64 component + dlopen load test
./scripts/build-openmp.sh --32 # i386 component, needs g++-multilib
```

## Documents

| Document | Contents |
| --- | --- |
| `docs/INTEGRATION.md` | staged migration, rollout, verification, troubleshooting |
| `docs/DESIGN.md` | what the core validates, state model, decision order |
| `docs/API.md` | natives, semantics, configuration |
| `docs/PLAN.md` | remaining work and risks |
| `docs/SDK-NOTES.md` | dispatch facts with file:line citations |
| `README.id.md` | Indonesian version of this document |

## Limits

- The guard cannot stop a client from choosing a different list item inside a
  dialog that is legitimately open. That is authorisation in the gamemode.
- Protection exists only where `Guard_Accept` is called. A script that skips the
  line is not guarded.
- The component does not intercept the RPC itself; open.mp rejects unknown ids
  before any component sees them, which is why the gate lives in Pawn.

## License

MIT. See `LICENSE`.
