# Alien outposts and Trade Stations (CSF16)

Current extension: [Friendship Cards (CSF17)](friendship-cards.md). Card selection,
abilities, 16-step Flight bounds and card snapshot fields supersede the earlier
milestone descriptions below.

In CSF23, select your Trade Ship and a reachable discovered outpost center.
**Move & Dock** confirms the displayed route and the lowest available legal slot.
The host checks the specified slot again. A stale request requires a fresh preview.
A full outpost or insufficient Freight Pods excludes that endpoint. Passing through
the center or stopping early for discovery does not establish a station. If you
earn a Friendship Card, the selection appears in a centered popup.

The rules follow the included 2019 almanac: Docking Points (page 8), Flight Rules,
Freight Pods, Friendship Cards and Friendship Markers (pages 10-11), Outposts
(page 13), and Trade Station / Transport Ships (pages 18-19).

## Geometry and capacity

The docking point is the existing central `VertexCoord` in the movement graph.
The five station docks are separate visual slots keyed by `TradeStationDock`
(`outpostCenter`, `dockIndex` 0-4). They add no topology vertices or edges. The
renderer uses one shared radial placement function and its usual camera
transforms; occupied slots use their owners' synchronized RGB colors.

The next station requires `outpostStationCount(center) + 1` Freight Pods,
including every owner's stations at that outpost. Five stations close the
outpost. Configured, free starting and purchased pods already accumulate in
`MatchPlayerState::equipment`. Founding checks that total and consumes no pods
or resource cards. A Trade Ship carries its station piece already, so converting
the seventh used piece is legal; it does not require an eighth piece in reserve.

Seven station pieces are shared between active Trade Ships and permanent
stations. Available pieces are derived from that sum. Active ships alone consume
the three transports. Founding frees one transport while keeping its station
piece in use. Later builds use the monotonic ship ID allocator.

## One authoritative transaction

`ShipMoveRequest` has an optional typed station-dock choice. The existing
`MatchTurnController` transaction validates pilot, phase, ship, movement,
public outpost geometry, free dock, pods and stock. It records the accepted
arrival, removes the active Trade Ship and adds its station on scratch state.
The existing commit publishes everything with exactly one revision increment.
No intermediate parked ship or pending-docking state exists.

`TradeStationRules` owns capacity and placement validation. `FlightRules` owns
route and endpoint checks. Passing through a docking point still works; ending
there requires the explicit legal founding choice. Colony Ships cannot dock.

Discovery continues to interrupt at the first newly reached hidden sector and
preserves remaining speed. An interrupted request never founds a station, even
if its originally requested endpoint included a dock choice. Continue movement
and explicitly confirm docking after the outpost is public.

## Permanent history, markers and cards

`BoardState::tradeStations()` is the only station store. A station retains its
retired `Ship`, civilization, founding turn/revision, pod capacity at founding,
and unclaimed Friendship Card entitlement. The ship retains construction owner,
type, launch position, turn/revision and accepted arrival proof. The existing
ship-history query includes active ships, colony founding ships and station
founding ships. Retired identities are never reissued.

There are at most five records per outpost. Replaying these records in founding
revision order derives friendship-marker owners: the first founder receives the
marker, and another player must strictly exceed the incumbent's station count
to take it. Ties retain the incumbent. There is no independently mutable marker
map or VP accumulator to diverge from this history.

`GameRules::boardVictoryPoints` combines settlement VP with two points per owned
friendship marker. `StartingColonyDraft::setupVictoryPoints` adds existing fame
VP and remains the shared public scoring query. Ordinary stations give zero VP.
Reserve draws use the resulting current score. Snapshot validation reconstructs
marker ownership *before* the current turn to validate its already completed
Production report; founding or transferring a marker cannot change that roll.

`friendshipCardEntitlements()` exposes exactly one entitlement per station,
including civilization, founding player and ship ID. Marker transfers cannot
transfer these entitlements. All remain unclaimed: card selection and abilities
are deliberately inactive. A new match starts with an empty board/history.

## Protocol and snapshot checks

All peers must use **CSF16**, incompatible with CSF15 and earlier builds.
`TURN_ACTION` appends a dock index after the existing ship-decision ID: `-1`
means no dock, otherwise 0-4 selects the station slot at the movement endpoint.
It is legal only on `MoveShip`, with a nonempty route. Sender identity, match
ID, expected revision, monotonic action ID and replay protection are unchanged.

DRAFT appends station records between colony foundings and arrival proofs. Each
record names its retired ship, center, dock, civilization, founding turn/revision,
pod capacity and unclaimed flag. Readers bound counts and indices before use.
The conservative historical ship bound is now 114 (six players times three
transports plus nine colony pieces plus seven station pieces); discovery and
Flight readers use the same bound. The actual physical-stock checks are tighter.

Readers reject duplicate docks/retired identities, invalid cargo/owners,
nonexistent centers, impossible action timing, missing or forged arrivals,
insufficient recorded capacity, overstock, claimed cards and conflicting
civilization identities. TURN validates public outpost geometry and authorized
Flight timing. VIEW validates discovery before founding. Permanent records
cannot disappear or change when extending a previously accepted snapshot.

The latest Flight replay restores its retired ships and processes each station
conversion at its arrival revision. Older immutable founding records permit
complete recovery after several missed turns or foundings. Derived markers and
entitlements need no extra mutable wire fields. As with existing colony/Flight
history, arbitrarily old omitted movements cannot be completely reconstructed
without an unbounded action log; each ship retains its latest arrival proof.

Player views contain only public sector contents. DRAFT, VIEW, TURN and the
recipient's private HAND are validated and committed together. Hidden outposts
have no civilization labels, station-slot graphics, dock actions or special
route indicators. A guessed hidden dock gets a generic public-outpost rejection.
The renderer stores no station ownership and never receives the hidden setup.

## Files

Added:

- `include/TradeStationRules.hpp`, `src/TradeStationRules.cpp`.
- `tests/TradeStationTests.cpp`, `tests/TradeStationIntegrationTests.cpp`.
- This document.

Changed for this milestone (in addition to preserving the existing local
discovery work):

- `BoardState`, `FlightRules`, `GameRules`, `BoardRenderer` and `TurnPanel`
  headers and implementations.
- `StartingColonyDraft.cpp`, `StartingSetupActions.cpp`, `TradeAndBuildRules.cpp`,
  `MatchFlight.cpp`, `MatchTurnController.cpp`, `MatchStateObserver.cpp`,
  `FlightPanel.cpp`, `StartingColonyPanel.cpp`.
- `LanLobby.cpp`, `DiscoveryState.cpp`, `MatchSetupSerializer.cpp`, and
  `LanMatchProtocolTests.cpp` for wire compatibility and bounds.
- `TradeAndBuildRules.hpp` and `ShipConstructionTests.cpp` now use actual board
  station counts instead of the former hypothetical completed-station argument.
- `CMakeLists.txt`, `README.md`, and the discovery, Flight, construction,
  colony-founding and turn-flow documentation.

Board/catalog JSON, BoardEditor, match settings and F5/F6/F7 launch definitions
are unchanged.

## Verification and limits

`TradeStationTests` uses real setup, construction, exploration, production and
Flight actions, plus malformed-state fixtures. It covers all five pod thresholds,
full outposts, both pilots in 5-6-player matches, preserved transport identities,
seven-piece stock, marker ties/transfers, inactive entitlements, full-snapshot
recovery, corruption rejection, free founding, observer deduplication and reserve
score brackets.

`TradeStationIntegrationTests` uses two actual `Game` objects with dummy SDL
windows and real loopback sockets. It explores, plots routes through SDL input,
checks automatic dock selection, confirms three stations, rebuilds a retired transport, and checks
owner colors, public notifications, waiting controls and marker/VP transfer.
It also verifies station RGB after panning, zooming and resized letterboxing.
It saves selection, established, waiting and resized screenshots in `build/`.

Build and full-suite commands:

```text
cmake --build build --config Debug -- /m:1 /nr:false
ctest --test-dir build -C Debug --output-on-failure
```

Verified on 2026-10-24 with MSVC Debug: the complete build succeeded and all
18 CTest suites passed in 169.48 seconds. TradeStationTests passed with the
seven-VP reserve-bracket scenario; TradeStationIntegrationTests passed in
13.74 seconds. Existing Flight, construction, colony, discovery, production,
protocol, lobby and SDL suites all remain enabled and passed. Selection,
established, waiting and resized screenshots were inspected. `git diff --check`
passed, and board/catalog JSON, editor files and launch configurations have no
changes. Logs are `build/trade-stations-build.log` and
`build/trade-stations-tests.log`.

The socket/file tests required execution outside the restricted sandbox.
Headless SDL and loopback tests do not constitute visible F5/F7 sessions or
testing on separate LAN computers. No disk save/load feature, friendship-card
powers, encounters, pirate combat, terraforming or automatic endgame resolution
is introduced.
