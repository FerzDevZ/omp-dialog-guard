# SDK notes: how open.mp dispatches `OnPlayerDialogResponse`

Verified facts only. Every claim carries a `file:line` citation into the sources listed
below. Anything not backed by a citation is either omitted or listed under
[Unknowns](#unknowns).

## Sources (pinned)

| Root | Repository | Commit |
|---|---|---|
| `omp/` | openmultiplayer/open.mp (server) | `2b4a69dd606dc2f93e98b0f1ffe8801cc01633f5` (2026-11-16) |
| `sdk/` | openmultiplayer/open.mp-sdk | `08cc69a` |
| `net/` | openmultiplayer/open.mp-network | `f223fbd` |

Sparse checkouts: `omp/Server/Components/Dialogs` was supplied; `omp/Shared`,
`omp/Server/Source`, `omp/Server/Components/LegacyNetwork`, `omp/Server/Components/Pawn`,
`omp/Server/Components/NPCs` were added from the same commit for this note. `net/` was
cloned shallow because `omp/Shared/Network` is an uninitialised submodule
(`omp/.gitmodules`). `sdk/` is the standalone SDK checkout.

---

## 1. Wire definition of the response

- RPC struct `NetCode::RPC::OnPlayerDialogResponse` is `NetworkPacketBase<62, NetworkPacketType::RPC, OrderingChannel_SyncRPC>` - `omp/Shared/NetCode/dialog.hpp:44`.
- Fields: `int ID`, `uint8_t Response`, `int ListItem`, `HybridString<256> Text` - `omp/Shared/NetCode/dialog.hpp:46-49`.
- Reader order: `readINT16(ID)`, `readUINT8(Response)`, `readINT16(ListItem)`, `readDynStr8(Text)` - `omp/Shared/NetCode/dialog.hpp:51-57`. Only the final `readDynStr8` result is returned; the integer reads' results are not checked, so a packet that runs out of bits inside the trailing string is rejected (`false`) but a short-read integer field is not separately rejected.
- RPC id 62 is registered on the RakNet server and routed to the templated hook - `omp/Server/Components/LegacyNetwork/legacy_network_impl.cpp:18`, `omp/Server/Components/LegacyNetwork/legacy_network_impl.cpp:90` (`RPCHOOK(62)`), hook body `omp/Server/Components/LegacyNetwork/legacy_network_impl.cpp:536-582`.

**The SDK does not ship this struct.** `sdk/include` contains no `netcode.hpp`, `packet.hpp` or
`bitstream.hpp`, and `NetworkBitStream` is only forward-declared (`sdk/include/network.hpp:129`).
The class itself is `net/bitstream.hpp:35`, and `NetworkPacketBase` is `net/packet.hpp:17`. A
SDK-only component therefore has to vendor / re-implement the RPC-62 layout and a bit-stream
reader; there is no SDK header that provides them.

## 2. Dispatch chain (packet -> Pawn)

1. RakNet invokes `RPCHook<62>` - `omp/Server/Components/LegacyNetwork/legacy_network_impl.cpp:536-582`, registered at `omp/Server/Components/LegacyNetwork/legacy_network_impl.cpp:18`/`omp/Server/Components/LegacyNetwork/legacy_network_impl.cpp:90`.
2. Generic in-handlers first: `inEventDispatcher.stopAtFalse(...)`; a `false` returns from the hook - `omp/Server/Components/LegacyNetwork/legacy_network_impl.cpp:556-564`.
3. Per-RPC handlers: `rpcInEventDispatcher.stopAtFalse(ID, ...)` - `omp/Server/Components/LegacyNetwork/legacy_network_impl.cpp:566-572`. The bit-stream read pointer is reset before each handler (`omp/Server/Components/LegacyNetwork/legacy_network_impl.cpp:570`). If any handler returns `false`, the hook returns and no further handler runs - `omp/Server/Components/LegacyNetwork/legacy_network_impl.cpp:573-575`.
4. The Dialogs component's handler (`DialogResponseHandler::onReceive`) is the only per-RPC-62 handler in the tree - `omp/Server/Components/Dialogs/dialog.cpp:135-203`; registered during `onLoad` at `omp/Server/Components/Dialogs/dialog.cpp:230` via `OnPlayerDialogResponse::addEventHandler(*core, &dialogResponseHandler)`.
5. That static helper forwards to `ICore::addPerRPCInEventHandler<PacketID>(handler, priority)` - `net/packet.hpp:22-29`, `sdk/include/core.hpp:262-274`. The default priority argument is `EventPriority_Default` - `net/packet.hpp:22`.
6. Inside `onReceive`: parse (drops on failure, `omp/Server/Components/Dialogs/dialog.cpp:146-149`), validate (section 5), then `data->activeId = INVALID_DIALOG_ID` - `omp/Server/Components/Dialogs/dialog.cpp:191`, then dispatch `PlayerDialogEventHandler::onDialogResponse` to all registered listeners - `omp/Server/Components/Dialogs/dialog.cpp:193-199` via `DefaultEventDispatcher::dispatch` (`sdk/include/Impl/events_impl.hpp:127-135`, all handlers, void return, no short-circuit).
7. Pawn's `OnDialogResponse` is one such listener - `omp/Server/Components/Pawn/Scripting/Dialog/Events.hpp:13-19`; the C API bridge is another (`omp/Server/Components/CAPI/Impl/Dialogs/Events.hpp:16-18`). There is no second path to either: the only code in the checkout that touches RPC 62 is the RPC struct (`omp/Shared/NetCode/dialog.hpp:44`), the Dialogs handler, and the generic network dispatch (`section 2` step 3).

Consequence: blocking the packet at step 3 also blocks the Pawn callback, because the callback
is downstream of Dialogs' handler, not parallel to it.

## 3. Per-RPC handler list semantics

`IIndexedEventDispatcher<SingleNetworkInEventHandler>` is an array of independent handler lists,
one per packet/RPC index - `sdk/include/events.hpp:34-41`, `sdk/include/Impl/network_impl.hpp:15`, `sdk/include/Impl/events_impl.hpp:189-220` (storage is `DynamicArray<Storage> handlers`, `sdk/include/Impl/events_impl.hpp:267`; one `Storage` per index).

- **Several distinct handlers for the same RPC coexist.** Each index holds a `DefaultEventHandlerStorage` list - `sdk/include/Impl/events_impl.hpp:24-105`, `sdk/include/Impl/events_impl.hpp:213-220`. `insert` rejects only the *same pointer* twice (`sdk/include/Impl/events_impl.hpp:43-51`), not a second instance of the same interface.
- **Order is by priority, ascending `event_order_t`.** `insert` places the new handler before the first existing entry whose priority is strictly greater - `sdk/include/Impl/events_impl.hpp:52-58`; `event_order_t` is `int8_t` and `EventPriority_Highest = INT8_MIN`, `FairlyHigh = Highest/2` (`-64`), `Default = 0`, `FairlyLow = 127/2` (`63`), `Lowest = INT8_MAX` - `sdk/include/events.hpp:11-20`.
- **Equal priorities keep registration order** (no insert point is found, so the entry is appended) - `sdk/include/Impl/events_impl.hpp:45-58`.
- **`false` from one handler stops the rest of that RPC's handlers.** `DefaultIndexedEventDispatcher::stopAtFalse` is `std::all_of` over the list - `sdk/include/Impl/events_impl.hpp:260-264`; the network layer propagates that as an early `return` - `omp/Server/Components/LegacyNetwork/legacy_network_impl.cpp:573-575`. Other RPC ids are unaffected.
- **Registration failures are silent.** `ICore::addPerRPCInEventHandler` discards the `bool` returned by `addEventHandler` - `sdk/include/core.hpp:266-272` (call at `sdk/include/core.hpp:271`). Out-of-range index also just returns `false` - `sdk/include/Impl/events_impl.hpp:213-219`.
- **Registration covers every network in the core's set** (`for (INetwork* network : networks)`) - `sdk/include/core.hpp:266-272`. The set is filled from components whose `componentType()` is `ComponentType::Network` - `omp/Server/Source/core_impl.hpp:1169-1172`, `sdk/include/network.hpp:352-356`. Two `INetwork` implementations exist here: `RakNetLegacyNetwork` (`omp/Server/Components/LegacyNetwork/legacy_network_impl.hpp:38`) and `NPCNetwork` (`omp/Server/Components/NPCs/Network/npcs_network.hpp:17`), the latter inside a component that is an `INetworkComponent` (`sdk/include/Server/Components/NPCs/npcs.hpp:434`) and returns that network from `getNetwork()` (`omp/Server/Components/NPCs/npcs_impl.cpp:78-81`). Only `LegacyNetwork` dispatches `rpcInEventDispatcher` at all (`npcs_network.hpp` contains no `rpcInEventDispatcher`/`stopAtFalse`).
- Index space is 256 RPC slots (`Network(256, 256)` - `omp/Server/Components/LegacyNetwork/legacy_network_impl.cpp:21`), so index 62 is valid and its list starts empty.

## 4. Can a second component intercept the RPC before Dialogs?

**Yes, mechanically.** A second `SingleNetworkInEventHandler` can be added to the same index-62
list (`section 3`), and a `false` from it prevents Dialogs' handler - and therefore the Pawn event -
from running (`omp/Server/Components/LegacyNetwork/legacy_network_impl.cpp:566-575`). No cooperation from Dialogs is needed.

**Priority, not load order, is the reliable way to run first.** Dialogs registers with the
default priority 0 (`omp/Server/Components/Dialogs/dialog.cpp:230` -> `net/packet.hpp:22`). Registering with a numerically
smaller priority (e.g. `EventPriority_FairlyHigh` = -64 or `EventPriority_Highest` = -128,
`sdk/include/events.hpp:15-19`) sorts the guard ahead of Dialogs regardless of when either
registered (`sdk/include/Impl/events_impl.hpp:52-58`).

**A `$` filename prefix does not help with handler order.** The prefix only splits components
into "high priority" and "normal" *library-load* batches, and high-priority libraries are opened
first with `LIBRARY_OPEN_GLOBAL` - `omp/Server/Source/core_impl.hpp:1229-1230`, `omp/Server/Source/core_impl.hpp:1252-1282`, `omp/Server/Source/core_impl.hpp:1311-1319`,
`omp/Server/Source/core_impl.hpp:1178`. `onLoad` - where both Dialogs and any guard call `addPerRPCInEventHandler` - runs later,
in one loop over `ComponentList`'s components, after all loading is finished:
`omp/Server/Source/core_impl.hpp:1756` (load), `omp/Server/Source/core_impl.hpp:1863` (`components.load(this)`), `omp/Server/Source/core_impl.hpp:246-253` (per-component
`onLoad`). That container is a `FlatHashMap<UID, IComponent*>` - `omp/Server/Source/core_impl.hpp:307`,
`sdk/include/types.hpp:86-89` (`robin_hood::unordered_flat_map`) - and iteration walks the map's
internal slots (`sdk/lib/robin-hood-hashing/src/include/robin_hood.h:1494`, `sdk/lib/robin-hood-hashing/src/include/robin_hood.h:1819`), not the
order components were added. So `$` controls which `.so` is `dlopen`ed first but does not
determine which component's `onLoad` registers a handler first.

**Consequence of returning `false` ahead of Dialogs.** Dialogs' `activeId = INVALID_DIALOG_ID`
(`omp/Server/Components/Dialogs/dialog.cpp:191`) is never reached, so the server keeps the dialog marked active while the
client has already closed it. A guard that rejects a response must hide the dialog itself
(`IPlayerDialogData::hide`, `sdk/include/Server/Components/Dialogs/dialogs.hpp:28`, sending RPC 61
and clearing `activeId` - `omp/Server/Components/Dialogs/dialog.cpp:42-49`) if it wants the server state to match.

## 5. What the core already validates

On `show` (`PlayerDialogData::show`, `omp/Server/Components/Dialogs/dialog.cpp:51-100`):

| Check | Result | Cite |
|---|---|---|
| `id <= INVALID_DIALOG_ID (-1)` or `id >= MAX_DIALOG (32768)` | silently ignored | `omp/Server/Components/Dialogs/dialog.cpp:55-58`, `sdk/include/values.hpp:46-47` |
| `DialogStyle_LIST` first line longer than 130 chars | silently ignored | `omp/Server/Components/Dialogs/dialog.cpp:61-78` |
| dialog style range | **not validated**; stored as given | `omp/Server/Components/Dialogs/dialog.cpp:80`, no check between `omp/Server/Components/Dialogs/dialog.cpp:58` and `omp/Server/Components/Dialogs/dialog.cpp:80` |

On response (`DialogResponseHandler::onReceive`, `omp/Server/Components/Dialogs/dialog.cpp:143-202`), in order:

| Check | Result | Cite |
|---|---|---|
| RPC body fails to parse (`read` false) | dropped | `omp/Server/Components/Dialogs/dialog.cpp:146-149` |
| no `PlayerDialogData` extension, no active dialog, or id != active id | dropped | `omp/Server/Components/Dialogs/dialog.cpp:152-156` |
| `Response < 0 || Response > 1` | dropped | `omp/Server/Components/Dialogs/dialog.cpp:158-161` |
| style is `MSGBOX`/`INPUT`/`PASSWORD` and `ListItem != -1` | dropped | `omp/Server/Components/Dialogs/dialog.cpp:163-166` |
| style is `LIST`/`TABLIST`/`TABLIST_HEADERS` **and** `body_.length() > 0`: `ListItem < 0` or `> lines`, where `lines` counts `'\n'` in the first `length()-1` bytes, minus 1 for `TABLIST_HEADERS` when `lines > 0` | dropped | `omp/Server/Components/Dialogs/dialog.cpp:168-189` |
| all checks pass | `activeId = INVALID_DIALOG_ID`, then dispatch | `omp/Server/Components/Dialogs/dialog.cpp:191-199` |

Notes on those checks:

- `Response` is `uint8_t` on the wire (`omp/Shared/NetCode/dialog.hpp:47`), so the `Response < 0` half of `omp/Server/Components/Dialogs/dialog.cpp:158` can never be true.
- Because `activeId` is cleared before dispatch (`omp/Server/Components/Dialogs/dialog.cpp:191`), any second packet with the same dialog id is dropped by the `omp/Server/Components/Dialogs/dialog.cpp:153` comparison until the next `show`.
- **Gap:** the list-item bounds check is gated on `body_.length() > 0` (`omp/Server/Components/Dialogs/dialog.cpp:168`). A list-style dialog with an empty body accepts any `ListItem` (`omp/Server/Components/Dialogs/dialog.cpp:168-189` never run).
- **Gap:** `Text` is not validated at all - no emptiness check for non-input styles, no length/content check anywhere in `omp/Server/Components/Dialogs/dialog.cpp:143-201`.
- **Gap:** `style_` is never range-checked (`omp/Server/Components/Dialogs/dialog.cpp:80`), and the Pawn native casts an unchecked `int` to `DialogStyle` (`omp/Server/Components/Pawn/Scripting/Dialog/Natives.cpp:42`). An out-of-enum style matches neither branch at `omp/Server/Components/Dialogs/dialog.cpp:163` nor `omp/Server/Components/Dialogs/dialog.cpp:168`, so no `ListItem` validation applies to it.
- **Gap:** `Response` is not checked against which buttons the dialog actually has.

## 6. SDK surface for dialogs

- Styles, exact enumerator names and values - `sdk/include/Server/Components/Dialogs/dialogs.hpp:6-14`:
  `DialogStyle_MSGBOX = 0`, `DialogStyle_INPUT = 1`, `DialogStyle_LIST = 2`,
  `DialogStyle_PASSWORD = 3`, `DialogStyle_TABLIST = 4`, `DialogStyle_TABLIST_HEADERS = 5`.
- Responses - `sdk/include/Server/Components/Dialogs/dialogs.hpp:16-20`: `DialogResponse_Right = 0`, `DialogResponse_Left = 1`.
- Show call (the SDK-side `ShowPlayerDialog`): `virtual void show(IPlayer& player, int id, DialogStyle style, StringView title, StringView body, StringView button1, StringView button2) = 0;` - `sdk/include/Server/Components/Dialogs/dialogs.hpp:31`. There is no free function named `ShowPlayerDialog` in `sdk/include`; the Pawn native of that name is `omp/Server/Components/Pawn/Scripting/Dialog/Natives.cpp:15`, and it masks the id to 16 bits and calls `show` (`omp/Server/Components/Pawn/Scripting/Dialog/Natives.cpp:42`), with `INVALID_DIALOG_ID` routed to `hide` (`omp/Server/Components/Pawn/Scripting/Dialog/Natives.cpp:26-38`).
- `PlayerDialogEventHandler::onDialogResponse(IPlayer&, int dialogId, DialogResponse, int listItem, StringView inputText)` returns `void` - `sdk/include/Server/Components/Dialogs/dialogs.hpp:40-43` - so listeners cannot cancel anything; only the network-level handler can.
- Component access point: `IDialogsComponent::getEventDispatcher()` - `sdk/include/Server/Components/Dialogs/dialogs.hpp:45-52`; this is the *post-validation* event, not the packet.

## 7. Unknowns

Not provable from the checked-out sources; treat as open.

1. **Slot order of `ComponentList` for a given build.** Whether a specific guard component's
   `onLoad` runs before or after Dialogs' depends on `robin_hood`'s slot layout for the concrete
   UID set (`omp/Server/Source/core_impl.hpp:246-253`, `omp/Server/Source/core_impl.hpp:307`). Not deterministic by contract and not verified by
   running a server. Fix by using priority (section 4), not by `$`.
2. **Client-side state after a dropped response.** Whether the client considers the dialog closed
   when the server silently drops RPC 62 is not in these sources (server-only).
3. **`Text` handling for length > 256.** `readDynamicStr` only checks the length against the
   remaining bits (`net/bitstream.hpp:364-375`); `HybridString<256>::reserve` / `Read` behaviour
   for an over-length payload was not audited, so truncation vs. rejection vs. overrun is
   unproven.
4. **RakNet redelivery of a dropped RPC.** Whether a reliable-channel RPC that was consumed but
   answered `false` can be retransmitted by the client (and thus reach the guard twice) was not
   examined.
5. **Other network implementations.** Only `LegacyNetwork` and `NPCNetwork` exist in this
   checkout; whether a third-party `ComponentType::Network` component dispatches
   `rpcInEventDispatcher` differently is outside this audit.
6. **ABI of a vendored bit-stream reader.** Whether a component compiled against a vendored
   `net/bitstream.hpp` interoperates with the running server's `NetworkBitStream` (the SDK
   forward-declares it only, `sdk/include/network.hpp:129`) was not tested.
7. **`hide()` racing an in-flight response.** Whether calling `hide()` from inside a per-RPC
   handler (before Dialogs' handler would run) can interleave with the client's own close packet
   was not examined.

## 8. What this means for the guard component

Purely a restatement of the facts above, no design decisions:

- The guard can be an ordinary `SingleNetworkInEventHandler` on RPC index 62, registered from
  `onLoad` with a priority numerically below `EventPriority_Default` (`section 3`, `section 4`).
- Returning `false` there is the only way to stop the Pawn `OnDialogResponse` (`section 2`, `section 4`).
- Everything in section 5 still applies to responses the guard lets through; the guard cannot assume
  the core will reject a `ListItem` for an empty-body list dialog or an out-of-enum style.
- The guard receives the raw `NetworkBitStream` with the read pointer at the start of the RPC
  payload (`omp/Server/Components/LegacyNetwork/legacy_network_impl.cpp:570`) and must parse it itself (`section 1`).
