# Integration guide

English | [Bahasa Indonesia](INTEGRATION.id.md)

For a developer adding the guard to an existing gamemode that already has many
dialog call sites.

## 1. Requirements

- open.mp 1.6.x, 32-bit on the deployed host.
- The gamemode compiled with `pawncc` 3.10.11 or newer.
- A stock 0.3.7 client for testing. Nothing is installed on the client.

The supported artifact is the legacy plugin, loaded through
`pawn.legacy_plugins`. The C++ component path is not supported on the official
release binary: loading it crashes the server because the release build does
not expose the component ABI the adapter was compiled against. See
[ABI.md](ABI.md) for the details. Do not install the `.so` under `components/`.

## 2. Build and install

```sh
./scripts/build-openmp.sh --32
cp build/DialogGuard.so /path/to/server/plugins/
cp pawn/guard.inc       /path/to/pawno/include/     # wherever -i points
cp examples/guard.ini   /path/to/server/            # next to omp-server
```

Register the plugin in `config.json`, beside `omp-server`:

```json
{
  "pawn": {
    "legacy_plugins": ["DialogGuard.so"]
  }
}
```

The name must match the file in `plugins/` exactly. Start the server and
confirm the log line:

```
[DialogGuard] plugin loaded
```

If the line is missing, the plugin did not load. Check that the entry in
`legacy_plugins` matches the file name, that the architecture matches
(`file DialogGuard.so`), and that the server printed a load error above it.
The `components/` directory is not used on the release binary.

## 3. Migrating the call sites

The guard only protects dialogs that it recorded. Do this in stages.

**Stage A, include only.** Add the include and compile. Nothing changes yet:

```pawn
#include <guard>
```

**Stage B, guard the callback.** Add one line at the top of `OnDialogResponse`,
before any switch or handler:

```pawn
public OnDialogResponse(playerid, dialogid, response, listitem, inputtext[])
{
    if (!Guard_Accept(playerid, dialogid, response, listitem, inputtext))
    {
        return 0;
    }
    // existing handlers below, unchanged
}
```

With `allow_unknown=1`, every dialog that is not recorded is accepted, so this
stage cannot break a flow. It only starts counting.

**With YSI hooks**, call it from the callback that runs first and return the
result upward, or add a global hook with the highest priority so it runs before
the others:

```pawn
hook OnDialogResponse(playerid, dialogid, response, listitem, inputtext[])
{
    if (!Guard_Accept(playerid, dialogid, response, listitem, inputtext))
    {
        return Y_HOOKS_BLOCK;
    }
    return Y_HOOKS_CONTINUE_RETURN_0;
}
```

Check the YSI version in use for the exact constant names; the requirement is
only that a rejected response stops every downstream hook.

**Stage C, record the shows.** The gamemode already routes every dialog through
`ShowPlayerDialogTracked` (`#define ShowPlayerDialog ShowPlayerDialogTracked`),
so the wrapper is the natural single place to add `Guard_RecordDialog`. One
line covers every existing call site and every dialog added later:

```pawn
stock ShowPlayerDialogTracked(playerid, dialogid, DIALOG_STYLE:style,
                              const title[], const body[],
                              const button1[], const button2[])
{
    Guard_RecordDialog(playerid, dialogid);   // added
    // existing body unchanged: #undef, native call, re-define
}
```

Keep the existing wrapper body as it is, including whatever `#undef` it uses to
reach the real `ShowPlayerDialog`; otherwise the macro expands inside the
wrapper and recurses. Do not bulk-rename call sites. `Guard_ShowDialog` remains
available for a call site that does not go through the wrapper.

A dialog that bypasses the macro, such as one shown by a separately compiled
library or after an explicit `#undef`, is still unrecorded. It keeps working
through `allow_unknown` until it is migrated.

**Dialogs shown by a library** that you do not want to edit: declare them once

```pawn
Guard_Allow(playerid, DIALOG_LIBRARY_LICENSE);
```

An allow-listed id is accepted without a record, including repeats.

**Stage D, enforce.** Only after every dialog goes through the wrapper, the
24-hour rollout in section 4 has finished, and the reject counter stayed at
zero:

```ini
[guard]
allow_unknown = 0
on_reject = kick
reject_limit = 5
```

Do not switch to `kick` while any reject remains in the log; read the warning
in section 4 first.

## 4. Rollout

Run this configuration for the first 24 hours after the migration:

```ini
[guard]
allow_unknown = 1
max_age_ms = 600000
on_reject = log
reject_limit = 5
```

`allow_unknown=1` accepts dialogs that were never recorded,
`max_age_ms=600000` allows ten minutes for slow flows, and `on_reject=log`
only writes a line without kicking. Monitor the reject counter through
`/guardstat` and the server log for the whole period.

Enable enforcement only when the reject counter stayed at zero for those
24 hours.

**Warning:** rejecting a legitimate response previously hung a SAMP Unity 0.3.7
client. Do not enable enforcement while even one reject is in the log, even if
it looks like a forged response. Investigate it first.

## 5. Verifying it works

| Test | How | Expected |
| --- | --- | --- |
| Normal flow | Open every migrated dialog and answer it | No reject in the log |
| Unrecorded dialog | With `allow_unknown=0`, answer a dialog that bypassed `ShowPlayerDialogTracked` | Rejected, `no_pending` in the log |
| Forged id | Send a response for a dialog id that was never shown | Rejected by the core before the plugin; nothing reaches the script |
| Double answer | Answer the same one-shot dialog twice | Second is rejected, core drops it before dispatch |
| Expiry | Set `max_age_ms=2000`, open a dialog, wait 5 s, answer | Rejected, `expired` in the log |
| Counter | `/guardstat` after a forced reject | Counter increases by one |
| No plugin | Compile with `GUARD_OPTIONAL`, remove the plugin from `legacy_plugins` | Script loads, every response is accepted |

A forged response is hard to produce by hand. The practical test is a modified
client or a packet tool; without one, the expiry and `allow_unknown=0` tests
exercise the same code path.

## 6. Troubleshooting

| Symptom | Cause | Fix |
| --- | --- | --- |
| `[DialogGuard] plugin loaded` is missing | Plugin not listed, wrong name, or wrong architecture | Add the exact file name to `legacy_plugins`, install the matching `.so` |
| Every response is rejected | `allow_unknown=0` while shows are not migrated | Set 1, finish the migration, then 0 |
| `mismatch` on a dialog the player just opened | Two dialogs opened before the first was answered | Show one dialog at a time, or call `Guard_Allow` on the second id |
| `expired` on a slow menu | `max_age_ms` too low for the flow | Raise it; 600000 is ten minutes |
| Script fails at load with native errors | Plugin not registered, or the `.so` was put in `components/` | Register it in `legacy_plugins`; remove it from `components/` |
| No log lines at all | `on_reject` parsed as something else | Use exactly `log` or `kick`; the loader logs unknown values |
| Rejects appear for a library dialog | Library calls `ShowPlayerDialog` directly | `Guard_Allow` that id |

## 7. Rollback

Remove the `Guard_Accept` line, or compile with `GUARD_OPTIONAL`. Both leave the
dialog flows exactly as they were before. Also remove the plugin from
`legacy_plugins` and restart. Removing the plugin alone without either code
change makes the script fail at native resolution, by design: a missing guard
must not silently pass everything.

## 8. What it does not do

- It does not validate the contents of a response. A player who legitimately
  reached a dialog can still choose any list item in it, or type any text.
  Authorisation stays in the handler.
- It does not stop a forged response from reaching the core. The core already
  drops ids that are not active; the guard adds state the core does not keep.
- It does not persist anything. State is per session and lost on disconnect.
- It does not protect scripts compiled with `GUARD_OPTIONAL`.
