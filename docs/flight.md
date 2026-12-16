# Host-authoritative Flight

## Replaying Flight after an equipment loss

An encounter can remove a Booster after a ship has moved or retired. Its
earlier arrival keeps the speed it had at the time. CSF23 checks the latest
Flight against the recorded movements and bonuses. Older arrivals use the
physical cap, recorded losses, elapsed turns and Scientist cards held at
arrival. Newly observed moves cannot use losses that predate the prior
snapshot. Accepted routes remain immutable. See the six-player Static Storm
regression in [full-match testing](full-match-testing.md).

## CSF20 and new Spaceports

An opponent already at a newly created launch site must leave at their next
eligible Flight if a legal endpoint is reachable. This applies even if an
encounter restricts that ship. The host checks reachable endpoints before
accepting Finish Flight. With no legal endpoint, the ship stays and the
obligation carries forward. An interrupted departure may continue through
discovery. The exception applies only to that departure.

The arrival or launch revision must precede the opposing shipyard. Moving
onto an existing opposing site remains illegal. Replaying a previous Flight
uses the ports that existed then. See the included almanac, page 17.

Earlier behavior: [Encounters and combat (CSF19)](encounters.md). Five physical
balls replace four-color sampling, and real encounters replace the old test skip.
The earlier notes below are historical where superseded by that guide.

Current extension: [Ice Planets and Pirate Bases (CSF18)](special-planets.md).
Liberation, permanent medals, reserve number discs, and match victory are now implemented.
The earlier milestone notes below retain their historical scope.

Current extension: [Friendship Cards (CSF17)](friendship-cards.md). Card selection,
abilities, 16-step Flight bounds and card snapshot fields supersede the earlier
milestone descriptions below.

Finish Trade & Build. The host automatically shakes once if either pilot has a ship.
Both pilots share the base result and add their own bonuses. Resolve any encounter
before moving. **Finish Flight** lets a pilot end early when permitted.
The host automatically finishes an exhausted opportunity after a short delay.

For each new revision, the topology-aware `automaticAction` checks the existing
finish validation and `hasFlightAction`. The latter checks each owned ship for
founding independently of movement. A legal colony site keeps the choice open
even after all speed is spent. For movable ships it searches public routes up
to remaining speed and stops at the first legal endpoint. An invalid stop,
mandatory departure, pending encounter or card claim still blocks completion.
The host never infers availability from the local selection. Two pilots get two
transactions, then production can roll. See [timing and UI](ui-mobile-milestone-4.md).

Select a ship and then a destination. Cyan squares show reachable endpoints and gold
squares mark eligible outposts. Check the numbered line and movement cost. Select
another endpoint to replace the preview, or press Escape to cancel. Choose
**Confirm Movement** or **Move & Dock** beside the destination. Choose
**Establish Colony** separately after a legal arrival.

The bounded breadth-first search expands each intersection once, sorting adjacent
coordinates before enqueueing. It uses ordinary topology edges and the public view.
End restrictions filter results without terminating traversal. The first qualifying
dock in ascending slot order goes into the same request as the displayed path.
Discovery can truncate the committed path. Choose a fresh destination to spend
remaining movement. See [the current controls](ui-gameplay-milestone-2.md).

Pan, zoom, Fit Board and resize use the same camera and logical coordinates as
`BoardNodePicker`. Route clicks commit on release over the pressed node. Focus
loss, resize, wheel zoom, leaving the viewport and middle-button presses cancel
held clicks. Construction controls only handle Trade & Build; Flight controls
only handle Flight. Panel clicks cannot become board steps. Match, turn, pilot
or ship selection changes clear previews; rejections retain editable routes.

## State and authority

`FlightRules` is SDL-independent. `MatchFlight.cpp` implements the Flight methods
of the existing `MatchTurnController`; it does not introduce another controller
or authoritative board. `BoardState` remains the sole ship owner.

`FlightState` contains the Flight turn, optional ball result, a separate
`EncounterState` (None, EncounterPending, SkippedForTesting), shake/acknowledgment
revisions, each pilot's speed, and ordered accepted movement records. Each
record stores ship ID, start, destination-only path, turn, pilot and revision.
Cost is path length; final position is the last node. The moved set is derived
from these records.

There are at most eleven positive-cost segments per ship and six participating ships.
Discovery interruptions and remaining movement are described in [discovery.md](discovery.md). The latest Flight
survives into the next Production/Trade & Build phase to validate snapshots
that skipped movement and Finish Flight packets. It resets when the next Flight
begins. A separate bounded map stores ship IDs and arrival turns for pending
colony-site obligations.

The host validates on the existing scratch copies of controller, match and
reserve, then commits once. Ordinary movement changes the selected ship's position
and Flight bookkeeping. It does not allocate IDs, alter owner/type/construction
metadata, charge cards, change equipment, award fame/VP or create settlements.
Atomic docking additionally retires the ship, establishes a Trade Station and
updates friendship-marker scoring; see [trade-stations.md](trade-stations.md).
Discovery can interrupt a route and reveal its precomputed contents. Further
segments share the same movement allowance; a route without discovery completes
movement. Unmoved ships may be left alone.

## Mothership

The persistent host RNG is seeded once with `publicSeed ^ 0x464c5954`,
independently of production dice, sectors, player order and private reserve/theft
randomness. Rejected actions discard scratch RNG state. Restarting recreates the
stream; fixed seeds reproduce results in the supported build environment.
Clients receive results and never shake locally.

The host draws two distinct physical balls from a pool of five. When the
result triggers an encounter, [encounter decisions](encounters.md) must
finish before movement. The pilot's effective speed includes physical Boosters
and Scientist bonuses, up to 16 steps per ship. Pilot 1 still shakes if only Pilot 2 has ships. If neither
pilot has ships, their opportunities can finish without shaking.

## Routes and No Blockade

`A -> B -> C` is sent as `[B,C]`, costs two and follows ordinary `BoardTopology`
edges. Repeated intersections count again. Special connections, including
wormholes, are excluded. Planetary centers are filtered from traversable
topology without changing editor geometry. Colony sites are ordinary neighbors
of resolved planetary centers sharing two system hexes. Docking points use
actual resolved outpost centers present in topology; they can be traversed.

Intermediate ships, colonies and spaceports do not block traversal and are
never overwritten. Final destinations reject other pieces, another player's
outward spaceport sites (using construction geometry), closed unused starting
sites, colony sites for Trade Ships, and docking points without an eligible Trade Ship and explicit station-dock choice.
A loop can return to its own origin unless that ship owes a colony-site departure.

A Colony Ship can end at an otherwise legal planetary colony site. It records
pending founding without automatically creating a colony. The owner may use
**Establish Colony** when the founding rules permit it. On the owner's next Flight
opportunity in either pilot role, it must found there or vacate that node if a legal
endpoint is reachable within speed. Landing at another colony site creates a
new obligation there. Bounded reachability is only used to check the obligation,
never to plan a player route. If no legal endpoint exists, Finish Flight is
permitted and the obligation remains. No colony, removal or relocation is
fabricated. Pirate/ice/three-player restrictions are enforced by the explicit
[founding action](colony-founding-and-ui.md).

Rules were checked against the included 2019 rulebook pages 6–8, the almanac's
Colony Sites / Flight Rules / Spaceport Sites entries, and the extension's
Flight Phase / No Blockade entries. Encounter skipping remains an explicit testing limitation.

## Historical CSF16 snapshot format

The following describes the earlier CSF16 milestone. See [CSF23](turn-flow.md) for current validation.
After the existing construction fields, `TURN_ACTION` appends `shipId stepCount`
and `x y` pairs, followed by a ship-decision ID (Found Colony or Stop Ship; zero otherwise),
then a station-dock index (-1 for none, or 0-4 on MoveShip).
Non-movement actions send `0 0` for the route. No speed, price, owner, board
replacement or random result is accepted from clients.

| Value | Action |
| --- | --- |
| 0–3 | Roll, Discard, Steal, Finish Trade & Build |
| 4 | Finish Flight with rule checks |
| 5–7 | Supply trade, equipment purchase, ship construction |
| 8 | Shake Mothership |
| 9 | Skip Encounter for Testing |
| 10 | Move Ship |
| 11 | Found Colony (ship ID only) |
| 12 | Stop interrupted ship (ship ID only) |

Signed bounded parsing validates counts before allocation, limits paths to 11,
checks coordinates, unused payloads and trailing fields. Existing match ID,
expected revision, socket authentication, monotonic action ID, duplicate/stale
rejection and one-pending-request rules remain.

Each accepted action increments match revision exactly once. Shakes/skips/segments/stops
have a separate cumulative `flightActions` counter; Finish Flight is a phase
advance. Paid transaction counters remain exclusive to Trade & Build. Revision
bounds also include permanent founding records, while exact same-turn revision differences and
public supply/hand-payment invariants remain checked.

Ship records append immutable `launchPosition`. Starting deployment is replayed
at these origins, preserving setup validation. Current positions are installed
together after grants. Later construction validates origin geometry, stock,
owner and metadata; current occupancy is independent. This permits reusing a
launch node after an earlier ship leaves.

Clients check immutable identity, monotonic turns/phases/counters, ball
interpretation, Booster speeds, pilot order, decision revisions, per-ship cumulative movement
budgets and route limits. `validFlightSnapshot` reverses the bounded records into a
scratch board and replays ordinary paths and endpoint rules. Ships built after
the retained Flight are excluded from historical replay. Within that Flight,
`extends` requires every displacement to match an unseen authorized record
starting at the previously accepted position. Accepted records cannot change.
First-Flight and current-build origins must match immutable launch coordinates.

Complete snapshots may skip actions and completed turns. Beyond the retained
Flight, identity, occupancy, geometry and monotonic history are checked; clients
cannot reconstruct every omitted old action without an event log. This limit is
deliberate. `DRAFT`, public discovery `VIEW`, `TURN` and recipient-only `HAND` still become visible
atomically. Flight introduces no private data.

## Files and verification

New: `include/FlightRules.hpp`, `src/FlightRules.cpp`, `src/MatchFlight.cpp`,
`src/FlightPanel.cpp`, `tests/FlightTests.cpp`, this document.

Updated: CMake; BoardState, GameTypes, MatchTurnController, StartingColonyDraft,
TurnPanel headers/implementations; Game and LanLobby implementations;
ShipConstructionTests, MatchTurnTests, LanLobbyTests, LanMatchProtocolTests and
GameBoardIntegrationTests; README and turn/construction documentation.

```
cmake --build build --config Debug -- /m:1 /nr:false
ctest --test-dir build -C Debug --output-on-failure
```

The Flight suite covers ball combinations, independent persistent RNG, geometry,
limits/backtracking/occupancy, same-turn new ships, both pilots, encounters,
snapshot corruption/recovery, per-ship budgets, colony obligations and blocked/
no-ship fallbacks. Socket tests cover displacement, stale/replayed/old-match
requests, six-player shared speed, delayed snapshots and hand privacy. The
two-Game SDL test covers selection/editing/confirmation, disabled endpoints,
held-click cancellation, camera mapping, persistent positions and rendering.
Existing suites remain enabled.

Earlier Flight milestone verification on 2026-10-20: the full Debug build succeeded and all 16 CTest
suites passed (139.81 seconds). The SDL integration suite also passed separately.
Route-preview and encounter-placeholder screenshots were visually inspected.
These checks used the dummy SDL driver and local socket clients.
For the subsequent colony-founding milestone's results, see
[colony founding and multiplayer presentation](colony-founding-and-ui.md#code-and-verification).

Live F5/F7 windows and separate LAN computers still need manual acceptance.
Board/catalog data, BoardEditor, settings and
F5/F6/F7 shortcuts are unchanged.
