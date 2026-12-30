#pragma once
#include <chrono>
#include <cstdint>
#include <deque>
#include <optional>

namespace y100 {
using clock = std::chrono::steady_clock;
using namespace std::chrono_literals;
struct counts {
  uint64_t writes, completed, timeouts, dropped, received;
};
enum class decision { verifying,
                      healthy,
                      release };

class health {
  std::optional<clock::time_point> pending;
  std::optional<clock::time_point> started;
  std::optional<clock::time_point> sent;
  uint64_t at_send = 0;
  bool verified = false;

public:
  // Keep the keyboard native while a neutral report completes before takeover.
  // During active use inspect only counters, never the content of input reports.
  bool needs_probe() const { return !sent && !verified; }
  void mark_sent(clock::time_point now, counts c) {
    sent = now;
    at_send = c.received;
  }
  decision observe(clock::time_point now, counts c) {
    if (!started) {
      started = now;
    }
    if (c.timeouts || c.dropped) {
      return decision::release;
    }
    if (c.writes > c.completed) {
      if (!pending) {
        pending = now;
      }
      if (now - *pending >= 90ms) {
        return decision::release;
      }
    } else {
      pending.reset();
    }
    if (sent) {
      if (c.received > at_send) {
        verified = true;
        sent.reset();
      } else if (now - *sent >= 750ms) {
        return decision::release;
      }
    }
    if (!verified || now - *started < 350ms) {
      return decision::verifying;
    }
    return decision::healthy;
  }
};
class retry_window {
  std::deque<clock::time_point> attempts;

public:
  bool allow(clock::time_point now) {
    while (!attempts.empty() && now - attempts.front() >= 45s) {
      attempts.pop_front();
    }
    if (attempts.size() >= 2) {
      return false;
    }
    attempts.push_back(now);
    return true;
  }
};
} // namespace y100
