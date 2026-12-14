# Friendship Cards (CSF17)

Current extension: [Encounters and combat (CSF19)](encounters.md). Encounter
effects now change physical equipment and ordinary fame; permanent rewards and
Scientist bonuses remain intact. Older testing-only skip instructions are obsolete.

Current extension: [Ice Planets and Pirate Bases (CSF18)](special-planets.md).
Liberation, permanent medals, reserve number discs, and match victory are now implemented.
The earlier milestone notes below retain their historical scope.

Rules reference: the official [2019 almanac, page 20](https://www.catan.de/sites/default/files/2021-06/catan_starfarers_almanac_eng_190823s_0.pdf).
The requested Helping Hand target choice and optional Relief decline are explicit actions.
No encounters, combat resolution, expansion cards, board/catalog changes, or endgame logic are added.

## Ownership and mandatory choices

`FriendshipCardRules` contains one constant array of 20 physical definitions. `FriendshipCardId`
values 0–19 are stable wire identities. `FriendshipAbility` represents the effect separately:
the two Fame for Sale cards and three Combined Scientist cards have distinct physical IDs.
Each civilization has exactly five cards. Available cards and owned abilities are queries over
`BoardState::tradeStations()`, not separately mutable player inventories.

A station retains its retired ship, owner, civilization, dock, founding turn and revision.
Its existing entitlement is resolved by storing an optional card ID and claim revision on that
same record. The claimed flag remains for existing consumers and must agree with the ID.
The owner and source ship are derived from the station, so there is no independently mutable
claim owner. Station claims never move with majority markers and do not themselves award VP.

The controller derives the pending choice from unclaimed station entitlements. Until it is
resolved, all gameplay actions except claiming that card are rejected. The client sends only
the physical ID; the host derives the station and validates its owner, civilization and available
inventory. A claim advances revision exactly once, immediately after founding. Both records
remain in complete snapshots. Restart creates an empty board and empty usage state.

## Effects

- Green Folk: ordinary planetary claims receive one extra of the matching type when that type
  produces. Bonuses are included before the existing all-or-nothing per-resource shortage check.
  The public report identifies bonuses. Claims from stations founded this turn are excluded
  when reconstructing the earlier production roll.
- Merchants: `TradeAndBuildRules` calculates the offered resource's rate from ownership.
  Resource-specific 2:1 trades are unlimited; Goods 1:1 records a once-per-turn use and then
  falls back to ordinary Goods 2:1. The existing atomic supply transaction handles payment.
- Scientists: effective speed adds the derived bonus to base speed and physical Boosters.
  Effective Cannons are available as a reusable query. Equipment counts and caps are unchanged.
  Routes, parsers and snapshots use the shared maximum of 16. Each accepted movement segment
  retains its effective speed. Claim revisions determine historical bonuses. An unfinished
  discovery interruption may benefit from new speed; completed movement is never reopened.
- Reduced Tribute: the host uses a threshold of 12 instead of 7 for that holder, including
  off-turn discards. The fraction remains half, rounded down.
- Fame for Sale: spends one Goods, returns it to ordinary supply and adds one fame piece.
  Existing scoring derives one VP per pair of pieces. Both copies share one use per turn.
  The existing fame model has no shared stock; no new per-player or shared stock cap is invented.
- A Helping Hand: requires at least two strictly higher-scoring opponents, then accepts one or
  two distinct nonempty eligible targets. It validates every target before drawing. The existing
  private host RNG selects cards; hands, RNG and reserve commit together or not at all.
- Galactic Relief: after actual non-seven production awards, an eligible holder receives a
  production subphase to choose an available supply resource or decline. Empty supply resolves
  automatically. Normal reserve draws follow these decisions and do not affect eligibility.

## Usage and snapshots

Each player's bounded `FriendshipUsage` stores cumulative counts plus the most recent turn and
revision for Goods, Fame, Helping Hand and Relief. Comparing a use's turn to the current turn
provides the limit; snapshots never reset it. Pilot 1 and Pilot 2 use their actual Trade & Build
opportunities. Helping Hand stores public target IDs but never stolen resource identities.

Card claims and nontrade card actions have separate revision accounting. Goods exchanges remain
supply transactions. Fame totals must match accepted purchase counts. Readers validate physical
IDs, civilization, immutable claims, revision uniqueness, usage limits since acquisition, legal
pilot opportunities, production eligibility and historical movement speed. Same-turn progression
checks account for zero-loss Goods exchanges, fame payment, and private theft hand-count transfers.
Complete snapshots can skip intermediate actions and turns without replaying private hands.

CSF17 is incompatible with CSF16. DRAFT adds card identity/revision to stations; TURN adds ability
usage, Relief status, Green Folk report details and per-segment speed. TURN_ACTION appends a card
ID, optional Relief resource and bounded Helping Hand targets. Existing socket identity, match ID,
expected revision, monotonic request ID and duplicate rejection still apply. VIEW/DRAFT/TURN and
recipient-specific HAND remain staged and committed together. No opponent hand or private RNG
state is broadcast. Exact public supply counts retain their existing inference limitations.

## SDL interface

The automatic selection panel shows remaining physical cards and an explicit confirmation.
Waiting players retain the board, scoreboard, their own hand and utility controls. The Friendship
Cards button opens a scrollable public collection and an abilities view. Fame and Helping Hand
buttons exist only for legal actions; usage is also shown as read-only text. Relief controls are
shown to its holder even off-turn. Supply trading automatically shows the current rate.
`MatchStateObserver` reports new claims, Scientist speed, Green Folk bonuses and card actions,
with revision-based deduplication and recipient-specific hand updates.

## Verification

`FriendshipCardTests` covers the physical catalog, typed requests, passive abilities, improved
trades, Fame, Helping Hand including Pilot 2, Relief, and snapshot progression. `TradeStationTests`
retains real exploration/founding coverage and adds mandatory claims, all four civilizations,
physical exhaustion, immutable routes, and complete snapshot recovery. The two-instance SDL
station test selects and confirms cards through real controls and compares synchronized ownership.
Existing suites remain enabled. Build/test results and remaining manual checks are recorded in
the implementation report.

Live F5/F7 sessions on separate LAN computers remain a manual acceptance check. The existing
ReserveBlocked behavior is unchanged; no new finite-reserve refill rule is invented.

## File manifest

Added:

- `include/FriendshipCardRules.hpp`, `src/FriendshipCardRules.cpp`: physical inventory and pure ownership/effect queries.
- `src/MatchFriendship.cpp`: authoritative claims, abilities, usage and snapshot fields.
- `src/FriendshipPanel.cpp`: selection, public collection, Relief and Diplomat controls.
- `tests/FriendshipCardTests.cpp`: catalog, effects, movement and conservation regression coverage.
- `docs/friendship-cards.md`: architecture, protocol and verification notes.

Modified:

- `include/BoardState.hpp`, `src/StartingColonyDraft.cpp`: station claim provenance and immutable history validation.
- `include/MatchTurnController.hpp`, `src/MatchTurnController.cpp`: typed actions, production, per-turn uses and revision accounting.
- `include/TradeAndBuildRules.hpp`, `src/TradeAndBuildRules.cpp`: ownership-aware supply rates.
- `include/FlightRules.hpp`, `src/FlightRules.cpp`, `src/MatchFlight.cpp`: 16-step bound, historical speed and interruption accounting.
- `src/LanLobby.cpp`: CSF17 transport and bonus-report validation; recipient-specific HAND delivery retained.
- `include/LocalActionContext.hpp`, `src/LocalActionContext.cpp`: mandatory card/Relief action visibility.
- `include/TurnPanel.hpp`, `src/TurnPanel.cpp`, `src/FlightPanel.cpp`: card panel integration, current rates, bonuses and production detail.
- `src/MatchStateObserver.cpp`: public card/effect notifications without opponent resource identities.
- `tests/TradeStationTests.cpp`, `tests/TradeStationIntegrationTests.cpp`, `tests/LanMatchProtocolTests.cpp`, `tests/MatchTurnTests.cpp`: claims, all civilizations, SDL confirmation/collection, protocol rejection and updated wire-field checks.
- `CMakeLists.txt`, `README.md`, `docs/trade-stations.md`, `docs/flight.md`, `docs/turn-flow.md`: source/test registration and current milestone links.

## Recorded verification results

MSVC Debug build of all targets succeeded. `git diff --check` found no whitespace errors.
The complete CTest run passed **19/19 suites** in **308.35 seconds**.
After the final snapshot-history checks, all **8 affected suites** passed in **237.20 seconds**.
The final notification/layout/feedback changes were then verified with:

- `FriendshipCardTests` and `FlightTests`: **2/2 passed**, 6.49 seconds.
- `GameBoardIntegrationTests`: **passed**, 35.87 seconds.
- `TradeStationIntegrationTests`: **passed**, 21.04 seconds.

The final two-instance test opens the collection, verifies claim confirmation feedback, and
returns to Flight. Generated card-selection and collection screenshots were visually inspected;
the card-view button is in the match header, separate from Finish Flight.

Local socket and atomic temporary-file tests were run outside the restricted sandbox after
confirming that its restrictions caused discovery and file-replacement failures. An earlier
full run spanned a long system pause and is not used as a timing or completion result.

Logs: `build/friendship-build-final.log`, `build/friendship-tests-final.log`,
`build/friendship-validation-tests.log`, `build/friendship-notification-tests.log`,
`build/friendship-ui-regression.log`, and `build/friendship-ui-final.log`.
Previews: `build/trade-stations-friendship.png` and `build/trade-stations-collection.png`.
