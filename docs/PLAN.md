English | [Bahasa Indonesia](PLAN.id.md)

# Plan

State as of 2026-11-30. The core, component, Pawn include and policy keys are
built and tested here; behaviour on a running server is not.

## Deliverables

| ID | Deliverable | Path | State |
| --- | --- | --- | --- |
| D1 | Portable core, C++17, no SDK types | `src/core/guard.cpp`, `include/guard/core.hpp` | built and tested |
| D2 | Core unit tests, no third-party framework | `tests/main.cpp` | built and tested, 90 checks |
| D3 | open.mp component adapter | `platforms/openmp/guard.cpp` | built and load tested, 8 natives registered |
| D4 | Pawn include | `pawn/guard.inc` | built and tested with pawncc 3.10.11 |
| D5 | Build and load scripts | `scripts/test.sh`, `scripts/build-openmp.sh` | built and tested |
| D6 | `guard.ini` policy (log, kick, reject limit, allow unknown) | `examples/guard.ini`, `platforms/openmp/guard.cpp` | built and tested |
| D7 | Documentation | `README.md`, `docs/` | built and tested |

## Open items

1. No behaviour test on a running server yet. Needs an open.mp instance and a
   stock 0.3.7 client; acceptance is a forged response blocked while the normal
   flow is unaffected.
2. The body hash is stored with the pending record and never compared. It is
   reserved for diagnostics and will be removed if unused at 1.0.
3. `Guard_Accept` receives `response`, `listitem` and `inputtext` and ignores
   them, because the core validates those ranges. Authorisation inside a
   legitimately open dialog stays in the gamemode.
4. `GUARD_OPTIONAL` removes protection by design. Scripts compiled that way are
   not guarded, and the server rules should say so.
5. The i386 build is exercised in CI, not on the deployment host.

## Milestones

### M0: core and documentation

Done. `./scripts/test.sh` reports `90 checks, 0 failures`. The ASCII scan of
the documentation is clean.

### M1: complete the Pawn surface

Acceptance:

- Every native declared in the include is registered by the adapter, or removed
  from the include.
- A script calls each one without a native error.
- The include's `Guard_ShowDialog` either calls a registered native or the
  native is removed and the stock uses `Guard_RecordDialog`.
- `"$PAWNCC" -i pawn examples/example.pwn` compiles with no errors.
- `GUARD_OPTIONAL` build still compiles and runs with the component absent.
- `Guard_SetMaxAge` has one unit in the include, the adapter and the docs.

### M2: reject policy

Acceptance:

- The component reads `guard.ini` at load and logs the effective values.
- `on_reject=log` writes one line per reject with player id, dialog id,
  verdict and reject count.
- `reject_limit` kicks once when the count reaches the limit, not on every
  subsequent reject.
- `allow_unknown=1` accepts unrecorded dialogs; `0` rejects them.
- A missing or malformed file falls back to documented defaults and logs one
  warning.

### M3: release

Acceptance:

- README status table has no `not started` row.
- The four open gaps that remain are listed in Limits, not only here.
- Documentation matches the registered native set exactly.

## Test plan

Existing core cases (`tests/main.cpp`), all passing:

| Case | Expected |
| --- | --- |
| accept_on_match | accept, pending still readable |
| mismatch_keeps_pending | mismatch, pending usable afterwards |
| open_replaces_pending | new id pending, old id mismatches |
| expired | 29.5 s accepted, 30 s and later expired; default 300 s boundary |
| replay | second accept is replay, counter increments |
| non_one_shot | repeated accepts, then one-shot consumes |
| allowlist | allowed id accepted repeatedly, no counter; open re-arms |
| players_isolated | per-player pending and allow-list |
| disconnect_reset | remove clears state; Reset restores default age |
| counters | per-player and total counts |
| max_age_zero | same instant expired; negative clamped |

Missing tests:

| Area | Case | Expected |
| --- | --- | --- |
| Pawn | include compiles, normal and `GUARD_OPTIONAL` | no errors, no warnings |
| Pawn | each native the include declares is called once | no native error |
| Component | recorded dialog, correct id | `true` once |
| Component | forged id, no pending, replay, expired | `false`, counter grows |
| Component | disconnect then reconnect | no pending, counter 0 |
| Units | `Guard_SetMaxAge` value interpreted once | age is seconds or ms, not both |
| Policy | `on_reject=log` and `reject_limit` | one log line, one kick at limit |
| Hash | FNV-1a over caption + 0x1f + body | stable expected value |

## Risks

| Risk | Effect | Mitigation |
| --- | --- | --- |
| A native is declared but not registered | Script fails at load | CI compiles the include and the load test checks the library |
| Max-age units drift again | 1000x error in either direction | One unit everywhere: milliseconds in Pawn and ini, seconds in the core |
| `allow_unknown` left at 1 in production | Unrecorded dialogs stay unguarded | Documented as a rollout setting; set 0 when migration is complete |
| One pending slot | Opening a second dialog invalidates the first | Document; gamemode shows one dialog at a time |
| No policy parser | Operators expect kick on reject | README states policy is absent; M2 |
| Pawn untested | Script fails only on a live server | Add pawncc to the test environment |
| Docs drift from code | Native table lies | Re-run the status commands before each release |

## Definition of done

- Every native declared in the include is registered, or removed from the
  include; docs match.
- `./scripts/test.sh` and `./scripts/build-openmp.sh` pass from a clean tree.
- A Pawn compile test runs in the repository and passes.
- `guard.ini` is parsed, or the file is deleted and the defaults documented as
  the only configuration.
- README status rows carry commands that were run, with the output pasted
  here.
- No number in the docs is presented as measured unless a command produced it.
