#pragma once
#include "LanLobby.hpp"
#include "Button.hpp"
#include "BoardNodePicker.hpp"
#include "LocalActionContext.hpp"

class TurnPanel
{
public:
    void reset();
    void update(const LanLobby&);
    void handleEvent(const SDL_Event&, LanLobby&);
    void render(SDL_Renderer*, const LanLobby&) const;
    bool selectingSpaceports(const LanLobby&) const;
    bool selectingShips(const LanLobby&) const;
    bool selectingFlight(const LanLobby&) const;
    void handleBoardEvent(const SDL_Event&, const LanLobby&, const board::BoardTopology&, const BoardRenderer&, SDL_FRect);
    void renderConstructionSites(SDL_Renderer*, const LanLobby&, const BoardRenderer&, SDL_FRect) const;
private:
    friend struct GameBoardIntegrationTest;
    std::uint32_t selectedShip_ = 0, stationFeedback_ = 0;
    std::optional<board::VertexCoord> inspectedOutpost_;
    std::optional<TradeStationDock> selectedDock_;
    std::vector<Button> docks_;
    ShipMoveRequest selectedMove() const;
    std::vector<board::VertexCoord> route_;
    std::optional<board::VertexCoord> pressedFlightNode_;
    std::optional<board::VertexCoord> selectedPosition_;
    std::uint64_t flightMatch_ = 0;
    int flightTurn_ = 0, flightPilot_ = 0;
    bool inFlight_ = false;
    bool flightReport_ = false;
    Button reportButton_{{350, 389, 130, 24}, "Production"};
    Button undo_{{80, 563, 125, 27}, "Undo Step"};
    Button clear_{{215, 563, 125, 27}, "Clear Route"};
    Button deselect_{{350, 563, 130, 27}, "Change Ship"};
    Button confirmMove_{{80, 598, 400, 29}, "Confirm Movement"};
    Button stop_{{80, 563, 260, 27}, "Stop Moving This Ship"};
    Button found_{{80, 598, 400, 29}, "Establish Colony"};
    bool cardsView_ = false, collectionView_ = true;
    int cardsScroll_ = 0;
    std::optional<FriendshipCardId> selectedCard_;
    std::optional<ResourceCard> selectedRelief_;
    std::vector<int> selectedHelping_;
    std::vector<Button> cardOptions_, reliefOptions_, helpingOptions_;
    Button cardsButton_{{300,33,180,24}, "Friendship Cards"};
    Button collectionButton_{{280,420,200,24}, "Card Abilities"};
    Button confirmCard_{{80,606,400,27}, "Confirm Selected Card"};
    Button confirmRelief_{{80,550,400,27}, "Confirm Resource"};
    Button declineRelief_{{80,590,400,27}, "Decline Relief"};
    Button buyFame_{{80,475,400,27}, "Buy Fame Piece - 1 Goods"};
    Button confirmHelping_{{80,606,400,27}, "Confirm Helping Hand"};
    bool friendshipPanel(const LanLobby&) const;
    void updateFriendship(const LanLobby&);
    bool handleFriendship(const SDL_Event&, LanLobby&);
    void renderFriendship(SDL_Renderer*, const LanLobby&) const;
    std::vector<std::string> friendshipLines(const LanLobby&) const;
    LocalActionContext context(const LanLobby&) const;
    const board::BoardTopology& topology(const LanLobby&) const;
    mutable std::optional<board::BoardTopology> topology_;
    mutable std::uint64_t topologyMatch_ = 0;
    std::string foundingRejection(const LanLobby&) const;
    std::string moveRejection(const LanLobby&) const;
    void updateFlight(const LanLobby&);
    void handleFlightBoardEvent(const SDL_Event&, const LanLobby&, const board::BoardTopology&, const BoardRenderer&, SDL_FRect);
    void renderFlight(SDL_Renderer*, const LanLobby&) const;
    void renderRoute(SDL_Renderer*, const LanLobby&, const BoardRenderer&, SDL_FRect) const;
    void updateEncounter(const LanLobby&);
    bool handleEncounter(const SDL_Event&, LanLobby&);
    void renderEncounter(SDL_Renderer*, const LanLobby&) const;
    std::vector<Button> encounterOptions_, encounterMinus_, encounterPlus_;
    Button confirmEncounter_{{80,606,400,27}, "Confirm Encounter Choice"};
    std::optional<int> encounterSelection_;
    ResourceHand encounterPayment_{};
    std::uint64_t encounterRevision_ = 0;
    ResourceHand discard_{};
    int reportScroll_ = 0;
    std::uint64_t revision_ = 0;
    Button action_{{80, 350, 400, 34}, "Roll Dice"};
    std::vector<Button> minus_, plus_, targets_;
    bool enabled_ = false;
    int tradeView_ = 0; // Supply, upgrades, ships, production report, Spaceports, Players.
    static constexpr int playersTab = 5;
    int partner_ = 0;
    std::uint64_t displayedVersion_ = 0;
    bool editingTrade_ = false;
    PlayerTradeTerms draftTerms_{};
    Button nextPartner_{{350, 450, 130, 24}, "Change"};
    Button sendOffer_{{80, 605, 152, 27}, "Send Offer"};
    Button editOffer_{{238, 605, 130, 27}, "Revise"};
    Button closeOffer_{{374, 605, 106, 27}, "Cancel"};
    std::vector<Button> amounts_;
    void updatePlayerTrade(const LanLobby&, const LocalActionContext&);
    bool handlePlayerTrade(const SDL_Event&, LanLobby&);
    void renderPlayerTrade(SDL_Renderer*, const LanLobby&) const;
    BoardNodePicker shipPicker_, portPicker_;
    Button buildPort_{{80, 601, 400, 28}, "Confirm Spaceport Upgrade"};
    std::string portRejection(const LanLobby&) const;
    ShipType shipType_ = ShipType::Colony;
    std::vector<Button> shipTypes_;
    Button build_{{80, 601, 400, 28}, "Confirm Build Ship"};
    std::string buildRejection(const LanLobby&) const;
    ResourceCard offered_ = ResourceCard::Ore, requested_ = ResourceCard::Food;
    std::vector<Button> tabs_, offers_, requests_, upgrades_;
    Button trade_{{80, 595, 400, 30}, "Confirm Trade"};
    std::optional<TurnRequest> feedbackRequest_;
    std::uint64_t feedbackRevision_ = 0;
    std::string feedback_;
    bool canTransact(const LanLobby&) const;
    bool canTrade(const LanLobby&) const;
    bool canBuy(const LanLobby&, ShipUpgrade) const;
    void submit(const TurnRequest&, LanLobby&);
    void cancelPresses();
    void renderTradeAndBuild(SDL_Renderer*, const LanLobby&) const;
    std::vector<std::string> reportLines(const LanLobby&) const;
};
