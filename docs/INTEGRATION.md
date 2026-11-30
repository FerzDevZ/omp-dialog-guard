# Integration guide

English | [Bahasa Indonesia](INTEGRATION.id.md)

For a developer adding the guard to an existing gamemode that already has many
dialog call sites.

## 1. Requirements

- open.mp 1.6.x, 32-bit on the deployed host.
- The gamemode compiled with `pawncc` 3.10.11 or newer.
- A stock 0.3.7 client for testing. Nothing is installed on the client.

## 2. Build and install

```sh
./scripts/build-openmp.sh --32
cp build/DialogGuard.so /path/to/server/components/
cp pawn/guard.inc       /path/to/pawno/include/     # wherever -i points
cp examples/guard.ini   /path/to/server/            # next to omp-server
```

Start the server and confirm the log line:

```
[DialogGuard] loaded, max_age=300000 ms, on_reject=log
```

If the line is missing, the component did not load. Check that the file is in
`components/`, that the architecture matches (`file DialogGuard.so`), and that
the server prints any load error above it.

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

With the default `allow_unknown=1`, every dialog that is not recorded is accepted,
so this stage cannot break a flow. It only starts counting.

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

**Stage C, record the shows.** Replace `ShowPlayerDialog` with `Guard_ShowDialog`
one system at a time. The signature is the same, so it is a rename:

```pawn
- ShowPlayerDialog(playerid, DIALOG_SHOP, DIALOG_STYLE_LIST, "Shop", body, "Buy", "Close");
+ Guard_ShowDialog(playerid, DIALOG_SHOP, DIALOG_STYLE_LIST, "Shop", body, "Buy", "Close");
```

Keep a list of the systems already migrated. Anything not on that list keeps
working through `allow_unknown`.

**Dialogs shown by a library** that you do not want to edit: declare them once

```pawn
Guard_Allow(playerid, DIALOG_LIBRARY_LICENSE);
```

An allow-listed id is accepted without a record, including repeats.

**Stage D, enforce.** When the migration list is complete and the reject counter
has been flat for a few days:

```ini
[guard]
allow_unknown = 0
on_reject = kick
reject_limit = 5
```

Keep at least one day of `on_reject=log` before switching to `kick`, so a
legitimate path that was missed shows up in the log first.

## 4. Verifying it works

| Test | How | Expected |
| --- | --- | --- |
| Normal flow | Open every migrated dialog and answer it | No reject in the log |
| Unrecorded dialog | With `allow_unknown=0`, answer a dialog never passed through `Guard_ShowDialog` | Rejected, `no_pending` in the log |
| Forged id | Send a response for a dialog id that was never shown | Rejected by the core before the component; nothing reaches the script |
| Double answer | Answer the same one-shot dialog twice | Second is rejected, core drops it before dispatch |
| Expiry | Set `max_age_ms=2000`, open a dialog, wait 5 s, answer | Rejected, `expired` in the log |
| Counter | `/guardstat` after a forced reject | Counter increases by one |
| No component | Compile with `GUARD_OPTIONAL`, remove the .so | Script loads, every response is accepted |

A forged response is hard to produce by hand. The practical test is a modified
client or a packet tool; without one, the expiry and `allow_unknown=0` tests
exercise the same code path.

## 5. Troubleshooting

| Symptom | Cause | Fix |
| --- | --- | --- |
| Every response is rejected | `allow_unknown=0` while shows are not migrated | Set 1, finish the migration, then 0 |
| `mismatch` on a dialog the player just opened | Two dialogs opened before the first was answered | Show one dialog at a time, or call `Guard_Allow` on the second id |
| `expired` on a slow menu | `max_age_ms` too low for the flow | Raise it; 300000 is five minutes |
| Script fails at load with native errors | Component missing or wrong architecture | Install the matching `DialogGuard.so` |
| No log lines at all | `on_reject` parsed as something else | Use exactly `log` or `kick`; the loader logs unknown values |
| Rejects appear for a library dialog | Library calls `ShowPlayerDialog` directly | `Guard_Allow` that id |

## 6. Rollback

Remove the `Guard_Accept` line, or compile with `GUARD_OPTIONAL`. Both leave the
dialog flows exactly as they were before. Removing the component alone without
either change makes the script fail at native resolution, by design: a missing
guard must not silently pass everything.

## 7. What it does not do

- It does not validate the contents of a response. A player who legitimately
  reached a dialog can still choose any list item in it, or type any text.
  Authorisation stays in the handler.
- It does not stop a forged response from reaching the core. The core already
  drops ids that are not active; the guard adds state the core does not keep.
- It does not persist anything. State is per session and lost on disconnect.
- It does not protect scripts compiled with `GUARD_OPTIONAL`.
