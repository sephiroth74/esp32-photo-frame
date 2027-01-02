// The WiFi of the board: it joins the one at home, or creates a network of its own. It never decides by itself which one:
// core/src/app/flow.cpp does. Every function can be called from any task.
#pragma once
#include "photoframe/web_api.h"

namespace radio {

pf::FrameNames names(); // from the address printed in the chip

// Starts joining and returns at once. The network of the frame stays on, if it was. worked_before: if it is refused it insists,
// because the password is right. Some routers refuse a board that left without saying so.
void join(const pf::JoinRequest &network, bool worked_before);
// Trying, Joined, or the reason why it failed. No = off, or the connection was lost.
pf::Joining state();

// Uses the same channel as the strongest network found by look_around(): when the board joins that, the phone does not lose
// the connection. Every address asked for leads to the frame.
void create(const char *password);
bool created();
int phones(); // on that network now
void close_created();

void leave_home();
void stop();

// Otherwise it sleeps between one message of the router and the next: it uses less, but what arrives takes ten times longer.
void stay_awake(bool awake);

int dbm();
void address(char (&text)[16]); // at home: "192.168.1.87", or empty
uint32_t address_number();
// On its own network. It is not an address used at home, because some routers have those same ones, and some phones open the page
// by themselves only if it is not. It is reserved for examples: if the phone moves to the mobile network halfway, the password
// of the home WiFi reaches nobody.
constexpr char kOwnAddress[] = "192.0.2.1";

constexpr int kMostFound = 24;
// Networks around, tidied. again = false: those of the last time are enough, if it was a moment ago. Takes a few seconds.
int look_around(pf::FoundNetwork (&found)[kMostFound], bool again);

} // namespace radio
