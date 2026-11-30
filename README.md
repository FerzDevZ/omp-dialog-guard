# omp-dialog-guard

English | [Bahasa Indonesia](README.id.md)

Per-player dialog record and response gate for open.mp 1.6.x. Ships as a legacy
SA-MP plugin, which is what loads on the official release binary.

## Purpose

The guard remembers which dialog each player was shown. `Guard_Accept` rejects a
response that has no record, names a different dialog id, arrives after the
configured max age, or repeats a one-shot dialog already answered.

One line at the top of `OnDialogResponse` gates every handler below it, so the
hundreds of dialog ids in a gamemode do not each need their own check.

What open.mp already does without this plugin: a response whose id is not the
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
| `guard.ini` parser | built and tested | `./scripts/test.sh` -> `36 checks, 0 failures` |
| Pawn include and example | built and tested | `pawncc 3.10.11` -> exit 0, 0 errors |
| Legacy plugin (supported) | built; i386 build and server load test in CI | `scripts/build-plugin.sh`, `scripts/smoke-server.sh` |
| C++ component | builds, crashes on the official 1.6.7.3218 i386 binary | `docs/ABI.md` |
| Behaviour with real players | not started | needs a server and a stock 0.3.7 client |

Eight natives are registered by both backends: `Guard_RecordDialog`,
`Guard_Accept`, `Guard_Allow`, `Guard_SetMaxAge`, `Guard_GetRejects`,
`Guard_ResetPlayer`, `Guard_GetPending`, `Guard_GetVersion`.
`Guard_ShowDialog` is a Pawn stock that records and then calls
`ShowPlayerDialog`, not a native.

Why the plugin and not the component: a component built with a newer toolchain
segfaults inside the release binary, in `Core::loadComponent`, before any native
runs. The same happens to a ten-line minimal component, so it is an ABI mismatch
rather than application logic. `docs/ABI.md` records the evidence, what the
in-process load test fails to cover, and the conditions under which the component
can be used again.

## Install

```sh
./scripts/build-plugin.sh                 # i386 legacy plugin, needs g++-multilib
cp build/DialogGuard.so /path/to/server/plugins/
cp pawn/guard.inc       /path/to/pawncc/includes/
cp examples/guard.ini   /path/to/server/
```

Register the file with open.mp so it is loaded as a legacy plugin, in
`config.json`:

```json
{ "pawn": { "legacy_plugins": ["DialogGuard.so"] } }
```

The server log contains:

```
[DialogGuard] plugin loaded, max_age=300000 ms, on_reject=log
```

The component build (`scripts/build-openmp.sh`) still exists for a toolchain
matched environment. On the official release binary it is not supported; see
`docs/ABI.md`.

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

A script that must also run without the plugin:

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
./scripts/test.sh              # core 90 checks + parser 36 checks
./scripts/build-plugin.sh      # i386 legacy plugin, needs g++-multilib
./scripts/smoke-server.sh --plugin   # loads it in a real omp-server
./scripts/build-openmp.sh      # component, matched toolchain only
```

## Documents

| Document | Contents |
| --- | --- |
| `docs/ABI.md` | the component crash, evidence, and the supported path |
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
- The guard does not intercept the RPC itself; open.mp rejects unknown ids before
  any plugin sees them, which is why the gate lives in Pawn.
- Rejecting a legitimate response previously hung a SAMP Unity 0.3.7 client. Run
  with `on_reject=log` and `allow_unknown=1` until the counter stays at zero.

## License

MIT. See `LICENSE`.
