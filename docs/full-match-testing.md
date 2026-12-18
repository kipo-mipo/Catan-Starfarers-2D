# Full-match testing

From the repository root with the Windows MSVC build configured, run the complete suite with

```powershell
cmake --build build --config Debug -- /m:1 /nr:false
ctest --test-dir build -C Debug --output-on-failure
```

For a shorter iteration choose one command below. The labels overlap. The
endurance run is part of the default suite.

```powershell
ctest --test-dir build -C Debug -LE 'full-match|lan|sdl' --output-on-failure
ctest --test-dir build -C Debug -R '^FullMatch(Rotation|Victory|Authority|Endurance)$' -V
ctest --test-dir build -C Debug -L endurance -V
ctest --test-dir build -C Debug -L lan --output-on-failure
ctest --test-dir build -C Debug -L sdl --output-on-failure
ctest --test-dir build -C Debug -L full-match -V
ctest --test-dir build -C Debug -R '^LanMatchProtocolTests$' -V
```

## What each run covers

The table counts **completed turns before victory**. A win in the first
opportunity therefore has zero completed turns. Gameplay action counts
exclude setup and rejection probes. Each row starts from a fresh match.

| CTest scenario | Players | Target | Completed turns | Result | Transport |
|---|---:|---:|---|---|---|
| FullMatchRotation | 2–6, three seeds each | 25 | 6 each | Rotation only, 90 turns combined | Logic |
| FullMatchVictory | 2, 3, 4, 5, 6 | 7 | 2, 3, 4, 1, 3 respectively | Colony from 6 to 7 in 43, 54, 71, 59, 94 actions | Logic |
| FullMatchAuthority / Port | 5 | 5 | 0 | Pilot 1 buys a Spaceport from 4 to 5 with an open offer | Logic |
| FullMatchAuthority / Marker | 2 | 8 | 3 | Docking earns a marker from 6 to 8 | Logic |
| FullMatchAuthority / Fame | 6 | 5 | 0 | Pilot 1 earns the fourth fame piece from 4 to 5 during an encounter | Logic |
| FullMatchAuthority / Storm | 6 | 25 | 2 | Global equipment loss and movement replay only | Logic |
| FullMatchEndurance | 2 | 15 | 24 | Liberation from 14 to 15 during Flight on turn 25 | Logic |
| FullMatchLAN2 | 2 | 9 | 3 | Colony, 57 actions, revision 70 | Real Game peers on loopback |
| FullMatchLAN6 | 6 | 9 | 6 | Paid Spaceport, 135 actions, revision 166 | Real Game peers on loopback |
| LanMatchProtocolTests / skippedTurns | 2 | 9 | 3 | Winning snapshot after skipped actions | Scripted socket host and real client |

The normal-target run took 213 gameplay actions to reach revision 226,
with 14 discoveries, seven founded colonies, four stations and two liberations.
Its largest sampled public payload was 10,393 bytes, summing serialized
DRAFT, VIEW and TURN without framing or private HAND. An earlier exploratory
policy that kept revisiting nearby outposts finished 80 turns without winning.
The permanent test seeks new public outposts and requires victory. Neither
policy changes gameplay rules.

## Replaying a seed

```powershell
.\build\Debug\FullMatchTests.exe assets Rotation 6 73
.\build\Debug\FullMatchTests.exe assets Victory 3
.\build\Debug\FullMatchTests.exe assets Authority
.\build\Debug\FullMatchTests.exe assets Endurance
ctest --test-dir build -C Debug -R '^FullMatchLAN6$' -V
ctest --test-dir build -C Debug -R '^(MigrationTests|ReconnectTests|DirectLAN)$' --output-on-failure
Get-Content build/Testing/Temporary/LastTest.log
```

Use CTest for LAN runs so the working directory and host-only seed
environment match. The full-match tests use ports 45932, 45936 and 45942.
ReconnectTests uses 45981 and MigrationTests uses 45984.
Avoid a second simultaneous copy of the same test on those ports.
Reproduce with the same C++ standard library and board assets.

| Scenario | Public | Private | Discovery | Encounter |
|---|---:|---:|---:|---|
| Default, including LAN and skipped snapshots | 42 | 734 | 42 | Public XOR `0x454e4354` |
| Additional Rotation seeds | 73, 117 | 807, 851 | 73, 117 | Same formula |
| Fame | 42 | 734 | 42 | 1 |
| Storm | 20 | 734 | 42 | 0 |

The public seed shuffles seats and seeds separate Production and Flight
streams. The private reserve also supplies special-planet number discs.
The encounter stream drives the deck and combat. No test RNG is sent to peers.
Classic uses legal accelerated grants of two each of Ore, Fuel, Goods and Food,
three Carbon (two for six players), four Boosters, four Cannons and three
Freight Pods (one for Rotation seed 73). The 15 VP run uses those grants too.

The default limit is 512 accepted gameplay requests per match. Rotation and
Authority use up to six turns, Storm two and Victory 24. Endurance allows
1,800 actions and 80 turns. LAN games use the action limit and a 15-second
deadline per convergence wait. The driver checks elapsed time against 90
seconds at request boundaries. CTest gives each new test 180 seconds overall.

Read the first failed assertion and the scenario header. The trace identifies
the seeds, phase, step, pilots, outstanding decisions, revision, current attempt,
last acceptance, last rejection and up to 14 recent accepted wire requests.
Decode action numbers with `TurnAction` in `include/MatchTurnController.hpp`.
A pending discard, partner response, card or encounter choice belongs to its
own responder. Check the printed choices and Flight rejection reasons before
classifying a policy failure as a rules deadlock. A timeout alone cannot
establish that every legal continuation is blocked.

## Checks and regressions

- `FullMatchTestSupport.hpp` chooses setup sites and builds normal requests
  from public information and the acting player's hand. Route search follows
  public Flight edges. Only the host resolves hidden assignments.
  `FullMatchTests.cpp` commits through `MatchTurnController::applyDiscovery`.
  No simulated score, forced phase change or hand replacement drives play.
- After each logic commit, count each resource across supply, reserve and hands
  (20 per type for 2–4, 28 for 5–6). Check public hand sizes, transport IDs
  including retired pieces, physical stocks, permanent history and all five
  VP sources against the authoritative total. Check turn order, pilot handoffs,
  movement allowances, discovery interruptions and the 12-receipt bound.
- At decision and phase checkpoints, replay public snapshots from an earlier
  revision, validate discovery and movement, compare serialized state and
  install only the recipient hand. Probe illegal purchases, routes, founding,
  occupied docks, insufficient Pods, stale and repeated trades, repeated
  encounter decisions, card claims and post-win actions. Compare public
  and private data, reserve contents, token count, host random streams and
  future private draws on copies. Resume with the legal request during play.
- Companion suites cover partial and empty reserves, Spaceport departure
  obligations, marker transfer, both liberation types, card effects and
  encounter branches. The off-turn authority check evaluates earned scores
  under a different pilot opportunity. It does not simulate a new off-turn
  award rule.
- Static Storm at revision 72 used to invalidate an older arrival by applying
  today's lower Booster count. Historical validation now accounts for possible
  intervening losses, bounded by elapsed turns, equipment limits and the prior
  snapshot. The current Flight still needs exact moves. A forged excessive
  speed must fail.
- A late VIEW previously allowed TURN validation against the old discovery
  state. CSF23 now requires one matching VIEW before TURN and one TURN before
  HAND. The host send order is unchanged. The raw socket
  suite withholds HAND even at victory, skips negotiations through finalization,
  purchases, encounter decisions, movement, founding and card selection, and
  checks invalid ordering, replay, stale requests and delayed acknowledgments.
- The two SDL runs use real sockets and dummy video with software rendering.
  Each published position must converge on match identity, revision, public
  board, discovery, roster, scores, decisions, trade, encounter, winner and
  the correct private hand and draw. The last setup choice and automatic deal
  can arrive together. Most requests use the client's normal lobby API.
  Spaceport selection and purchase, results navigation and exit use SDL events.
  Reusing the frozen match topology and placement plan avoids repeated work
  during full snapshots. Launch-site lookup only visits sector neighbors.

## Inspecting the results

Run the two `FullMatchLAN` tests to refresh these local PNGs under `build/`.
The tests compare host and client result pixels, row data, totals and ranking.
The captures support a separate visual check of spacing and legibility.

| File | Check |
|---|---|
| `game-over-2.png` | Winner, target and two rows |
| `game-over-6.png` | Full 24-character winner name, tied standings, dark color chip |
| `game-over-breakdown.png` | Selection and all VP lines for another player |
| `game-over-resized.png` | 1024×768 window with 1280×720 content letterboxed |
| `game-over-board.png` | Public board, fog and read-only controls |

For manual acceptance, launch with F5 and F7. Repeat across separate PCs to
check actual LAN discovery, firewall behavior, latency, GPU rendering and DPI.
Only two and six seats have automated full SDL matches on one machine.

1. Join Classic, set distinct names and colors, choose a reachable target
   above starting VP and finish setup. Confirm each player's private hand.
2. Play several turns. Roll, resolve mandatory decisions, negotiate and
   finalize a trade, buy ships and Spaceports, explore, found a colony and
   station, claim a card, resolve encounters and liberate a special planet.
3. Compare winner, target, ordered standings and each breakdown. Check for
   stale input or waiting messages. Switch to **View Board**, pan, zoom,
   fit and inspect discoveries. Return to **Final Scores**.
4. Close the completed match and wait for the backup to release authority.
   Use **Auto Host / Join** and
   start again. Verify fresh setup, camera, activity and controls. Check
   **Quit** separately. The automated Quit check observes the loop exit
   flag and defers shutdown to fixture teardown.

Fixed seeds sample legal play and specific recovery paths. They cannot cover
every strategy, packet timing or hardware combination.

MigrationTests destroys a live host during placement, suspends a mobile host,
closes the next host during a seven, and stalls an old authority until it loses
its lease. It checks desktop preference, automatic routing, repeated takeovers,
private hands, the next roll, pending discards, skip and wait, return after
two missed handoffs and safe suspension after loss of the only backup.
DirectLAN also injects SDL background and foreground events at the host.
These loopback tests simulate suspension. Physical iOS checks are tracked
in [the device checklist](ios-build.md#physical-device-acceptance-record).

ReconnectTests disconnects both pilots in a six-seat game through a seven,
trade replies, production, Flight and the next swapped pilot opportunities.
DirectLAN feeds SDL mobile lifecycle events through setup and each new action
type reached by its seeded match. LanMatchProtocolTests checks impostors,
replayed proofs, duplicate sockets and stale pause generations. These are
loopback simulations. See the [iPhone checklist](ios-build.md) for hardware checks.
