// What this frame has, from the file in boards/. It limits what can be chosen in the settings.
#pragma once
#include "drive_key.h"
#include "hardware.h"
#include "photoframe/settings.h"

constexpr char kVersion[] = "2.0.0";

constexpr pf::Features kFeatures = {
    .card = HAS_CARD,
    .internal = true, // photos sent from the phone
    .drive = kHasDriveKey,
    .led = HAS_LED,
};
