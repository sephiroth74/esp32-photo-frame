// What this frame has, from the file in boards/. It limits what can be chosen in the settings.
#pragma once
#include "hardware.h"
#include "photoframe/settings.h"

constexpr char kVersion[] = "2.0.0";

constexpr pf::Features kFeatures = {
    .card = HAS_CARD,
    .internal = false, // photos sent from the phone: with the web interface
    .drive = false,    // not written yet
    .led = HAS_LED,
};
