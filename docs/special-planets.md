# Ice Planets and Pirate Bases (CSF18)

The [CSF20 partial refill rule](turn-flow.md) applies only to resource cards.
The separate reserve of number discs for liberation is unchanged.

[Encounters and combat (CSF19)](encounters.md) remain in effect. Encounter
effects now change physical equipment and ordinary fame; permanent rewards and
Scientist bonuses remain intact. Older testing-only skip instructions are obsolete.

Ships automatically terraform discovered ice planets or defeat pirate bases when
they move to an adjacent board vertex with sufficient equipment. Both ship types
qualify, including when passing through an intersection. Discovery resolves first;
every qualifying adjacent planet is processed. Upgrades and movement points are
not consumed. Insufficient equipment has no penalty or repeated notification.

Each liberation awards its owner one permanent victory point, removes the special
overlay and colony restriction, and assigns one randomly drawn reserve production
disc. Ordinary production uses the planet's original resource. No resources are
awarded immediately or retroactively. All adjacent specials must be resolved before
founding a colony; any otherwise eligible player may then settle there.

## Rules and configuration

The existing catalog matches the illustrated components in the official 2019
[almanac, page 5](https://www.catan.com/sites/default/files/2021-06/catan_starfarers_almanac_eng_190823s_0.pdf):
ice requirements **3, 4**, pirate requirements **4, 5, 6**, and reserve numbers
**3, 9, 10, 11, 11**. These values are preserved rather than substituting the lower
suggested fallback values. The generator still places 36 discs, matching their
existing symbols; specials remain in the hexagon pool, outside starting systems.

The [rulebook, pages 7–8](https://www.catan.com/sites/default/files/2021-06/catan_starfarers_rulebook_eng_190823s_0_0.pdf)
and almanac Ice Planets / Pirate Bases entries govern the adjacency, automatic
resolution, permanent reward and random replacement. Existing Scientist cannon
bonuses count against pirates; no new friendship abilities are introduced.
Purchases and card claims never trigger liberation without a subsequent legal move.
Random pirate encounters remain separate.

Scores now include liberation medals in every existing board-score consumer,
including reserve resource entitlement and A Helping Hand eligibility. The live
controller also checks the configured victory target during the current pilot's
opportunity and rejects further actions after a win. This fills the former gap
between the older `Player` victory predicate and live board-based scoring. The
included 5–6-player extension, page 7, permits both pilots to win in phase order.

## State, transactions and networking

- A planet's axial hex coordinate is its stable match-local identity. Generated
  `ResolvedPlanet` resource/type/requirement data stays immutable. Discovery remains
  in `DiscoveryState`; unknown planets never enter the public view.
- `BoardState::liberations()` contains bounded permanent records: planet ID,
  responsible player and ship, reached vertex, turn/revision, qualifying strength,
  and assigned physical reserve disc. Scores are derived from these records, so
  visits and later colonies cannot duplicate or transfer medals.
- `HostResourceReserve` owns the available production discs separately from resource
  cards and uses its persistent private RNG. LAN match creation supplies the loaded
  catalog's reserve pool. Duplicate identities and invalid contents are rejected.
  Selection removes a physical disc; exhaustion throws instead of inventing a roll.
- Movement's existing scratch transaction includes discovery, board, inventory and
  RNG. If even the second of several qualifying planets exhausts the reserve, the
  entire action is rejected without movement, reveals, rewards or RNG consumption.
- `DRAFT` appends liberation records. `VIEW` retains immutable discovered contents;
  clients combine these with runtime records only after the existing matching
  `DRAFT` / `VIEW` / `TURN` / recipient-only `HAND` staging completes.
- **CSF18** is incompatible with older clients. There is no new client action or
  client-supplied strength, token, adjacency, score or liberation decision. Existing
  authenticated sender, match ID, expected revision and action-ID checks still apply.
- Readers check bounded records, physical token uniqueness, historical ship owner,
  public planet type, topology adjacency, equipment bounds, discovery timing and
  accepted movement provenance. Accepted records cannot be changed or removed.
  The retained latest Flight provides exact route evidence; older histories retain
  the same bounded-proof limitation as existing colony/station snapshots.
- Production replay excludes liberations and founding from the current turn's
  earlier production roll. Reserve-entitlement replay likewise subtracts medals
  earned after that roll.

No remaining reserve order, private RNG state or hidden special information is
serialized. The initial catalog's public rules are not secret random outcomes.
New matches recreate reserve inventory and clear runtime records and observers.

## Interface

Ice planets have a light blue overlay and snowflake mark; pirate bases use dark red
and crossed cannon marks. Their existing I/P labels show the requirement. A resource
colored rim preserves the underlying planet identity. Freed planets return to their
normal color and show their production number; the latest liberation has a gold ring.

Hover over a discovered special or formerly special planet to inspect requirements,
your physical equipment and applicable cannon bonus, reward and movement condition.
This inspection works for waiting players. It adds no manual liberation button.
Colony-founding rejection messages explain unresolved adjacent specials.

The public player table's **L** column counts permanent liberation medals. The
**Friendship Cards** collection also lists each player's liberated planet coordinates
and turn, separate from friendship cards and losable fame pieces. The public activity
feed announces each successful liberation and a win to both host and clients.

## Verification

Completed verification on 2026-12-11: the complete Debug build succeeded without
compiler warnings or errors. All **21 CTest suites have passed**, across the full
run (20/21, 215.88 seconds) and the corrected station-test rerun (1/1, 23.59 seconds).
The sole full-run failure was the old station score assertion omitting newly earned
liberation medals; the corrected assertion retains the marker-transfer check.
After the final label-contrast adjustment, MatchSetupTests and the two-player
SpecialPlanetIntegrationTests both passed again. Generated board and host/client
screenshots were visually inspected. `git diff --check` passed.

Logs: `build/special-build-final.log`, `build/special-ctest-final.log`,
`build/special-station-retest.log`, and `build/special-visual-retest.log`.
The socket tests required execution outside the restricted sandbox; initial
sandbox-only runs timed out during LAN discovery and are not counted as passes.

Build and test from the project root:

```powershell
cmake --build build --config Debug -- /m:1 /nr:false
ctest --test-dir build -C Debug --output-on-failure
```

`SpecialPlanetTests` covers 100 generated seeds, official counts, starting exclusion,
hidden payloads, exact/excess/insufficient upgrades, both ship types, transit and
multiple adjacent specials, no automatic conversion, partial-reserve rollback,
draws without replacement, unchanged equipment/hands, colony restrictions, same-turn
founding, production timing, score thresholds, duplicate requests, snapshot recovery,
forged adjacency and fresh-match reset.

`SpecialPlanetIntegrationTests` runs two real loopback TCP/UDP clients and two
headless SDL games. It navigates from public exploration information, discovers and
immediately liberates ice and pirate planets using Trade Ships, compares full public
board state and scores, checks both notification feeds and medal collection, and
captures host/client previews in `build/special-planets-*.png`.

The existing generation renderer test now checks special-overlay colors. The station
unit fixture uses intentionally unreachable special requirements to keep its isolated
station-scoring assertions independent of this new automatic mechanic. The station
LAN test now includes liberation medals when checking total score, while still
asserting exactly one friendship marker and its transfer.

## Manual multiplayer check

1. Build once and run two instances from the repository root. Use **Auto Host / Join**
   on each, select Classic and start a match. Both executables must speak CSF18.
2. For a quick test, configure 6 Boosters, 5 Freight Pods and 6 Cannons, and a high
   victory target. For deterministic placement, set `STARFARERS_DISCOVERY_SEED=42`
   before launching the host. Normal lower equipment settings exercise failure cases.
3. Complete setup, deploy a Colony Ship on one instance and a Trade Ship on the other.
   Roll, finish Trade & Build, shake, and use the existing testing-only encounter skip
   if necessary. Fly toward unexplored systems using legal highlighted paths.
4. Check that hidden planets reveal no special labels before discovery. Hover after
   discovery. Move through an adjacent vertex; sufficient equipment automatically
   replaces the special with a number and increases VP and L on both screens.
5. Continue after discovery if speed remains. Revisit next turn and send an ordinary
   movement request again: no second medal. With low equipment, verify movement is
   still allowed but adjacent founding is unavailable with an explanation.
6. After all specials adjacent to a colony site are freed, establish a colony there.
   On a later matching dice roll, check ordinary resource production. Inspect the
   medal collection and confirm ownership stays with the liberating player.
7. Leave and start a new match; medals and reserve usage must reset. For a victory
   check, use a target above starting VP and liberate enough planets on your opportunity.

## Scope and files

New: `src/SpecialPlanets.cpp`, `tests/SpecialPlanetTests.cpp`,
`tests/SpecialPlanetIntegrationTests.cpp`, and this guide.

Core changes: `BoardState.hpp`, `HostResourceReserve.hpp/.cpp`,
`MatchTurnController.hpp/.cpp`, `MatchFlight.cpp`, `FlightRules.cpp`,
`GameRules.cpp`, `StartingColonyDraft.cpp`. Presentation changes:
`BoardRenderer.hpp/.cpp`, `Game.hpp/.cpp`, `LocalActionContext.cpp`,
`MatchStateObserver.cpp`, `FriendshipPanel.cpp`. Transport/build/regressions:
`LanLobby.cpp`, `CMakeLists.txt`, `LanMatchProtocolTests.cpp`,
`MatchSetupTests.cpp`, `TradeStationTests.cpp`, `TradeStationIntegrationTests.cpp`. README and earlier milestone
guides link to this current behavior. Existing uncommitted friendship-card work
is retained.

The repository still has a base-game sector catalog, even when using its existing
5–6-player turn flow; this does not add expansion artifacts, sectors or reserve
discs. Existing reconnect behavior returns players to a lobby/new match rather than
resuming an in-progress match. Complete snapshots preserve liberation records, but
this change does not introduce a savegame or mid-match rejoin system. Random
encounters remain the existing explicit testing placeholder. Testing on separate
physical LAN computers remains a manual acceptance step.
