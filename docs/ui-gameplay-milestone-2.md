# Board controls, automatic Flight routes and turn flow

All participants need the CSF23 build. The board definition, editor and art assets are unchanged.

## Playing a turn

The roster shows player colors, victory points and hand sizes. Hover over a player for equipment and pieces. The strip below shows the current decision owner, phase, latest production total and available actions. **Fit Board** restores the fitted camera. Middle-drag to pan and use the wheel over the board to zoom. **Menu** contains Leave Lobby and Quit.

1. Choose a highlighted starting location. Check the preview and confirm beside the node. For a starting ship, choose a type first. Starting equipment appears as a centered choice.
2. Watch the host's production roll. Respond to a discard, theft or Galactic Relief prompt if required. Each decision appears only for its respondent. **Report** retains both dice and the production details.
3. Click cards in your hand to trade. Use **Build / Upgrade** for mothership equipment, ships or spaceports. Select a launch site or owned colony and confirm on the map. Choose **Finish Trade & Build** when ready.
4. The host shakes once if at least one participating pilot has a ship. Black triggers an encounter. Make the requested choices and review the outcomes as they appear. Inspect earned cards through **Friendship**.
5. Select an owned ship and choose a highlighted destination. Inspect the path and cost. Confirm next to the target. **Establish Colony** is a separate decision after arrival. Choose **Finish Flight** to pass early. [Milestone 4](ui-mobile-milestone-4.md) automates exhausted Flight.

Escape closes optional panels or cancels board selection. Closing an offer locally leaves the negotiation open. Mandatory prompts have no dismiss action. **History** has separate scrolling regions for recent private hand changes and public activity, including encounter effects.

## Input and layout

[MatchLayout](../include/MatchLayout.hpp) uses logical coordinates after SDL event conversion. The board spans the width between the player and phase rows and the hand. At 1280 by 720 its viewport is 1280 by 504. Specialist panels reuse a centered 352-unit content area. Their hit tests use the inverse translation. The compact layout scales below 1080 logical pixels wide or 720 high.

[Game](../src/Game.cpp) projects a legal selection through the same camera as the board. The button keeps a fixed logical size, stays inside the viewport and has a leader to the selected coordinate. A target outside the viewport has no active button. The input dispatcher isolates presentations, mandatory choices, optional panels, confirmations, HUD, hand and map gestures. Crossing surfaces, changing revision, losing focus or resizing cancels held input. Only the trade composer accepts edits from the hand while open.

## Finding a route and docking

[FlightRules](../src/FlightRules.cpp) expands ordinary adjacent nodes breadth first up to the current remaining speed. Sorted integer vertex coordinates break ties. Each visited node has one predecessor. An illegal stop can still be a valid intermediate node. The movement eligibility query covers ownership, opportunity, pending choices, prior movement, encounter restrictions and forced departures. The UI uses the public sector view and rebuilds reachable endpoints when the ship or authoritative revision changes.

[MatchFlight](../src/MatchFlight.cpp) validates the submitted path, including every edge and its cost. The host never replans a submitted route. Discovery can interrupt it, highlight the new sector and commit only the traveled prefix. Liberation follows that prefix. Choose another destination with the remaining allowance or stop at a legal point. A completed ordinary move uses that ship's opportunity.

A Trade Ship can target a discovered outpost if the existing station, cargo and Freight Pod requirements pass. The preview attaches the lowest legal slot. **Move & Dock** submits the slot and path together. The host rejects changed slots. Only completed arrival retires the ship and creates the station. All five slot positions and the founding record remain on the board. A card entitlement opens a separate mandatory prompt.

## One trade composer

Click to add cards, use minus or right-click to subtract, or clear both rows. The composer checks the proposed counts after each edit. **Trade with Supply** is primary for an eligible supply transaction. **Offer to Players** is available for permitted player terms, including terms at the supply rate. Insufficient supply leaves payment untouched. Broadcasting always takes a separate explicit choice. Pilot 2 can respond to Pilot 1 and can only trade with the supply during their own opportunity.

**Trade Offer** reopens an incoming broadcast. Respond, decline, counter, replace or withdraw as appropriate. The sender opens **Replies** to review counters and confirm one agreement. A counter remains a player proposal. No cards transfer on acceptance alone.

[quoteSupply](../src/TradeAndBuildRules.cpp) prices each type independently using the host's current Merchant abilities. Ordinary Goods cost two per group and other resources cost three. An available Goods special prices the first group at one and all later groups at two. Three Carbon plus two Goods therefore buy two Fuel at ordinary rates. One Carbon and two Ore cannot be pooled.

Every requested card consumes a credit. For each resource, the credits it generates must fit among requests for other types. This suffices because any two different source types together can satisfy all destination types. The host checks gross payment against the original hand and gross requests against the original stock before transferring either. A successful batch consumes one transaction and one revision.

## Host clock and client presentation

[LanLobby](../src/LanLobby.cpp) accepts elapsed seconds for tests and uses steady time in the no-argument update. The game supplies elapsed frame time. Each host tick queries the existing match controller for at most one mechanical transition. A roll or required shake runs after 0.25 seconds. A result-only continuation, forced combat or empty choice advances after 3.2 seconds. New match identities and revisions restart the timer. A winner or ended session stops progression. Genuine choices and finishing Trade & Build require player intent.

Automatic steps call the same transactional discovery-aware commit and broadcast as authorized requests. They consume no connection action ID. Clients cannot request a roll, shake or automatic encounter transition. The normal request path retains sender authentication, monotonic action IDs, match identity and expected revision.

[GameHUD](../src/GameHUD.cpp) observes committed snapshots. It keys presentation by match, turn and revision, with the shake and encounter record revisions identifying new outcomes. Cosmetic motion uses elapsed time and no gameplay RNG. Dice roll for 0.85 seconds and the complete presentation lasts 2.1 seconds. The shake lasts 2.4 seconds. Encounter results last 2.65 to 3.15 seconds. A duplicate snapshot leaves the clock alone. When updates arrive together, the latest relevant presentation replaces older ones. There is no animation acknowledgment. History is bounded to the latest 64 public entries and eight private changes. Reconnecting starts fresh local presentation state.

## CSF23 and verification

UDP discovery and TCP require the same magic. The typed supply action supports a single group using a pair of resource IDs or a batch using the marker pair `-2 -2` followed by five outgoing and five incoming counts in hand order. A batch carries no claimed rate or credit count. TURN's TX section now includes the current turn's receipt count and each batch's revision, player and gross bundles. Receivers reprice groups with historical card ownership, verify special use, validate pilot order and preserve receipt prefixes. Recovery checks reconcile payments with production, inventory, purchases and transfers. The recipient-specific HAND still commits with matching DRAFT, VIEW and TURN. Full private hands and unrevealed sectors remain private.

Run the Debug build and CTest from the project directory.

```powershell
cmake --build build --config Debug -- /m:1 /nr:false
ctest --test-dir build -C Debug --output-on-failure
git diff --check
```

SDL integration fixtures use dummy video and software rendering. Captures in `build` include `seeded-match.png`, its suffixed setup, Flight and presentation frames, `trade-stations-selection.png` and `trade-6-*.png`. Loopback runs use real sockets on one machine. Visible-window checks, physical LAN devices and mobile input remain outside this automated verification.
