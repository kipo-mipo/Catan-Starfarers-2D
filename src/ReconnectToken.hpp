#pragma once
#include <string>

namespace lan
{
// Empty on provider failure. Never substitute gameplay randomness.
std::string randomToken();
bool validToken(const std::string&);
std::string proof(const std::string& key, const std::string& challenge);
bool matches(const std::string& expected, const std::string& received);

// One last lobby per OS user. Test lobbies never use this store.
std::string loadTicket();
bool saveTicket(const std::string&);
}
