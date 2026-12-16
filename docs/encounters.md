# Encounters and combat (CSF19)

CSF20 preserves encounter choices and adds the [mandatory Spaceport
departure exception](flight.md). Tethered Cargo cannot prevent a ship
from clearing a newly restricted launch site. Other ships remain subject
to their restrictions.

**Prototype Encounters — Not Official 2019 Card Text.** The ten cards in this
milestone are original scenarios for exercising the engine. They are not the
32-card official deck. The included 2019 rulebook (Flight, pages 6–8), almanac
(Combat Strength, Encounters, Fame, Mothership), and 5–6-player rules (page 7)
provide the mechanical references. No official card text is transcribed.

## Playing an encounter

The host automatically shakes when required after Trade & Build. Black fixes the original base
speed at 3 and opens the encounter panel. Select an option and explicitly confirm
it. Only the required respondent sees interactive controls. Pay-resource decisions
use a private card selector. Equipment decisions show all three physical inventories,
their caps and the projected count for each eligible change. Select a row, then
confirm the named module. Scientist bonuses never enter these counts.

For Tethered Cargo, the salvage result leads back to the map. Select a cyan
ship, check the gold outline, type and restriction, then confirm beside it.
Overlapping eligible pieces have separate owner and type buttons. Escape
clears the selection. It cannot skip a decision. Other players can inspect
the board while waiting. The host checks the same typed decision and stable ID.
See [milestone 4](ui-mobile-milestone-4.md).

Confirm genuine choices. CSF23 advances result-only nodes, forced combat and
empty choice lists through the host clock. Each transition still records the
encounter ID, decision index and public consequences. The centered outcome
expires automatically and **History** retains recent results. Movement remains
blocked until the whole encounter completes. There is no testing-only skip.

Both eligible pilots in a 5–6-player match use the same physical card. Pilot 1
commits the initial answer, then Pilot 2 commits, before either initial branch is
revealed. Each pilot's result and follow-up decisions then resolve in order.
A pilot without an active ship is excluded. The host still performs the shared speed
shake when only Pilot 2 has ships. With neither pilot eligible, Flight can finish
without a shake. A global card instead visits the entire frozen seating order
exactly once, including nonpilots, without duplicating the event for each pilot.
Players with no physical upgrades are automatically skipped by global damage.
If nobody is affected, the card completes during the shake without a response.

The board, private hand, scores, equipment, card collection and activity remain
inspectable. Pan, zoom, Fit Board, Leave Lobby, Quit, and F5/F6/F7 remain available.
A phase/revision change cancels held buttons and clears uncommitted selections.

## Original prototype cards

The following is developer documentation and deliberately contains spoilers.
The ordinary encounter interface only reveals a selected result after commitment.

| ID | Title | Behavior exercised |
| --- | --- | --- |
| 1 | Relay Repair | Yes/no; an accepted repair earns one fame piece |
| 2 | Research Tender | Offer zero, one or two cards; private payment to supply; matching fame |
| 3 | Supply Capsule | Yes/no followed by selecting one available supply resource |
| 4 | Foundry Courier | Yes/no followed by a free physical upgrade, respecting caps |
| 5 | False Beacon | Endorsement loses up to two ordinary fame pieces |
| 6 | Patrol Challenge | Physical Booster escape comparison; fresh combat against second-right neighbor; fame and equipment consequences |
| 7 | Tethered Cargo | Specific Ore award plus selection of one ship to stop this Flight |
| 8 | Static Storm | Every player chooses one physical upgrade to lose, in seating order |
| 9 | Quiet Aurora | Two harmless choices with no gameplay effects |
| 10 | Salvage Writ | Choose an opponent; host randomly transfers one private resource |

Prototype policies: specific supply awards are capped by available cards, selected
resource awards list only fulfillable choices, and the host advances an empty choice set
without applying a selection. Fame loss is capped at the ordinary fame held.
Equipment loss with no physical upgrades does nothing. Nothing removes permanent
liberation points, friendship markers, settlements, or Scientist virtual upgrades.
For a two-player match, Patrol Challenge uses the other player as the adversary:
its second-right role would otherwise wrap back to the pilot. This is an explicit
prototype role policy, not a claim about unspecified official card instructions.

## Architecture

`CombatRules` owns five physical ball identities: Yellow A, Yellow B, Blue, Red,
and Black. Shaking samples one of five, then one of the remaining four. Colors
and values are derived from identities. Ten unordered pairs contain four Black
pairs and one double-Yellow pair. Non-Black speed sums values; Black flight speed
is 3. Combat always sums the two values (Black is zero), physical Cannons and
revision-aware Scientist Cannon bonuses. Ties favor the encountering pilot.
Combat consumes fresh shakes for each role, including overlapping pilot/adversary
roles in five players; it never enters the encounter-trigger path. Pirate-base
liberation retains its separate automatic strength check.

`EncounterRules` contains typed definitions, forward-only choice nodes, conditional
branches and effects. Definitions validate their bounded graph before use. Each
node declares a choice kind; a branch declares its revealed text, conditions,
effects and next node. The engine uses these definitions rather than card-specific
switches in networking or rendering. `EncounterDeck` owns a persistent independent
RNG, physical draw/discard piles and at most one current card. Draw while active
is an error. Exhaustion explicitly shuffles the discard pile; it never generates
cards. Production, movement, resource-reserve, discovery and liberation random
streams retain their existing algorithms and ownership.

Normal LAN match creation supplies an independent private encounter seed. Explicit
fixed match seeds provide reproducible development decks. The deck is never part
of the public snapshot, and clients never choose rolls or rewards.

`MatchTurnController` remains the only turn controller. `MatchEncounter.cpp`
implements its encounter methods against existing `StartingColonyDraft` hands,
`MatchPlayerState` equipment/fame, `BoardState` ships and `HostResourceReserve`.
The existing scratch transaction includes the deck RNG. Invalid requests commit
nothing, including payment, draw position, combat rolls, effects or revision.
Every accepted intent consumes one authoritative revision.

The current card retains bounded public history: committed choices, actors,
combat rolls, effect deltas, and revisions. Its public starting values provide
replay evidence. Cumulative encounter deltas are accounting provenance, not a
second inventory. Physical equipment-loss counters preserve validation of older
Trade Stations and liberated planets after later losses. Restrictions refer to
stable ship IDs and the retained Flight; they clear when the next Flight starts.
Booster changes update unspent Flight speed before ordinary movement begins.

The existing victory target and winner path handle encounter fame awards. A
winning pilot ends the match immediately; no later encounter or movement action
is accepted, including Pilot 2's result after Pilot 1 wins.

## Privacy and protocol

CSF19 is incompatible with CSF18. Discovery and TCP use the same version.
`TurnRequest::encounterChoice` carries an encounter revision identity, decision
index, typed choice, selected value and (only for payment) a private resource
selection. It carries no client-provided result or combat strength. Existing
sender authentication, match/revision checks, action IDs and pending-request
protection remain in `LanLobby`.

`TURN` includes current-card provenance and revealed records; `DRAFT` adds effect
accounting and historical equipment-loss evidence. `HAND` is still sent only to
its recipient. The matching DRAFT/VIEW/TURN/HAND commit barrier is unchanged:
public counts and exact recipient hands become visible together. Exact private
payments, selected reward types and stolen resource types are absent from encounter
history. Selected rewards use a redacted public choice marker; exact changes reach
the owner through HAND. As before, ordinary supply totals are public, so supply
changes can still reveal deductions about resource types. Future deck order, RNG state, future card IDs,
and unrevealed branch text are never serialized. There is no optional human
reader role; the digital reader reveals results automatically.

Definitions exist in client binaries for this prototype. Someone inspecting the
executable can learn those definitions; this is normal-interface secrecy, not
cryptographic protection. Production seeds are not a substitute for secret deck
seeds. Explicit fixed-seed development matches are intentionally reproducible.

Snapshot reading replays the bounded current-card decisions, checks actors,
branch order, effects, combat identities and equipment, eligible pilots, immutable
accepted history and completion. Action bounds derive from the definition graph
and physical movement budget. Missing intermediate snapshots are supported.
Private payment composition remains authoritative on the host. Across completely
omitted older Flights, public cumulative bounds and permanent provenance remain
the limit of validation, rather than an unlimited event log.

## Tests and acceptance

Implementation file map:

- Added `include/CombatRules.hpp` and `src/CombatRules.cpp` for physical balls,
  strength calculations and circular adversary selection.
- Added `include/EncounterRules.hpp`, `src/EncounterRules.cpp` and
  `src/MatchEncounter.cpp` for definitions, the deck, decisions, effects and replay.
- Added `src/EncounterPanel.cpp`; updated `TurnPanel`, `FlightPanel`,
  `LocalActionContext` and `MatchStateObserver` for controls and activity.
- Updated `MatchTurnController`, `MatchFlight`, `FlightRules`, `MatchFriendship`,
  `BoardState`, `MatchPlayerState`, `StartingColonyDraft` and `SpecialPlanets`
  to integrate consequences while retaining historical validation.
- Updated `LanLobby` for CSF19 and private encounter seeding.
- Added `tests/EncounterTests.cpp` and `tests/EncounterTestSupport.hpp`; updated
  Flight, turn, construction, trade-station, special-planet, LAN and two-window
  integration tests. `CMakeLists.txt` includes the new sources and test target.
- Updated the README and the Flight, Friendship Card and special-planet milestone
  documents to point to this implementation.

`EncounterTests` exercises mathematical ball probabilities, deterministic decks,
active-card protection, recycling, choices, payments, public/private boundaries,
atomic rejection, combat, follow-ups, resource conservation, global responses,
2/3/4/5/6-player sequencing (150 card/answer/player-count scenarios), observer
deduplication and recipient updates, and snapshot replay/recovery. Existing Flight and LAN
fixtures now resolve real encounters using legal intents. The two-window SDL
regression continues to cover the shared board and recipient-only resources.

Build and run from the repository root:

```powershell
cmake --build build --config Debug -- /m:1 /nr:false
ctest --test-dir build -C Debug --output-on-failure
```

The Windows Debug build passed all 22 CTest suites in 208.61 seconds. The run
included LAN socket tests and two SDL game instances on one machine. The
captured Patrol Challenge showed the pilot and waiting views before commitment,
then separate combat rolls and the required equipment choice after a 4–5 loss.
The manual F5/F7 workflow and play across separate LAN machines were not tested.

For manual acceptance, launch with F5 and F7, join the same lobby, complete setup,
and advance to Flight. On Black, choose and confirm an answer, finish follow-ups,
compare public results on both windows, inspect each owner's private hand, and
resume movement. Repeat in a five- or six-player match with different pilot
answers, and with Static Storm requiring a nonpilot's equipment choice.

Authentic cards require authorized, complete card data mapped to validated
nodes/conditions/effects, including card-specific global and reshuffle rules.
Additional mechanics outside this milestone need focused typed effects and tests.
The current build adds procedural dice, mothership and outcome presentations.
There is no full official deck, official artwork, save/load, mid-match rejoin,
host migration, internet networking or new GameSettings UI.
