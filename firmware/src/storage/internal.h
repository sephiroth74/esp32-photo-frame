// The memory of the board: settings and photos sent from the phone. Files appear in the folder kFolder.
#pragma once

namespace internal {

constexpr char kFolder[] = "/internal";
constexpr char kSettings[] = "/internal/settings.json";

// The first time it is formatted. false if it is faulty: everything works with the default settings.
bool start();

} // namespace internal
