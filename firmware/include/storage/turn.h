// For what only one task at a time can use.
#pragma once
#include <Arduino.h>
#include <atomic>
#include <mutex>

class Turn {
public:
  // true at once if this task already has it. UINT32_MAX = waits as long as it takes.
  bool take(uint32_t longest_ms) {
    if (mine())
      return true;
    waiting_++;
    const bool taken = longest_ms == UINT32_MAX ? (mutex_.lock(), true) : mutex_.try_lock_for(std::chrono::milliseconds(longest_ms));
    waiting_--;
    if (taken)
      user_ = xTaskGetCurrentTaskHandle();
    return taken;
  }
  // Nothing happens if this task does not have it.
  void leave() {
    if (!mine())
      return;
    user_ = nullptr;
    mutex_.unlock();
  }
  bool mine() const { return user_ == xTaskGetCurrentTaskHandle(); }
  bool wanted() const { return waiting_ > 0; } // by another task

private:
  std::timed_mutex mutex_;
  std::atomic<TaskHandle_t> user_{nullptr};
  std::atomic<int> waiting_{0};
};
