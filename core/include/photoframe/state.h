// What the frame remembers when it sleeps, restarts or loses power. It is a small file in its internal memory.
#pragma once
#include "photoframe/flow.h"
#include "photoframe/library.h"

namespace pf {

struct SavedState {
  FlowState flow;
  PhotoPosition position;
  PhotoPaths shown;     // the photos whose copy is next to this file
  PhotoLabels labels;   // the same: date and name
  char code[7] = "";    // the one on the display, when it explains how to connect
  uint32_t address = 0; // where it was valid
  bool working = false; // the display was about to change. Still true at the start = it hung, or the power went out
  bool operator==(const SavedState &) const = default;
};

// false if the file is missing or damaged: the state does not change.
bool load_state(const char *path, SavedState &state);
// If the power goes out halfway, the previous state remains.
bool save_state(const char *path, const SavedState &state);

} // namespace pf
