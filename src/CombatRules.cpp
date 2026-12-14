#include "CombatRules.hpp"
#include <algorithm>
#include <stdexcept>

MovementBall ballColor(MothershipBall ball)
{
    const int id = static_cast<int>(ball);
    if (id < 0 || id > 4) throw std::invalid_argument("Unknown physical ball.");
    return id == 4 ? MovementBall::Yellow : static_cast<MovementBall>(id);
}
int ballValue(MothershipBall ball) { return static_cast<int>(ballColor(ball)); }
const char* movementBallName(MovementBall ball)
{
    constexpr const char* names[]{"Black", "Blue", "Yellow", "Red"};
    const int id = static_cast<int>(ball);
    return id >= 0 && id < 4 ? names[id] : "Invalid";
}
const char* movementBallName(MothershipBall ball) { return movementBallName(ballColor(ball)); }
MothershipResult interpretPhysicalBalls(MothershipBall a, MothershipBall b)
{
    const int sum = ballValue(a) + ballValue(b);
    if (a == b) throw std::invalid_argument("A physical ball cannot appear twice.");
    const bool black = a == MothershipBall::Black || b == MothershipBall::Black;
    return {a, b, black ? 3 : sum, black};
}
MothershipResult interpretMovementBalls(MovementBall a, MovementBall b)
{
    if (static_cast<int>(a) < 0 || static_cast<int>(a) > 3 || static_cast<int>(b) < 0 || static_cast<int>(b) > 3)
        throw std::invalid_argument("Unknown color.");
    return interpretPhysicalBalls(static_cast<MothershipBall>(a), a == MovementBall::Yellow && a == b
        ? MothershipBall::YellowB : static_cast<MothershipBall>(b));
}
MothershipResult shakeMothership(std::mt19937& random)
{
    const int first = std::uniform_int_distribution<int>(0, 4)(random);
    int second = std::uniform_int_distribution<int>(0, 3)(random);
    if (second >= first) ++second;
    return interpretPhysicalBalls(static_cast<MothershipBall>(first), static_cast<MothershipBall>(second));
}
int encounterNeighbor(const std::vector<int>& order, int player, int offset)
{
    const auto found = std::find(order.begin(), order.end(), player);
    if (found == order.end() || order.size() < 2) throw std::invalid_argument("Invalid encounter seating.");
    const int size = static_cast<int>(order.size());
    return order[(static_cast<int>(found - order.begin()) + offset % size + size) % size];
}
CombatResult rollCombat(std::mt19937& random, int pilot, int adversary, int cannons, int scientist, int other, int otherScientist)
{
    // These shakes never enter the Flight trigger path, even when Black appears.
    return {pilot, adversary, {shakeMothership(random), cannons, scientist}, {shakeMothership(random), other, otherScientist}};
}
