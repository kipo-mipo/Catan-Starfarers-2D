# Multiplayer turn flow

## CSF25

All peers need CSF25 for discovery and TCP. The earlier wire descriptions
below are historical. See [construction](ship-construction.md), [Flight](flight.md),
[encounters](encounters.md), [special planets](special-planets.md),
[Friendship Cards](friendship-cards.md) and [discovery](discovery.md).

The host sends a single revision across DRAFT, VIEW, TURN and HAND. TURN
includes the ordinary supply before reserve distribution, the actual awards,
the completion revision and public hand sizes at completion. The reader derives
entitlements from scores at the roll and checks that the available cards went
to the first recipients in order. It can therefore check the refill and the
next purchases even when a client missed the Production completion packet.
HAND carries the recipient's private hand, reserve draw and action acknowledgment. The deck and random streams are private to the host and its backup.

Clients require the matching public VIEW before validating TURN, even when
discovery has not changed. A late VIEW could previously bypass validation
against the staged TURN. A second TURN cannot replace a staged one. CSF25 preserves
that ordering, authenticated seat recovery and the pause generation on requests.
It adds host routing, authority leases and private checkpoints. Earlier builds cannot discover or join a CSF25 match.

## Connection recovery

The host keeps the original match, turn order, supply, hands, equipment, ships,
colonies, Friendship Cards, scores, discoveries and RNG streams in memory.
The roster shows online and offline seats. A closed socket or five seconds
without input triggers a pause during a live match. While paused the host
continues servicing TCP, rejects gameplay requests and stops automatic actions.
**Wait for Player** has no deadline. Reconnecting clears the corresponding
pause automatically. Multiple missing seats require separate decisions.
Confirmed **End Match** abandons the paused game for the connected lobby.

**Skip Player's Turn** authorizes passes for the current numbered turn. It
preserves both pilot slots and the normal victory checks. Ask again when
an absent player next serves as either pilot or owes an individual decision.
A reconnect immediately cancels future passes. Actions already committed stand.
There is no catch-up turn. Only the normal decision owner can act.

| Situation | Host behavior after a skip |
|---|---|
| Starting setup | Wait through all starting choices. Skipping is unavailable. |
| Production and passive benefits | Apply the existing roll, awards, shortages, reserve draws and card effects to all seats. |
| Seven | Sample the exact required discard uniformly from physical cards without replacement using the private reserve RNG. If Pilot 1 is absent, steal from the first nonempty opponent clockwise using ordinary random theft. |
| Optional Galactic Relief | Decline. |
| Negotiation | Decline new proposals and withdraw outstanding consent for offline responders. An offline pilot's open offer closes with their opportunity. Completed exchanges stand. |
| Trade and Build | Finish only the absent pilot's opportunity. Never purchase or build for them. |
| Flight | Keep the shared shake and any completed movements. Finish only when the ordinary Flight validator allows it. |
| Encounters, Friendship Cards and forced movement | Run existing mechanical transitions. Pause for genuine choices, card claims or mandatory movement without a safe pass. |

The controls take no target, resource or card selection from the host.
The server stages random discards with the same atomic inventory transaction
as normal play. The UI shows public counts and the local player's own hand.

### Identity and recovery protocol

Each new seat receives a 256-bit random key in a private SEAT message. A
client proves receipt before joining the roster. Before match start an empty
slot is reusable and assignment replaces its key. After start, fresh JOIN
requests cannot claim seats. A playing host also has a private seat key.

Party Mode uses the same CSF25 messages. A zero host ID in ROUTE marks a
seatless display. Only authenticated player IDs 1–6 appear in the roster,
presence masks, recovery seats and turn order. Controllers learn their role
from ROUTE on both join and resume. A display has no seat key and never
resumes as a player. On backup promotion the new host advertises its own
positive seat ID and everyone returns to the full interface. Use matching
builds for Party Mode because older CSF25 clients reject host ID zero.

RESUME supplies a seat number and fresh nonce. CHALLENGE adds a fresh host
nonce. Both sides authenticate the nonce pair with HMAC-SHA256 using different
role prefixes. PROOF succeeds only for an unoccupied seat with the matching
key. Neither name nor IP grants access. The seat's last processed action ID
survives the socket. PRESENCE carries the offline mask, pause owner, wait
status and pause generation. Setup and turn requests include that generation
after the action ID, so crossing a pause invalidates queued input even at
an unchanged gameplay revision. A rejoin finishes after the full snapshot
and PRESENCE. No pending request is replayed.

Clients retry after 1.5 seconds without entering a
new election. Windows Credential Manager and the Apple Keychain retain one
last ticket for the normal game. Isolated test ports, failed credential writes
and other platforms use memory only. Other desktop POSIX builds use OpenSSL
libcrypto. Initial key delivery and gameplay use ordinary unencrypted TCP.
Use a trusted private network.

## Automatic host migration

Migration covers started matches, including placement and results. The
pre-game lobby still uses the initial election. Player IDs and turn order
stay fixed. PROOF includes the client's device class and reserved TCP port.
The host chooses a desktop before a mobile device, breaking ties by seat
number. ROUTE carries the match ID, authority generation, host and backup
seats and backup endpoint. Only the host listens. Players save the original
and successor endpoints with their ticket. A device that missed a handoff
can locate the same match via a recovery-only Bonjour listing or UDP
FIND/FOUND. Recovery offers cannot win a new lobby election and the normal
mutual proof is still required.

### What makes an action final

The host validates a proposed action on a copy, including draws and other
random effects. With a designated backup the host allows one proposal at
a time. It sends CHECK only on that backup's authenticated stream. The
backup verifies an HMAC over the payload using its seat key and checks
the match, generation, sequence, board progression, inventories and RNG
state. It stores the checkpoint separately from its normal player view and
replies STORED. Storage is the commit point. The host publishes the action
only after that reply. A crash between storage and publication can leave
the last action visible for the first time on recovery. No client resubmits it.

The first checkpoint includes the full hidden setup. Checkpoints carry the
draft and turn, discoveries, hands and reserve receipts, remaining supply,
encounter piles and current card, random engines, seat credentials, action
counters, pause state and passes. The board, settings and roster are already
frozen on the same stream. Checkpoints live in memory. Only the ordinary
recipient-specific state is available to the backup's UI. Both authority
devices must be trusted. A modified game or a packet capture on the LAN
can read private data.

### Why only one device can take over

The host sends a PULSE about every 750 ms. A matching GRANT renews its
3.5-second lease measured from the send time. A late grant cannot revive
expired authority. On link loss the host closes its listener and rejoins
with its own ticket. The backup waits until the host stream is lost and
at least five seconds have passed since the last pulse or checkpoint.
It requires a valid checkpoint at least as recent as its public view
before listening. This assumes functioning monotonic clocks and cooperative
processes. Devices never compare wall clocks.

The successor increments the authority and input generations, marks other
seats disconnected, restores their last confirmed state and runs the ordinary
pause rules. Reconnecting players keep their seat keys. The successor
selects a new backup as players return. A mobile backup can hand off to a
returning desktop. REVOKE requires an explicit YIELD before replacement or
match reset. A departing or backgrounded client also relinquishes backup
authority when it can deliver YIELD. With no available backup, play can
continue under the ordinary wait/skip rules with one copy.

A lost link cannot tell the host which side of a partition survived. It cannot
safely choose another successor on silence. If the designated backup also
dies, never gets a usable checkpoint, or cannot listen, other devices wait
for recovery. No ordinary replica, saved ticket or new lobby can reconstruct
that authority. Ending a match requires the current host and release of any
active backup. Quitting alone can transfer hosting.

## Game Over

`MatchTurnController::winner` decides when play ends, including an encounter
award or a victory before the other pilot can act. A winning purchase cancels
an open negotiation. Clients wait for the matching private HAND before
showing the results. A local request or an unrelated update cannot declare
a winner. The observer announces victory once for the committed revision.

The standings put the authoritative winner first, then sort by descending VP
with the original shuffled seat order breaking display ties. Select a name to
inspect colonies (1 each), Spaceports (2 each), friendship markers (2 each),
liberations (1 each) and fame (one point per pair of medal pieces). Stations
and cards have no direct VP line. Scores are derived from the frozen position.

**View Board** opens a read-only view. Middle drag, wheel, **Fit Board** and
special-planet hover remain available. **Final Scores** restores the selected
breakdown. A client leaving the standings can still return until the host
closes the session.
The next match ID starts with fresh panels, history and camera. **Quit** exits.
See the [test guide](full-match-testing.md) for integration coverage.

## Match ownership and pilots

`MatchTurnController` is SDL-independent. `StartingColonyDraft` retains the single
committed board, public player records, and private hands after setup. The host
initializes the turn controller once when setup finishes; inventories are not
recreated. A validated action commits its scratch turn, match, and resource
inventory together and advances the existing authoritative revision.

The circular seating order is the original draft order, using explicit roster
IDs. With 2-4 players there is one pilot. With 5-6 players Pilot 2 is three seats
after Pilot 1. Both pilots receive normal reserve entitlements. Trade & Build
runs Pilot 1 then Pilot 2, followed by Flight for Pilot 1 then Pilot 2. Both pilot
positions advance one seat after Flight. Each exhausted opportunity ends
automatically in its own host tick. Optional movement and founding retain
the explicit pass action. See [Flight](flight.md). `TradingPermission::SupplyOnly` records
Pilot 2's restriction. Both pilots may trade with supply and buy upgrades during
their own opportunity.

## Player trading

Pilot 1 clicks cards in their hand to compose one public offer during
Trade & Build. Each side contributes a different nonempty bundle. Every
opponent, including Pilot 2, gets a separate response. The offer stays open
even if everyone declines. No other pair may initiate a negotiation. Pilot 2
can only use the supply during their own Trade & Build opportunity.

The host checks the initiating hand on proposal and revision. Accepting
checks the responding hand against the original request. A counter checks
only what its author promises to give, even if they cannot afford the original.
The host never sends private affordability or automatic declines. Declines
and withdrawals change one response. The author can replace a counter or
withdraw an agreement. Revising the original resets everyone to Waiting.

Acceptance and counters transfer nothing. Only the initiator can choose one
accepted response or reviewed counter. The host rechecks both hands, commits
both transfers and public sizes together, records one receipt and closes
the entire negotiation. Other hands, supply, reserve and RNG stay unchanged.
Purchases, supply trades and eligible card abilities can still occur during
negotiation. If the payment is no longer available, revise, cancel or regain
the cards. Finishing the opportunity, victory or ending the match clears
the offer. [HUD controls](ui-art-milestone-1.md#resource-cards-and-trading)
include local dismissal and reopening.

### CSF25 messages and validation

UDP discovery and TCP use CSF25. TURN_ACTION retains the match ID, expected
global revision, increasing per-seat action ID and pause generation. The host derives
the sender from the socket. A response must name that sender. Finalization
must come from the initiator and name a different, eligible responder.

| Action | Additional payload, in order |
|---|---|
| ProposePlayerTrade (18) | Both bundles |
| AcceptPlayerTrade (19), RejectPlayerTrade (20) | Offer ID, terms version, responder ID, response version |
| CounterPlayerTrade (21) | Offer ID, terms version, responder ID, response version, both bundles |
| RevisePlayerTrade (22) | Offer ID, terms version, both bundles |
| WithdrawPlayerTrade (23), FinalizePlayerTrade (25) | Offer ID, terms version, responder ID, response version |
| CancelPlayerTrade (24) | Offer ID, terms version |

Each bundle lists Ore, Fuel, Carbon, Food and Goods. The initiator's payment
comes first, even on a counter. The sum for each type across both sides
cannot exceed 20 cards for 2–4 players or 28 for 5–6.

The proposal revision is the stable offer ID. The terms version is the
proposal or last revision of the original. A pending offer contains those
two revisions, initiating roster ID, both bundles, a count and exactly one
row per other roster ID (1–5 rows). Each row carries a roster ID, response
revision and status. Waiting (0) uses the terms version. Accepted (1),
Countered (2), Declined (3) and Withdrawn (4) use distinct later revisions.
Only Countered appends two bundles. Responses never alter the terms version
or a different row. Finalization matches all four identifiers, so an old
confirmation cannot execute a replacement counter.

The reader rejects extra or missing rows, duplicate IDs, invalid status,
quantities, participants, phase, pilot and revision conflicts. It checks
the minimum actions required for observed changes and rejects rewritten
rows at the same revision. Global stale-request checks still apply when
two peers respond together. After the matching rejection, review the
latest snapshot and retry. There is no automatic resubmission.

TURN appends a TRADES section with cumulative and current-turn action counts,
a lifetime completion count, this turn's per-partner sent/received totals,
up to twelve completed agreements, one optional open negotiation and the
last explicit cancellation marker. Each receipt contains the turn, participating
IDs, public sizes before the deal, agreed terms, decision, offer ID,
terms version, selected response version and finalization revision.
The totals mirror Pilot 1's transfers, so a card given by one side is always
received by the other. The reader checks the retained history against the
roster, pilot order, revision boundaries and totals. Overlapping receipts
must match previous snapshots exactly. Older exchanges beyond this window
are checked in aggregate within the turn. Clients cannot audit an opponent’s
private affordability or reconstruct every event after a long gap.

DRAFT, VIEW, TURN and the recipient's HAND commit together. HAND ends with
the last action ID processed for this connection. An unrelated revision
cannot release a pending button. A matching rejection also ends the wait.
The client verifies exact local payments when replaying retained deals and
uses net transfers across larger gaps. When a new promise arrives at its own
revision, the recipient also verifies their own payment against HAND.
Only the recipient sees private draws in the player view. The recovery checkpoint also preserves the draws.

## Production and inventory

The pure `calculateProduction` operation checks each resolved planet's physical
hex against its owning system's three topology slots, then visits the hex's six
stable vertex coordinates. Occupied vertices earn one card each, for both
colonies and spaceports. A physical planet is visited only once. Dual-number
discs match either value; ice/pirate discs never produce. Rendering/reveal flags
are irrelevant. The resolved setup remains unchanged.

All claims are calculated first. If an ordinary resource pile cannot satisfy
every claim, all claims for that resource are withheld and reported as a
shortage. Other resource types still produce.

`HostResourceReserve` owns the ordinary supply as well as the private reserve.
There are 20 cards per type for 2-4 players and 28 for 5-6 players. Initial
reserves contain 8 or 12 of each, respectively. Configured starting grants come
from the ordinary supply; the existing three-card starting draws come from the
reserve. An unaffordable configuration is rejected before setup begins, with an
instruction to reduce starting resources. Settings ranges are unchanged.

**House rule for shortages.** When a draw needs another card and the reserve
is empty, take up to 8 cards of each type for 2-4 players or 10 for 5-6.
For each pile take the smaller of that limit and the available supply.
Shuffle these cards with the host's existing private RNG. If both sources
are empty, the remaining requests receive zero. Finish Production normally.
A later draw retries with any returned cards. There is no outstanding debt.

The **Report** tab shows awarded and requested counts separately. Planet
shortages are still reported by resource. The initial deal still requires
three cards per player. Reserve number discs follow their own rules.

Normal reserve entitlement uses total VP at the roll. Below 8 gets
two cards, 8-9 gets one, and 10+ gets none. Extending the two-card bracket below
four VP is the explicitly requested Custom Rounds house rule.

## Seven

1. No planet production. Every player holding more than seven cards selects
   half their hand, rounded down, to return to supply. Only total discard counts
   appear in the public report; discard selections are not broadcast.
2. After all discards, Pilot 1 chooses a nonempty opponent hand. The host picks
   a uniformly random card, transferring it privately. If all opponents are
   empty, the report explicitly records that stealing was skipped.
3. Opponents receive one reserve card each in circular order after Pilot 1.
4. Pilot 1 receives their normal entitlement, then Pilot 2 if applicable. Pilot
   2's seven bonus and normal entitlement are separate effects.
5. Production completes and Trade & Build becomes available.

Pending discards, theft and Galactic Relief cannot be bypassed by the
phase buttons or supply/purchase actions.

## Randomness and CSF12

The persistent public dice generator is seeded with `publicSeed ^ 0x44494345`.
It generates two independent values in 1-6 and does not affect sector generation
or draft-order randomness. The private reserve RNG handles shuffling and theft;
it is separately seeded and never serialized. Fixing the public/private seeds
reproduces their respective streams in the same supported build environment.

Ship construction bumps discovery and TCP messages from CSF11 to **CSF12**.
Public ship records now carry construction metadata and next-ID allocation;
ready-state ships, public hand counts and revisions may evolve. Turn actions
have this bounded structure:

```
CSF12 TURN_ACTION matchId revision actionId action target ore fuel carbon food goods offered requested upgrade shipType launchX launchY
```

Actions retain values 0 Roll, 1 Discard, 2 Steal, 3 Finish Trade & Build, 4 Skip
Flight; 5 Trade With Supply, 6 Buy Mothership Upgrade and 7 Build Ship are appended.
`TurnRequest` uses optional typed `SupplyTrade`, `ShipUpgrade` and `ShipBuildRequest` choices.
Offered/requested fields are resource enum values 0-4 only for action 5;
upgrade is 0 Booster, 1 Freight Pod, 2 Cannon only for action 6. Unused choices
must be -1. Quantities and prices are derived by the host, never supplied by
clients. `readTurnRequest` and `turnRequestRejection` centralize shape checks.
Ship type is 0 Colony or 1 Trade only for action 7; other actions use -1 and
zero coordinates. See [ship construction](ship-construction.md) for stock,
geometry, ID allocation and snapshot history details.
Malformed packets follow the existing connection cleanup policy; well-formed
but illegal requests receive a bounded `REJECT` response without changing revision.
The target is nonzero only for stealing; resource fields are nonzero only for
discarding. There are no client-supplied dice fields. Socket identity determines
the sender. Duplicate action IDs, stale revisions, old matches, wrong actors,
invalid choices and malformed packets are rejected.

Every CSF25 ready-state snapshot is sent as `DRAFT`, `VIEW`, `TURN`, then recipient-specific
`HAND`, all for one match/revision. `TURN` contains bounded public phase, pilot
stage, dice, supply, discard progress and report fields in frozen roster order;
pilot IDs and VP are derived from the immutable roster and public pieces/fame.
The client stages the public snapshots until its matching hand arrives,
then exposes all four together. Full snapshots recover skipped intermediate
actions/turns. Equal revisions cannot rewrite accepted state or hands. Public
claims are cross-checked against board geometry. No snapshot includes the deck,
private RNG, opponent hands, or reserve/theft card identities.

Supply counts are public as requested. Their changes can allow players to infer
some hidden resource information; this is inherent in publishing exact counts.

## Interface and scope

The host rolls production and performs required shakes once per phase.
It advances mechanical encounter steps without waiting for client animations.
Players explicitly finish each opportunity. Mandatory local choices appear in
the center. The HUD provides **Report**, **Friendship**, **History**, **Fit Board**
and **Menu**. Use **Build / Upgrade** for construction and equipment, and click
resource cards to compose either kind of exchange. See [milestone 2](ui-gameplay-milestone-2.md).

Rejoining replaces the client replica and clears pending input. The host keeps
the turn, reserve and private hands. See [connection recovery](#connection-recovery).

## Supply trading and paid upgrades

Rules were checked against the included 2019 rulebook, pages 5-6, and the 5-6
player extension's Trade & Build section. `TradeAndBuildRules` provides shared,
SDL-independent validation, names, exchange rates and upgrade costs:

| Action | Payment | Result / cap |
|---|---|---|
| Ordinary exchange | 3 identical Ore, Fuel, Carbon or Food | 1 different resource |
| Goods exchange | 2 Goods | 1 other resource |
| Booster | 2 Fuel | +1 Booster, maximum 6 |
| Cannon | 2 Carbon | +1 Cannon, maximum 6 |
| Freight Pod | 2 Ore | +1 Freight Pod, maximum 5 |

The controller authorizes the current decision player in Trade & Build, applies
shared rule validation, and changes the existing `StartingColonyDraft` private
hand/public equipment plus `HostResourceReserve` ordinary supply on temporary
copies. Only a fully accepted action commits, with exactly one revision increment.
Rejected actions change neither public state, private hand, supply, reserve nor
RNG. Successful actions leave the pilot, phase, dice and production report intact.
There is no artificial per-opportunity transaction limit.

Paid equipment adds to configured equipment and the frozen free starting bonus;
it never consumes the starting bonus pool, changes ships, or awards VP. Payments
return to ordinary supply. Exchanges withdraw only from ordinary supply and
never draw/refill/shuffle the reserve. Per-type inventory remains 20 cards in
2-4 player matches and 28 in 5-6 player matches across supply, reserve and hands.

**TODO:** specify any finite communal equipment inventory and expansion-specific
quantities before adding it. Only existing per-player caps apply now.

## Snapshot progression

The TX section tracks paid transactions for the match and current turn.
Each supply batch counts once and has one receipt in the current turn, with
its revision, pilot and gross outgoing and incoming counts. Receivers recheck
each group at the historical Merchant rate, consume the special Goods entitlement
once and reconcile net supply changes with payments. Each revision carries
at most one batch. The next turn clears the receipts.
The TRADES counters separately account for every negotiation decision, including
each finalization once. Only finalizations contribute to the completed trade
count. The current-turn counters reset at the next roll opportunity.
Direct transfers conserve cards and have no per-turn cap. The physical inventory
bound applies to paid transactions, with discounted Goods handled separately. The reader
validates these bounds, turn/phase opportunities, counter relationships and paid equipment
against the number of accepted transactions. Public supply plus all public hand
sizes cannot exceed the physical inventory; each received private card count
plus its ordinary supply pile cannot exceed the per-type physical total.
The existing 20,000,000 revision
transport ceiling is enforced on host commits as well; overflow cannot wrap it.

`extends` preserves production history while allowing supply changes alongside
new transactions. With completed production in the same turn, it also validates
exact revision progress, total hand reduction (0–2 per supply group,
2 per upgrade, 4 per ship and 5 per Spaceport), equal supply growth and each
pilot’s costs after accounting for transfers and Friendship Card effects. Purchased equipment
cannot regress. Existing ship identities, starting choices, fame, dice
and production awards remain frozen. Positions change only through validated
Flight records (see `flight.md`). New ships require validated construction
records and transaction counts. Complete snapshots may skip intermediate transactions or
entire turns, without requiring the client to reconstruct opponents' private
hands or historical affordability. Affordability remains a host responsibility.

`DRAFT`/`VIEW`/`TURN`/owner-only `HAND` still commit together on clients. Neither an
updated supply nor purchased equipment becomes visible with an outdated hand.
Connection identity, match identity, expected revision and monotonic action IDs
retain their existing authorization/replay checks. Pending client requests block
repeat submissions until accepted or rejected.

## Verification

Run from the project directory:

```
cmake --build build --config Debug -- /m:1 /nr:false
ctest --test-dir build -C Debug --output-on-failure
```

`PlayerTradeTests` covers two through six players, consent, revision changes,
rejections, winning and ordinary purchases during negotiation, direct card
conservation and recovery across more trades than the receipt window holds.
`LanLobbyTests` synchronizes Pilot 1 and Pilot 2 trades alongside four declines.
`LanMatchProtocolTests` checks raw sender identity, stale responses, replay,
pending acknowledgments and skipped deals. `GameBoardIntegrationTests` uses
two headless Game instances to exchange two Ore for one Fuel, buy a booster,
counter, cancel and continue into construction and Flight.

`BroadcastLAN4` exercises two acceptances and a decline for two Ore against
one Carbon. `BroadcastLAN6` adds a counter, a waiting player, compact rendering,
two requests racing at one revision, rejection recovery, revised terms,
a counter to an unaffordable offer, withdrawal and a mixed supply batch
committed by Pilot 2 across all six peers.
Both use real loopback sockets and SDL mouse events.

For a manual check, launch matching CSF25 builds with F5 and F7. Complete setup,
then click a resource and send an affordable offer. Check the reversed
perspective on the receiving screen. Accept and verify both hands stay unchanged until the active
player finalizes. Repeat with a counteroffer, then with an ignored offer and
**Finish Trade & Build**. In a five- or six-player game, ask Pilot 2 to accept
during Pilot 1's opportunity, then verify only the supply is available for
trading on Pilot 2's own opportunity.

### Earlier supply-trading milestone

`MatchTurnTests` adds every exchange rate, repeated mixed transactions, all costs
and caps, free-bonus/VP preservation, wrong actors/phases, malformed choices,
atomic failures, empty supply, reserve preservation, physical conservation and
complete snapshot/counter checks. Existing production, seven and setup coverage
remains. `LanLobbyTests` exercises transactions during both six-player pilots'
opportunities and compares public state and recipient-only private hands.
`LanMatchProtocolTests` exercises raw client trades/purchases, stale and replayed
purchases, malformed payloads and staged snapshot recovery. `GameBoardIntegrationTests`
uses two actual headless SDL Game objects to select/confirm trades, buy upgrades,
check disabled controls, preserve reports, cancel held presses on focus/resize,
and keep panel scrolling separate from board zoom. The three networking/SDL
fixtures use a fixed private seed under CTest for reproducibility.

Verified on 2026-10-18 with MSVC Debug: the complete build succeeded and all
14 CTest suites passed (80.46 seconds). After the final physical-inventory
snapshot checks, the build succeeded again and all four affected suites
(MatchTurnTests, LanMatchProtocolTests, GameBoardIntegrationTests, LanLobbyTests)
passed (58.87 seconds). `git diff --check` passed. Supply and upgrade screenshots
from the headless SDL tests were visually inspected. One intermediate rebuild
hit a Windows executable lock while LanLobbyTests was still running; rebuilding
after the test exited succeeded.

Automated runs use dummy SDL windows and loopback networking. Live F5/F7 and
multi-computer acceptance remain manual checks. Development shortcuts, planetary
systems/discs, board data and editor code are unchanged.

## Files changed for supply trading and paid upgrades

- Added `include/TradeAndBuildRules.hpp` and `src/TradeAndBuildRules.cpp`.
- Updated `include/MatchTurnController.hpp`, `src/MatchTurnController.cpp`,
  `include/StartingColonyDraft.hpp`, and `src/StartingColonyDraft.cpp` for typed
  transactions and evolving public equipment/snapshot validation.
- Updated `include/LanLobby.hpp` and `src/LanLobby.cpp` for CSF12 request transport.
- Updated `include/TurnPanel.hpp` and `src/TurnPanel.cpp` for tabs and feedback.
- Extended `tests/MatchTurnTests.cpp`, `tests/LanLobbyTests.cpp`,
  `tests/LanMatchProtocolTests.cpp`, and `tests/GameBoardIntegrationTests.cpp`.
- Updated `CMakeLists.txt`, `README.md`, and this document.
