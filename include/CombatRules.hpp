#pragma once
#include <random>
#include <vector>

enum class MovementBall { Black, Blue, Yellow, Red };
enum class MothershipBall { Black, Blue, YellowA, Red, YellowB };
struct MothershipResult
{
    MothershipBall first = MothershipBall::Black, second = MothershipBall::Blue;
    int baseSpeed = 3;
    bool encounter = true;
    bool operator==(const MothershipResult&) const = default;
};
MovementBall ballColor(MothershipBall);
int ballValue(MothershipBall);
const char* movementBallName(MovementBall);
const char* movementBallName(MothershipBall);
MothershipResult interpretPhysicalBalls(MothershipBall, MothershipBall);
MothershipResult interpretMovementBalls(MovementBall, MovementBall);
MothershipResult shakeMothership(std::mt19937&);
struct CombatRoll
{
    MothershipResult balls;
    int cannons = 0, scientist = 0;
    int strength() const { return ballValue(balls.first) + ballValue(balls.second) + cannons + scientist; }
    bool operator==(const CombatRoll&) const = default;
};
struct CombatResult
{
    int pilot = 0, adversary = 0;
    CombatRoll active, opposing;
    bool won() const { return active.strength() >= opposing.strength(); }
    bool operator==(const CombatResult&) const = default;
};
// Positive offsets mean left in the frozen circular order; negative mean right.
int encounterNeighbor(const std::vector<int>& order, int player, int offset);
CombatResult rollCombat(std::mt19937&, int pilot, int adversary,
    int cannons, int scientist, int opposingCannons, int opposingScientist);
