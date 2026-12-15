#pragma once
#include "LanLobby.hpp"
#include "Button.hpp"
#include "BoardNodePicker.hpp"
#include "LocalActionContext.hpp"

class TurnPanel
{
public:
    void reset();
    void cancelPresses();
    LocalActionContext context(const LanLobby&) const;
    ResourceHand emphasizedResources(const LanLobby&) const;
    void update(const LanLobby&);
    void selectResource(const LanLobby&, int index, bool remove);
    bool drafting() const { return !cardsView_ && view_ == View::Trade && editingTrade_; }
    bool showingResponses(const LanLobby&) const;
    void handleEvent(const SDL_Event&, LanLobby&);
    void render(SDL_Renderer*, const LanLobby&) const;
    bool selectingSpaceports(const LanLobby&) const;
    bool selectingShips(const LanLobby&) const;
    bool selectingFlight(const LanLobby&) const;
    void handleBoardEvent(const SDL_Event&, const LanLobby&, const board::BoardTopology&, const BoardRenderer&, SDL_FRect);
    void renderConstructionSites(SDL_Renderer*, const LanLobby&, const BoardRenderer&, SDL_FRect) const;
private:
    friend struct GameBoardIntegrationTest;
    friend class Game;
    std::uint32_t selectedShip_ = 0, plannedShip_ = 0;
    std::uint64_t plannedRevision_ = 0;
    FlightRules::Routes routes_;
    std::optional<TradeStationDock> selectedDock_;
    ShipMoveRequest selectedMove() const;
    std::vector<board::VertexCoord> route_;
    std::optional<board::VertexCoord> pressedFlightNode_;
    std::optional<board::VertexCoord> selectedPosition_;
    std::uint64_t flightMatch_ = 0;
    int flightTurn_ = 0, flightPilot_ = 0;
    bool inFlight_ = false;
    Button reportButton_{{},"Report"};
    Button confirmMove_{{0, 598, 352, 29}, "Confirm Movement"};
    Button stop_{{0, 563, 229, 27}, "Stop Moving This Ship"};
    Button found_{{0, 598, 352, 29}, "Establish Colony"};
    bool cardsView_ = false, collectionView_ = true;
    int cardsScroll_ = 0;
    std::optional<FriendshipCardId> selectedCard_;
    std::optional<ResourceCard> selectedRelief_;
    std::vector<int> selectedHelping_;
    std::vector<Button> cardOptions_, reliefOptions_, helpingOptions_;
    Button cardsButton_{{0, 390, 174, 24}, "Friendship Cards"};
    Button collectionButton_{{176, 420, 176, 24}, "Card Abilities"};
    Button confirmCard_{{0, 606, 352, 27}, "Confirm Selected Card"};
    Button confirmRelief_{{0, 550, 352, 27}, "Confirm Resource"};
    Button declineRelief_{{0, 590, 352, 27}, "Decline Relief"};
    Button buyFame_{{0, 475, 352, 27}, "Buy Fame Piece - 1 Goods"};
    Button confirmHelping_{{0, 606, 352, 27}, "Confirm Helping Hand"};
    bool friendshipPanel(const LanLobby&) const;
    void updateFriendship(const LanLobby&);
    bool handleFriendship(const SDL_Event&, LanLobby&);
    void renderFriendship(SDL_Renderer*, const LanLobby&) const;
    std::vector<std::string> friendshipLines(const LanLobby&) const;
    const board::BoardTopology& topology(const LanLobby&) const;
    mutable std::optional<board::BoardTopology> topology_;
    mutable std::uint64_t topologyMatch_ = 0;
    std::string foundingRejection(const LanLobby&) const;
    std::string moveRejection(const LanLobby&) const;
    void updateFlight(const LanLobby&);
    void handleFlightBoardEvent(const SDL_Event&, const LanLobby&, const board::BoardTopology&, const BoardRenderer&, SDL_FRect);
    void renderRoute(SDL_Renderer*, const LanLobby&, const BoardRenderer&, SDL_FRect) const;
    void updateEncounter(const LanLobby&);
    bool handleEncounter(const SDL_Event&, LanLobby&);
    void renderEncounter(SDL_Renderer*, const LanLobby&) const;
    std::vector<Button> encounterOptions_, encounterMinus_, encounterPlus_;
    Button confirmEncounter_{{0, 606, 352, 27}, "Confirm Encounter Choice"};
    std::optional<int> encounterSelection_;
    ResourceHand encounterPayment_{};
    std::uint64_t encounterRevision_ = 0;
    ResourceHand discard_{};
    int reportScroll_ = 0;
    std::uint64_t revision_ = 0;
    Button action_{{0, 350, 352, 34}, "Finish Flight"};
    std::vector<Button> minus_, plus_, targets_;
    bool enabled_ = false;
    enum class View { None, Build, Ships, Report, Spaceports, Trade };
    View view_ = View::None;
    Button shipsButton_{{0,420,172,28},"Build Ship"};
    Button portsButton_{{180,420,172,28},"Upgrade Spaceport"};
    std::uint64_t displayedVersion_ = 0, localResponse_ = 0, reviewVersion_ = 0;
    int reviewing_ = 0;
    bool editingTrade_ = false;
    PlayerTradeTerms draftTerms_{};
    Button sendOffer_{{0, 605, 112, 29}, "Offer Trade"};
    Button editOffer_{{118, 605, 116, 29}, "Revise"};
    Button closeOffer_{{240, 605, 112, 29}, "Cancel Offer"};
    Button clearTrade_{{118, 605, 116, 29}, "Clear Selection"};
    std::vector<Button> responses_;
    void editTerms(const LanLobby&);
    void adjustQuantity(const LanLobby&, int index, bool give, bool remove);
    void updatePlayerTrade(const LanLobby&, const LocalActionContext&);
    bool handlePlayerTrade(const SDL_Event&, LanLobby&);
    void renderPlayerTrade(SDL_Renderer*, const LanLobby&) const;
    BoardNodePicker shipPicker_, portPicker_;
    Button buildPort_{{0, 601, 352, 28}, "Confirm Spaceport Upgrade"};
    std::string portRejection(const LanLobby&) const;
    ShipType shipType_ = ShipType::Colony;
    std::vector<Button> shipTypes_;
    Button build_{{0, 601, 352, 28}, "Confirm Build Ship"};
    std::string buildRejection(const LanLobby&) const;
    std::vector<Button> offers_, requests_, upgrades_;
    Button trade_{{194, 449, 158, 26}, "Trade with Supply"};
    std::optional<TurnRequest> feedbackRequest_;
    std::uint64_t feedbackRevision_ = 0;
    std::string feedback_;
    bool canTransact(const LanLobby&) const;
    bool canTrade(const LanLobby&) const;
    bool canBuy(const LanLobby&, ShipUpgrade) const;
    void submit(const TurnRequest&, LanLobby&);
    void renderTradeAndBuild(SDL_Renderer*, const LanLobby&) const;
    std::vector<std::string> reportLines(const LanLobby&) const;
};
